// ======================================================================
// \title  KissCamV2Mgr.cpp
// \brief  cpp file for KissCamV2Mgr component implementation class
// ======================================================================

#include "fprime-devices/KissCam/Components/KissCamV2Mgr/KissCamV2Mgr.hpp"

#include <cstring>

#include "Fw/Types/Assert.hpp"
#include "fprime-devices/KissCam/KissCamConfig/FppConstantsAc.hpp"

namespace KissCam {

static_assert(KissCamConfig::REPLY_TIMEOUT_TICKS > 0, "a reply must be allowed at least one run tick");
static_assert((static_cast<U8>(CaptureMode::SD) == static_cast<U8>(Mode::SD)) &&
                  (static_cast<U8>(CaptureMode::ZOOM) == static_cast<U8>(Mode::ZOOM)) &&
                  (static_cast<U8>(CaptureMode::HD) == static_cast<U8>(Mode::HD)),
              "a CaptureMode converts to the Mode of the same value");
static_assert(KissCamConfig::TLM_PERIOD_TICKS > 0, "the periodic channel write divides the tick count");

constexpr FwSizeType KissCamV2Mgr::POWER_ON_LINE_SIZE;  // odr-used by the unit test
const U8 KissCamV2Mgr::POWER_ON_LINE[KissCamV2Mgr::POWER_ON_LINE_SIZE] = {0x4d, 0x56, 0x50, 0x20, 0x43, 0x61, 0x6d,
                                                                          0x65, 0x72, 0x61, 0x20, 0x56, 0x32, 0x20,
                                                                          0x52, 0x53, 0x34, 0x32, 0x32, 0x0d, 0x0a};

namespace {

//! Payload length of the acknowledgement of each command (datasheet §7.4); Download is checked separately
bool expectedPayloadLength(U8 cmd, U16& length) {
    switch (cmd) {
        case KissCamV2Mgr::CMD_PING:
            length = 4;
            return true;
        case KissCamV2Mgr::CMD_SET_MODE:
        case KissCamV2Mgr::CMD_SET_EXPOSURE:
        case KissCamV2Mgr::CMD_WRITE_REGISTER:
            length = 0;
            return true;
        case KissCamV2Mgr::CMD_CAPTURE:
            // the Capture ACK carries no payload (SDD §Behavior)
            length = 0;
            return true;
        case KissCamV2Mgr::CMD_READ_REGISTER:
            length = 4;
            return true;
        default:
            return false;
    }
}

U16 readU16(const U8* bytes) {
    return static_cast<U16>((static_cast<U16>(bytes[0]) << 8) | static_cast<U16>(bytes[1]));
}

U8 highByte(U16 value) {
    return static_cast<U8>(value >> 8);
}

U8 lowByte(U16 value) {
    return static_cast<U8>(value & 0xFF);
}

}  // namespace

// ----------------------------------------------------------------------
// Component construction and destruction
// ----------------------------------------------------------------------

KissCamV2Mgr::KissCamV2Mgr(const char* const compName)
    : KissCamV2MgrComponentBase(compName),
      m_operation(Operation::NONE),
      m_expectedMode(Mode::SLEEP),
      m_modeKnown(false),
      m_registersWritten(false),
      m_responsePending(false),
      m_pendingOpCode(0),
      m_pendingCmdSeq(0),
      m_pendingCmd(0),
      m_ticksWaiting(0),
      m_pingType(PingType::MCU),
      m_captureSlot(Slot::SLOT_0),
      m_captureTestPattern(TestPattern::OFF),
      m_captureMode(Mode::SD),
      m_exposureSent(0),
      m_exposure(0),
      m_downloadPhase(DL_FIRST_LINE),
      m_downloadSlot(Slot::SLOT_0),
      m_downloadFirstSlot(Slot::SLOT_0),
      m_downloadResolution(Resolution::FULL),
      m_downloadImageMode(Mode::SD),
      m_linesPerSlot(0),
      m_pixelsPerLine(0),
      m_linesExpected(0),
      m_linesReceived(0),
      m_lineAttempt(0),
      m_abortRequested(false),
      m_abortOpCode(0),
      m_abortCmdSeq(0),
      m_rxLen(0),
      m_strayCount(0),
      m_powerOnMatch(0),
      m_runQueued(false),
      m_tickCount(0),
      m_exchanges(0),
      m_cameraErrors(0),
      m_timeouts(0),
      m_discardedBytes(0),
      m_malformedReplies(0),
      m_imagesCaptured(0),
      m_linesDownloaded(0),
      m_productsSent(0),
      m_queueOverflows(0) {
    (void)::memset(this->m_pendingParams, 0, sizeof this->m_pendingParams);
    (void)::memset(this->m_lineRecord, 0, sizeof this->m_lineRecord);
    (void)::memset(this->m_txFrame, 0, sizeof this->m_txFrame);
    (void)::memset(this->m_rx, 0, sizeof this->m_rx);
    (void)::memset(this->m_strayHead, 0, sizeof this->m_strayHead);
    (void)::memset(this->m_drops, 0, sizeof this->m_drops);
    for (FwSizeType i = 0; i < SLOT_COUNT; i++) {
        this->m_slotExposure[i] = KissCam::EXPOSURE_UNKNOWN;
    }
}

KissCamV2Mgr::~KissCamV2Mgr() {}

// ----------------------------------------------------------------------
// Handler implementations for typed input ports
// ----------------------------------------------------------------------

void KissCamV2Mgr::drvConnected_handler(FwIndexType portNum) {
    // The driver's readiness is not tracked: a frame sent while the port is down fails as SendFailed.
}

void KissCamV2Mgr::drvReceiveIn_handler(FwIndexType portNum, Fw::Buffer& buffer, const Drv::ByteStreamStatus& status) {
    const U8* const data = buffer.getData();
    const FwSizeType size = buffer.getSize();
    if ((data != nullptr) && (size > 0)) {
        if (status == Drv::ByteStreamStatus::OP_OK) {
            this->assemble(data, size);
        } else {
            this->discard(DiscardCause::MALFORMED, data, FW_MIN(size, FRAME_HEAD_SIZE), static_cast<U32>(size));
        }
    }
    if (data != nullptr) {
        this->drvReceiveReturnOut_out(0, buffer);
    }
}

void KissCamV2Mgr::pingIn_handler(FwIndexType portNum, U32 key) {
    this->pingOut_out(0, key);
}

void KissCamV2Mgr::run_handler(FwIndexType portNum, U32 context) {
    if (!this->m_runQueued.exchange(true)) {
        this->runInternal_internalInterfaceInvoke();
    }
}

// ----------------------------------------------------------------------
// Handler implementations for commands
// ----------------------------------------------------------------------

void KissCamV2Mgr::PING_cmdHandler(FwOpcodeType opCode, U32 cmdSeq, const KissCam::PingType& pingType) {
    if (!this->acceptCommand(opCode, cmdSeq, Operation::PING)) {
        return;
    }
    this->m_pingType = pingType.e;
    this->startExchange(CMD_PING, static_cast<U8>(pingType.e), 0, 0, 0);
}

void KissCamV2Mgr::CAPTURE_cmdHandler(FwOpcodeType opCode,
                                      U32 cmdSeq,
                                      const KissCam::Slot& slot,
                                      const KissCam::CaptureMode& mode,
                                      U16 exposure,
                                      const KissCam::TestPattern& testPattern) {
    if (!this->acceptCommand(opCode, cmdSeq, Operation::CAPTURE)) {
        return;
    }
    if (!this->exposureInRange(exposure)) {
        this->respond(Fw::CmdResponse::EXECUTION_ERROR);
        this->endOperation();
        return;
    }
    if (!this->slotAllowed(Operation::CAPTURE, mode.e, slot.e)) {
        return;
    }
    this->m_captureSlot = slot.e;
    this->m_captureTestPattern = testPattern.e;
    this->m_captureMode = static_cast<Mode::T>(mode.e);
    this->m_exposureSent = exposure;
    if (this->m_modeKnown && (this->m_expectedMode == this->m_captureMode)) {
        // already in the requested mode: no Set Mode, so that earlier register writes survive
        this->startExchange(CMD_SET_EXPOSURE, highByte(exposure), lowByte(exposure), 0, 0);
    } else {
        this->startExchange(CMD_SET_MODE, static_cast<U8>(this->m_captureMode), 0, 0, 0);
    }
}

void KissCamV2Mgr::DOWNLOAD_cmdHandler(FwOpcodeType opCode,
                                       U32 cmdSeq,
                                       const KissCam::Slot& slot,
                                       const KissCam::CaptureMode& mode,
                                       const KissCam::Resolution& resolution,
                                       FwDpPriorityType priority) {
    if (!this->acceptCommand(opCode, cmdSeq, Operation::DOWNLOAD)) {
        return;
    }
    if (!this->slotAllowed(Operation::DOWNLOAD, mode.e, slot.e)) {
        return;
    }
    // SD and Zoom images occupy the commanded slot; an HD image occupies slots 0..3 as quadrants
    const bool hd = (mode.e == CaptureMode::HD);
    const bool preview = (resolution.e == Resolution::PREVIEW);
    this->m_downloadSlot = slot.e;
    this->m_downloadFirstSlot = hd ? Slot::SLOT_0 : slot.e;
    this->m_downloadImageMode = static_cast<Mode::T>(mode.e);
    this->m_downloadResolution = resolution.e;
    this->m_linesPerSlot = preview ? PREVIEW_LINES : FULL_LINES;
    this->m_pixelsPerLine = preview ? PREVIEW_PIXELS : FULL_PIXELS;
    this->m_linesExpected = static_cast<U16>(this->m_linesPerSlot * (hd ? SLOT_COUNT : 1));
    this->m_linesReceived = 0;
    this->m_lineAttempt = 0;
    this->m_abortRequested = false;
    const FwSizeType dataSize =
        SIZE_OF_ImageHeader_RECORD + static_cast<FwSizeType>(this->m_linesExpected) *
                                         SIZE_OF_ImageLine_RECORD(LINE_RECORD_PREFIX + this->m_pixelsPerLine);
    if (this->dpGet_Image(dataSize, this->m_container) != Fw::Success::SUCCESS) {
        this->log_WARNING_HI_ProductAllocationFailed(static_cast<U32>(dataSize));
        this->respond(Fw::CmdResponse::EXECUTION_ERROR);
        this->endOperation();
        return;
    }
    if (priority != 0) {
        this->m_container.setPriority(priority);
    } else {
        Fw::ParamValid valid;
        const FwDpPriorityType defaultPriority = this->paramGet_IMAGE_DP_PRIORITY(valid);
        // a parameter not loaded keeps the container's default priority
        if ((valid == Fw::ParamValid::VALID) || (valid == Fw::ParamValid::DEFAULT)) {
            this->m_container.setPriority(defaultPriority);
        }
    }
    this->m_downloadPhase = DL_FIRST_LINE;
    this->requestLine();
}

bool KissCamV2Mgr::slotAllowed(Operation::T operation, CaptureMode::T mode, Slot::T slot) {
    if ((mode == CaptureMode::HD) && (slot != Slot::SLOT_0)) {
        this->log_WARNING_LO_CommandRejected(operation, RejectCause::HD_SLOT);
        this->respond(Fw::CmdResponse::EXECUTION_ERROR);
        this->endOperation();
        return false;
    }
    return true;
}

void KissCamV2Mgr::DOWNLOAD_ABORT_cmdHandler(FwOpcodeType opCode, U32 cmdSeq) {
    if (this->m_operation != Operation::DOWNLOAD) {
        this->log_WARNING_LO_CommandRejected(Operation::DOWNLOAD_ABORT, RejectCause::NO_DOWNLOAD);
        this->cmdResponse_out(opCode, cmdSeq, Fw::CmdResponse::EXECUTION_ERROR);
        return;
    }
    if (this->m_abortRequested) {
        this->log_WARNING_LO_CommandRejected(Operation::DOWNLOAD_ABORT, RejectCause::BUSY);
        this->cmdResponse_out(opCode, cmdSeq, Fw::CmdResponse::BUSY);
        return;
    }
    // The download stops once the pending line reply (or its timeout) has been handled
    this->m_abortRequested = true;
    this->m_abortOpCode = opCode;
    this->m_abortCmdSeq = cmdSeq;
}

void KissCamV2Mgr::READ_REGISTER_cmdHandler(FwOpcodeType opCode, U32 cmdSeq, U16 address) {
    if (!this->acceptCommand(opCode, cmdSeq, Operation::READ_REGISTER)) {
        return;
    }
    this->startExchange(CMD_READ_REGISTER, highByte(address), lowByte(address), 0, 0);
}

void KissCamV2Mgr::SET_MODE_cmdHandler(FwOpcodeType opCode, U32 cmdSeq, const KissCam::Mode& mode) {
    if (!this->acceptCommand(opCode, cmdSeq, Operation::SET_MODE)) {
        return;
    }
    this->log_WARNING_LO_FrameDiscarded_ThrottleClear();
    this->log_WARNING_HI_QueueOverflow_ThrottleClear();
    this->log_ACTIVITY_HI_CameraPoweredOn_ThrottleClear();
    this->startExchange(CMD_SET_MODE, static_cast<U8>(mode.e), 0, 0, 0);
}

void KissCamV2Mgr::WRITE_REGISTER_cmdHandler(FwOpcodeType opCode, U32 cmdSeq, U16 address, U16 value) {
    if (!this->acceptCommand(opCode, cmdSeq, Operation::WRITE_REGISTER)) {
        return;
    }
    this->startExchange(CMD_WRITE_REGISTER, highByte(address), lowByte(address), highByte(value), lowByte(value));
}

// ----------------------------------------------------------------------
// Handler implementations for user-defined internal interfaces
// ----------------------------------------------------------------------

void KissCamV2Mgr::runInternal_internalInterfaceHandler() {
    this->m_runQueued = false;

    // Drops counted by the queue-full hooks since the last tick
    U32 drops[QueueInput::NUM_CONSTANTS] = {};
    {
        Os::ScopeLock lock(this->m_lock);
        (void)::memcpy(drops, this->m_drops, sizeof drops);
        (void)::memset(this->m_drops, 0, sizeof this->m_drops);
    }
    U32 dropped = 0;
    for (FwSizeType i = 0; i < QueueInput::NUM_CONSTANTS; i++) {
        if (drops[i] > 0) {
            this->log_WARNING_HI_QueueOverflow(static_cast<QueueInput::T>(i), drops[i]);
            dropped += drops[i];
        }
    }
    if (dropped > 0) {
        this->m_queueOverflows += dropped;
        this->tlmWrite_QueueOverflows(this->m_queueOverflows);
    }

    // Reply timeout of the exchange in progress
    if (this->m_pendingCmd != 0) {
        this->m_ticksWaiting++;
        Fw::ParamValid valid;
        U32 timeoutTicks = this->paramGet_REPLY_TIMEOUT_TICKS(valid);
        const bool loaded = (valid == Fw::ParamValid::VALID) || (valid == Fw::ParamValid::DEFAULT);
        if ((!loaded) || (timeoutTicks == 0)) {
            timeoutTicks = static_cast<U32>(KissCamConfig::REPLY_TIMEOUT_TICKS);
        }
        if (this->m_ticksWaiting >= timeoutTicks) {
            this->log_WARNING_HI_ReplyTimeout(this->m_operation, this->m_pendingCmd);
            this->m_timeouts++;
            this->tlmWrite_Timeouts(this->m_timeouts);
            this->exchangeFailed(FailCause::TIMEOUT, false);
        }
    }

    // Periodic re-write of the component state and counter channels
    if ((this->m_tickCount % static_cast<U32>(KissCamConfig::TLM_PERIOD_TICKS)) == 0) {
        this->writeStateChannels();
        this->writeCounterChannels();
    }
    this->m_tickCount++;
}

// ----------------------------------------------------------------------
// Queue-full hooks
// ----------------------------------------------------------------------

void KissCamV2Mgr::drvReceiveIn_overflowHook(FwIndexType portNum,
                                             Fw::Buffer& buffer,
                                             const Drv::ByteStreamStatus& status) {
    this->countDrop(QueueInput::UART_RECEIVE);
    if (buffer.getData() != nullptr) {
        this->drvReceiveReturnOut_out(0, buffer);
    }
}

void KissCamV2Mgr::pingIn_overflowHook(FwIndexType portNum, U32 key) {
    this->countDrop(QueueInput::HEALTH_PING);
}

void KissCamV2Mgr::runInternal_overflowHook() {
    this->m_runQueued = false;
    this->countDrop(QueueInput::RUN_TICK);
}

void KissCamV2Mgr::PING_cmdOverflowHook(FwOpcodeType opCode, U32 cmdSeq) {
    this->countDrop(QueueInput::COMMAND);
    this->cmdResponse_out(opCode, cmdSeq, Fw::CmdResponse::BUSY);
}

void KissCamV2Mgr::CAPTURE_cmdOverflowHook(FwOpcodeType opCode, U32 cmdSeq) {
    this->countDrop(QueueInput::COMMAND);
    this->cmdResponse_out(opCode, cmdSeq, Fw::CmdResponse::BUSY);
}

void KissCamV2Mgr::DOWNLOAD_cmdOverflowHook(FwOpcodeType opCode, U32 cmdSeq) {
    this->countDrop(QueueInput::COMMAND);
    this->cmdResponse_out(opCode, cmdSeq, Fw::CmdResponse::BUSY);
}

void KissCamV2Mgr::DOWNLOAD_ABORT_cmdOverflowHook(FwOpcodeType opCode, U32 cmdSeq) {
    this->countDrop(QueueInput::COMMAND);
    this->cmdResponse_out(opCode, cmdSeq, Fw::CmdResponse::BUSY);
}

void KissCamV2Mgr::READ_REGISTER_cmdOverflowHook(FwOpcodeType opCode, U32 cmdSeq) {
    this->countDrop(QueueInput::COMMAND);
    this->cmdResponse_out(opCode, cmdSeq, Fw::CmdResponse::BUSY);
}

void KissCamV2Mgr::SET_MODE_cmdOverflowHook(FwOpcodeType opCode, U32 cmdSeq) {
    this->countDrop(QueueInput::COMMAND);
    this->cmdResponse_out(opCode, cmdSeq, Fw::CmdResponse::BUSY);
}

void KissCamV2Mgr::WRITE_REGISTER_cmdOverflowHook(FwOpcodeType opCode, U32 cmdSeq) {
    this->countDrop(QueueInput::COMMAND);
    this->cmdResponse_out(opCode, cmdSeq, Fw::CmdResponse::BUSY);
}

// ----------------------------------------------------------------------
// Command admission and operation bookkeeping
// ----------------------------------------------------------------------

bool KissCamV2Mgr::acceptCommand(FwOpcodeType opCode, U32 cmdSeq, Operation::T operation) {
    if (this->m_operation != Operation::NONE) {
        this->log_WARNING_LO_CommandRejected(operation, RejectCause::BUSY);
        this->cmdResponse_out(opCode, cmdSeq, Fw::CmdResponse::BUSY);
        return false;
    }
    this->m_responsePending = true;
    this->m_pendingOpCode = opCode;
    this->m_pendingCmdSeq = cmdSeq;
    this->setOperation(operation);
    return true;
}

void KissCamV2Mgr::countDrop(QueueInput::T source) {
    Os::ScopeLock lock(this->m_lock);
    FW_ASSERT(static_cast<FwSizeType>(source) < QueueInput::NUM_CONSTANTS, static_cast<FwAssertArgType>(source));
    this->m_drops[source]++;
}

void KissCamV2Mgr::respond(Fw::CmdResponse::T response) {
    if (this->m_responsePending) {
        this->m_responsePending = false;
        this->cmdResponse_out(this->m_pendingOpCode, this->m_pendingCmdSeq, response);
    }
}

void KissCamV2Mgr::endOperation() {
    this->m_pendingCmd = 0;
    this->m_abortRequested = false;
    this->setOperation(Operation::NONE);
}

void KissCamV2Mgr::setOperation(Operation::T operation) {
    if (this->m_operation != operation) {
        this->m_operation = operation;
        this->tlmWrite_CurrentOperation(operation);
    }
}

// ----------------------------------------------------------------------
// Camera exchanges
// ----------------------------------------------------------------------

bool KissCamV2Mgr::sendFrame(U8 cmd, U8 p1, U8 p2, U8 p3, U8 p4) {
    FW_ASSERT(this->m_pendingCmd == 0, this->m_pendingCmd);
    // a fragment received while no exchange was pending can only be noise or a late reply
    this->discardPartialFrame(DiscardCause::NO_OPERATION);
    this->m_txFrame[FRAME_START_OFFSET] = FRAME_START;
    this->m_txFrame[FRAME_CMD_OFFSET] = cmd;
    this->m_txFrame[FRAME_P1_OFFSET] = p1;
    this->m_txFrame[FRAME_P2_OFFSET] = p2;
    this->m_txFrame[FRAME_P3_OFFSET] = p3;
    this->m_txFrame[FRAME_P4_OFFSET] = p4;
    this->m_txFrame[FRAME_END_OFFSET] = FRAME_END;
    Fw::Buffer frame(this->m_txFrame, COMMAND_FRAME_SIZE);
    const Drv::ByteStreamStatus status = this->drvSendOut_out(0, frame);
    if (status != Drv::ByteStreamStatus::OP_OK) {
        this->log_WARNING_HI_SendFailed(this->m_operation, status);
        return false;
    }
    this->m_pendingCmd = cmd;
    this->m_pendingParams[0] = p1;
    this->m_pendingParams[1] = p2;
    this->m_pendingParams[2] = p3;
    this->m_pendingParams[3] = p4;
    this->m_ticksWaiting = 0;
    return true;
}

void KissCamV2Mgr::exchangeFailed(FailCause cause, bool refused) {
    if ((this->m_pendingCmd == CMD_SET_MODE) && (cause == FailCause::TIMEOUT)) {
        // the camera may or may not have changed mode: the next reply sets the expected mode
        this->m_modeKnown = false;
        // its registers may have been reset: reported as lost
        this->registerWritesLost(static_cast<Mode::T>(this->m_pendingParams[0]));
    }
    if ((this->m_pendingCmd == CMD_CAPTURE) && (!refused)) {
        // the Capture frame left and no error reply refused it: the camera may hold a new image at an unconfirmed
        // exposure
        this->recordSlotExposure(static_cast<U16>(EXPOSURE_UNKNOWN));
    }
    this->m_pendingCmd = 0;
    // a reply left incomplete by the failed exchange must not frame the next one
    this->discardPartialFrame(DiscardCause::MALFORMED);
    switch (this->m_operation) {
        case Operation::DOWNLOAD:
            if (cause == FailCause::SEND_FAILED) {
                this->failDownload(DownloadFailCause::SEND_FAILED);
            } else if (cause == FailCause::CAMERA_RESTART) {
                this->failDownload(DownloadFailCause::CAMERA_RESTART);
            } else if (cause == FailCause::MODE_MISMATCH) {
                this->failDownload(DownloadFailCause::LINE_FAILED);
            } else if (this->m_abortRequested) {
                this->finishDownload(false);
            } else if (this->m_lineAttempt >= static_cast<U8>(KissCamConfig::LINE_RETRIES)) {
                this->failDownload(DownloadFailCause::LINE_FAILED);
            } else {
                this->m_lineAttempt++;
                FW_ASSERT(this->m_linesPerSlot > 0);
                this->log_DIAGNOSTIC_LineRetry(static_cast<U16>(this->m_linesReceived % this->m_linesPerSlot),
                                               this->m_lineAttempt);
                this->requestLine();
            }
            break;
        case Operation::PING:
        case Operation::CAPTURE:
        case Operation::READ_REGISTER:
        case Operation::SET_MODE:
        case Operation::WRITE_REGISTER:
            this->respond(Fw::CmdResponse::EXECUTION_ERROR);
            this->endOperation();
            break;
        default:
            // NONE and DOWNLOAD_ABORT never own an exchange
            FW_ASSERT(0, static_cast<FwAssertArgType>(this->m_operation));
            break;
    }
}

void KissCamV2Mgr::assemble(const U8* bytes, FwSizeType size) {
    FW_ASSERT(bytes != nullptr);
    for (FwSizeType i = 0; i < size; i++) {
        const U8 byte = bytes[i];
        if (this->m_rxLen == 0) {
            if (byte != FRAME_START) {
                // resynchronising: skipped bytes are reported as one discard
                this->strayByte(byte);
                continue;
            }
            this->flushStray();
        }
        FW_ASSERT(this->m_rxLen < REPLY_MAX_SIZE, static_cast<FwAssertArgType>(this->m_rxLen));
        this->m_rx[this->m_rxLen] = byte;
        this->m_rxLen++;
        if (this->m_rxLen < REPLY_HEADER_SIZE) {
            continue;
        }
        const U16 length = readU16(&this->m_rx[3]);
        bool malformed = false;
        if (length > REPLY_MAX_PAYLOAD) {
            malformed = true;
        } else if (this->m_rxLen == REPLY_HEADER_SIZE + static_cast<FwSizeType>(length) + 1) {
            if (byte == FRAME_END) {
                // the frame is consumed before processing: a failed exchange may reset the assembler
                const FwSizeType frameSize = this->m_rxLen;
                this->m_rxLen = 0;
                this->processReply(this->m_rx, frameSize);
            } else {
                malformed = true;
            }
        }
        if (malformed) {
            // the bytes of the bad frame start a resynchronisation run (they may hold the power-on line)
            const FwSizeType badLen = this->m_rxLen;
            this->m_rxLen = 0;
            for (FwSizeType k = 0; k < badLen; k++) {
                this->strayByte(this->m_rx[k]);
            }
        }
    }
    // a stray run ending in a prefix of the power-on line may continue in the next buffer: keep that tail
    if (this->m_powerOnMatch > 0) {
        this->discardStrayBefore(this->m_powerOnMatch);
    } else {
        this->flushStray();
    }
}

void KissCamV2Mgr::discardStrayBefore(FwSizeType keep) {
    FW_ASSERT(static_cast<FwSizeType>(this->m_strayCount) >= keep, static_cast<FwAssertArgType>(this->m_strayCount),
              static_cast<FwAssertArgType>(keep));
    const FwSizeType before = static_cast<FwSizeType>(this->m_strayCount) - keep;
    if (before > 0) {
        this->discard(DiscardCause::MALFORMED, this->m_strayHead, FW_MIN(before, FRAME_HEAD_SIZE),
                      static_cast<U32>(before));
    }
    this->m_strayCount = static_cast<U32>(keep);
    (void)::memcpy(this->m_strayHead, POWER_ON_LINE, FW_MIN(keep, FRAME_HEAD_SIZE));
}

void KissCamV2Mgr::strayByte(U8 byte) {
    FW_ASSERT(this->m_powerOnMatch < POWER_ON_LINE_SIZE, static_cast<FwAssertArgType>(this->m_powerOnMatch));
    if (this->m_strayCount < FRAME_HEAD_SIZE) {
        this->m_strayHead[this->m_strayCount] = byte;
    }
    this->m_strayCount++;
    // the camera's power-on line is unframed: recognise it anywhere in the stray run (REQ-034)
    if (byte == POWER_ON_LINE[this->m_powerOnMatch]) {
        this->m_powerOnMatch++;
    } else {
        this->m_powerOnMatch = (byte == POWER_ON_LINE[0]) ? 1 : 0;
    }
    if (this->m_powerOnMatch == POWER_ON_LINE_SIZE) {
        this->powerOnLineReceived();
    }
}

void KissCamV2Mgr::flushStray() {
    if (this->m_strayCount > 0) {
        this->discard(DiscardCause::MALFORMED, this->m_strayHead,
                      FW_MIN(static_cast<FwSizeType>(this->m_strayCount), FRAME_HEAD_SIZE), this->m_strayCount);
        this->m_strayCount = 0;
    }
    this->m_powerOnMatch = 0;
}

void KissCamV2Mgr::powerOnLineReceived() {
    // stray bytes before the line are their own discard; the line is one discard of 21 bytes (REQ-020)
    this->discardStrayBefore(POWER_ON_LINE_SIZE);
    this->flushStray();
    // the camera is in Sleep with its sensor registers reset; images already captured stay in its memory
    this->m_expectedMode = Mode::SLEEP;
    this->m_modeKnown = true;
    this->m_registersWritten = false;
    this->tlmWrite_CameraMode(Mode::SLEEP);
    if (this->m_operation != Operation::NONE) {
        this->log_WARNING_HI_CameraRestarted(this->m_operation);
        this->exchangeFailed(FailCause::CAMERA_RESTART, false);
    } else {
        this->log_ACTIVITY_HI_CameraPoweredOn();
    }
}

void KissCamV2Mgr::discardPartialFrame(DiscardCause::T cause) {
    if (this->m_rxLen > 0) {
        this->discard(cause, this->m_rx, FW_MIN(this->m_rxLen, FRAME_HEAD_SIZE), static_cast<U32>(this->m_rxLen));
        this->m_rxLen = 0;
    }
}

void KissCamV2Mgr::discard(DiscardCause::T cause, const U8* bytes, FwSizeType headSize, U32 totalBytes) {
    FW_ASSERT(headSize <= FRAME_HEAD_SIZE, static_cast<FwAssertArgType>(headSize));
    U8 headBytes[FRAME_HEAD_SIZE] = {0, 0, 0, 0, 0, 0, 0, 0};
    (void)::memcpy(headBytes, bytes, headSize);
    this->m_discardedBytes += totalBytes;
    this->tlmWrite_DiscardedBytes(this->m_discardedBytes);
    if (cause == DiscardCause::MALFORMED) {
        this->m_malformedReplies++;
        this->tlmWrite_MalformedReplies(this->m_malformedReplies);
    }
    this->log_WARNING_LO_FrameDiscarded(cause, totalBytes, FrameHead(headBytes));
}

void KissCamV2Mgr::processReply(const U8* frame, FwSizeType size) {
    FW_ASSERT(frame != nullptr);
    FW_ASSERT(size >= REPLY_HEADER_SIZE + 1, static_cast<FwAssertArgType>(size));
    const U8 ack = frame[1];
    const U8 modeByte = frame[2];
    const U8* const payload = &frame[REPLY_HEADER_SIZE];
    const U16 length = static_cast<U16>(size - REPLY_HEADER_SIZE - 1);
    const FwSizeType headSize = FW_MIN(size, FRAME_HEAD_SIZE);
    const U32 bytes = static_cast<U32>(size);
    const U8 cmd = this->m_pendingCmd;

    if (cmd == 0) {
        this->discard(DiscardCause::NO_OPERATION, frame, headSize, bytes);
        return;
    }
    if (ack == ACK_ERROR) {
        if (length != 3) {
            this->discard(DiscardCause::MALFORMED, frame, headSize, bytes);
            return;
        }
        if (payload[0] != cmd) {
            this->discard(DiscardCause::WRONG_COMMAND, frame, headSize, bytes);
            return;
        }
        if ((payload[1] >= ErrorType::NUM_CONSTANTS) || (modeByte >= Mode::NUM_CONSTANTS)) {
            this->discard(DiscardCause::MALFORMED, frame, headSize, bytes);
            return;
        }
        const ErrorType::T errorType = static_cast<ErrorType::T>(payload[1]);
        const U8 count = payload[2];
        const Mode::T reported = static_cast<Mode::T>(modeByte);
        this->log_WARNING_HI_CameraError(this->m_operation, cmd, errorType, count);
        this->tlmWrite_LastCameraError(CameraErrorInfo(cmd, errorType, count));
        this->tlmWrite_CameraInvalidCmds(count);
        this->m_cameraErrors++;
        this->tlmWrite_CameraErrors(this->m_cameraErrors);
        this->tlmWrite_CameraMode(reported);
        FailCause cause = FailCause::CAMERA_ERROR;
        if ((cmd == CMD_SET_MODE) && (modeByte == this->m_pendingParams[0])) {
            // a refused Set Mode may report the requested mode: which mode the camera is in is not known
            this->m_modeKnown = false;
            // its registers may have been reset: reported as lost
            this->registerWritesLost(reported);
        } else {
            const bool mismatch = this->checkReplyMode(reported);
            if (mismatch) {
                cause = FailCause::MODE_MISMATCH;
            }
        }
        this->exchangeFailed(cause, true);
        return;
    }
    if (ack != cmd) {
        this->discard(DiscardCause::WRONG_COMMAND, frame, headSize, bytes);
        return;
    }
    U16 expected = 0;
    if (cmd == CMD_DOWNLOAD) {
        // line echo then exactly one line of pixels; anything else is not stored and the line
        // is re-requested when the reply times out
        if (length != static_cast<U16>(LINE_ECHO_SIZE + this->m_pixelsPerLine)) {
            this->discard(DiscardCause::MALFORMED, frame, headSize, bytes);
            return;
        }
        if ((payload[0] != this->m_pendingParams[2]) || (payload[1] != this->m_pendingParams[3])) {
            this->discard(DiscardCause::WRONG_COMMAND, frame, headSize, bytes);
            return;
        }
    } else if (!expectedPayloadLength(cmd, expected) || (length != expected)) {
        this->discard(DiscardCause::MALFORMED, frame, headSize, bytes);
        return;
    } else if ((cmd == CMD_READ_REGISTER) &&
               ((payload[0] != this->m_pendingParams[0]) || (payload[1] != this->m_pendingParams[1]))) {
        this->discard(DiscardCause::WRONG_COMMAND, frame, headSize, bytes);
        return;
    }
    if (modeByte >= Mode::NUM_CONSTANTS) {
        this->discard(DiscardCause::MALFORMED, frame, headSize, bytes);
        return;
    }
    const Mode::T reported = static_cast<Mode::T>(modeByte);
    this->tlmWrite_CameraMode(reported);
    if (cmd == CMD_SET_MODE) {
        // the acknowledgement of Set Mode reports the mode just commanded
        this->m_expectedMode = static_cast<Mode::T>(this->m_pendingParams[0]);
        this->m_modeKnown = true;
    }
    const bool mismatch = this->checkReplyMode(reported);
    if (mismatch) {
        if ((cmd == CMD_WRITE_REGISTER) && (reported != Mode::SLEEP)) {
            // the camera acknowledged the write: the register holds it although the command fails. Not in Sleep,
            // where the image sensor is held in reset
            this->registerWritten();
        }
        this->exchangeFailed(FailCause::MODE_MISMATCH, false);
        return;
    }
    this->m_exchanges++;
    this->tlmWrite_Exchanges(this->m_exchanges);
    this->m_pendingCmd = 0;
    this->handleReply(cmd, reported, payload, length);
}

void KissCamV2Mgr::registerWritten() {
    // the ACK carries no payload: address and value are those sent
    const U16 address = readU16(&this->m_pendingParams[0]);
    const U16 value = readU16(&this->m_pendingParams[2]);
    this->m_registersWritten = true;
    this->log_ACTIVITY_HI_RegisterWritten(address, value);
    this->tlmWrite_RegisterWritten(RegisterValue(address, value));
}

void KissCamV2Mgr::registerWritesLost(Mode::T mode) {
    if (this->m_registersWritten) {
        this->m_registersWritten = false;
        this->log_WARNING_LO_RegisterWritesLost(mode);
    }
}

bool KissCamV2Mgr::checkReplyMode(Mode::T reported) {
    const bool mismatch = this->m_modeKnown && (reported != this->m_expectedMode);
    if (mismatch) {
        this->log_WARNING_HI_ModeMismatch(this->m_expectedMode, reported);
        // the camera changed mode or restarted on its own: its registers were reset
        this->registerWritesLost(reported);
    }
    this->m_expectedMode = reported;
    this->m_modeKnown = true;
    return mismatch;
}

void KissCamV2Mgr::handleReply(U8 cmd, Mode::T reported, const U8* payload, U16 length) {
    FW_ASSERT(payload != nullptr);
    switch (cmd) {
        case CMD_PING: {
            const U8 validCmds = payload[0];
            const U8 invalidCmds = payload[1];
            const U16 uptime = readU16(&payload[2]);
            this->tlmWrite_CameraValidCmds(validCmds);
            this->tlmWrite_CameraInvalidCmds(invalidCmds);
            this->tlmWrite_CameraUptime(uptime);
            this->log_ACTIVITY_LO_PingReply(this->m_pingType, validCmds, invalidCmds, uptime);
            this->respond(Fw::CmdResponse::OK);
            this->endOperation();
            break;
        }
        case CMD_SET_MODE:
            this->registerWritesLost(reported);
            this->log_ACTIVITY_HI_ModeSet(reported);
            if (this->m_operation == Operation::CAPTURE) {
                this->startExchange(CMD_SET_EXPOSURE, highByte(this->m_exposureSent), lowByte(this->m_exposureSent), 0,
                                    0);
            } else {
                this->respond(Fw::CmdResponse::OK);
                this->endOperation();
            }
            break;
        case CMD_SET_EXPOSURE:
            FW_ASSERT(this->m_operation == Operation::CAPTURE, static_cast<FwAssertArgType>(this->m_operation));
            this->m_exposure = this->m_exposureSent;
            this->tlmWrite_Exposure(this->m_exposure);
            // this reply reported the requested mode: the camera is not in Sleep (REQ-036)
            this->startExchange(CMD_CAPTURE, static_cast<U8>(this->m_captureSlot),
                                static_cast<U8>(this->m_captureTestPattern), 0, 0);
            break;
        case CMD_READ_REGISTER: {
            const U16 address = readU16(&payload[0]);
            const U16 value = readU16(&payload[2]);
            this->log_ACTIVITY_HI_RegisterRead(address, value);
            this->tlmWrite_RegisterValue(RegisterValue(address, value));
            this->respond(Fw::CmdResponse::OK);
            this->endOperation();
            break;
        }
        case CMD_WRITE_REGISTER: {
            this->registerWritten();
            this->respond(Fw::CmdResponse::OK);
            this->endOperation();
            break;
        }
        case CMD_CAPTURE: {
            // the ACK carries no exposure: the one used is the one Set Exposure acknowledged (REQ-033)
            this->log_ACTIVITY_HI_CaptureComplete(this->m_captureSlot, this->m_captureTestPattern, this->m_exposure,
                                                  reported);
            // an HD capture fills the four slots
            this->recordSlotExposure(this->m_exposure);
            this->m_imagesCaptured++;
            this->tlmWrite_ImagesCaptured(this->m_imagesCaptured);
            this->respond(Fw::CmdResponse::OK);
            this->endOperation();
            break;
        }
        case CMD_DOWNLOAD:
            if (this->m_downloadPhase == DL_FIRST_LINE) {
                this->writeImageHeader();
            }
            this->storeLine(payload, length);
            break;
        default:
            FW_ASSERT(0, cmd);
            break;
    }
}

// ----------------------------------------------------------------------
// Capture and download sequencing
// ----------------------------------------------------------------------

void KissCamV2Mgr::startExchange(U8 cmd, U8 p1, U8 p2, U8 p3, U8 p4) {
    if (!this->sendFrame(cmd, p1, p2, p3, p4)) {
        this->exchangeFailed(FailCause::SEND_FAILED, false);
    }
}

bool KissCamV2Mgr::exposureInRange(U16 exposure) {
    if ((exposure < static_cast<U16>(KissCamConfig::EXPOSURE_MIN)) ||
        (exposure > static_cast<U16>(KissCamConfig::EXPOSURE_MAX))) {
        this->log_WARNING_LO_ExposureRejected(exposure, static_cast<U16>(KissCamConfig::EXPOSURE_MIN),
                                              static_cast<U16>(KissCamConfig::EXPOSURE_MAX));
        return false;
    }
    return true;
}

void KissCamV2Mgr::recordSlotExposure(U16 exposure) {
    const bool hd = (this->m_captureMode == Mode::HD);
    const FwSizeType first = hd ? 0 : static_cast<FwSizeType>(this->m_captureSlot);
    const FwSizeType last = hd ? (SLOT_COUNT - 1) : first;
    FW_ASSERT(last < SLOT_COUNT, static_cast<FwAssertArgType>(last));
    for (FwSizeType i = first; i <= last; i++) {
        this->m_slotExposure[i] = exposure;
    }
}

void KissCamV2Mgr::writeImageHeader() {
    // the image mode is the DOWNLOAD argument; HD quadrants double both dimensions
    const bool hd = (this->m_linesExpected > this->m_linesPerSlot);
    const U16 sides = hd ? 2 : 1;
    const FwSizeType slot = static_cast<FwSizeType>(this->m_downloadFirstSlot);
    FW_ASSERT(slot < SLOT_COUNT, static_cast<FwAssertArgType>(slot));
    const ImageHeader header(this->m_downloadSlot, this->m_downloadImageMode, this->m_downloadResolution,
                             static_cast<U16>(this->m_pixelsPerLine * sides),
                             static_cast<U16>(this->m_linesPerSlot * sides), this->m_slotExposure[slot],
                             this->m_linesExpected);
    const Fw::SerializeStatus status = this->m_container.serializeRecord_ImageHeader(header);
    FW_ASSERT(status == Fw::FW_SERIALIZE_OK, static_cast<FwAssertArgType>(status));
    this->m_downloadPhase = DL_LINES;
    this->log_ACTIVITY_LO_DownloadStarted(this->m_downloadSlot, this->m_downloadImageMode, this->m_downloadResolution,
                                          this->m_linesExpected);
}

void KissCamV2Mgr::requestLine() {
    FW_ASSERT(this->m_linesPerSlot > 0);
    const U8 slot =
        static_cast<U8>(static_cast<U16>(this->m_downloadFirstSlot) + this->m_linesReceived / this->m_linesPerSlot);
    const U16 line = static_cast<U16>(this->m_linesReceived % this->m_linesPerSlot);
    const U8 preview = (this->m_downloadResolution == Resolution::PREVIEW) ? 1 : 0;
    this->startExchange(CMD_DOWNLOAD, slot, preview, highByte(line), lowByte(line));
}

void KissCamV2Mgr::storeLine(const U8* payload, U16 length) {
    FW_ASSERT(payload != nullptr);
    FW_ASSERT(length >= 2, length);
    const FwSizeType pixels = static_cast<FwSizeType>(length) - 2;
    FW_ASSERT(LINE_RECORD_PREFIX + pixels <= sizeof this->m_lineRecord, static_cast<FwAssertArgType>(pixels));
    this->m_lineRecord[0] = this->m_pendingParams[0];  // slot as requested
    this->m_lineRecord[1] = payload[0];                // line number echo, MSB first
    this->m_lineRecord[2] = payload[1];
    (void)::memcpy(&this->m_lineRecord[LINE_RECORD_PREFIX], &payload[2], pixels);
    const Fw::SerializeStatus status =
        this->m_container.serializeRecord_ImageLine(this->m_lineRecord, LINE_RECORD_PREFIX + pixels);
    if (status != Fw::FW_SERIALIZE_OK) {
        this->failDownload(DownloadFailCause::PRODUCT_FULL);
        return;
    }
    this->m_linesReceived++;
    this->m_linesDownloaded++;
    this->tlmWrite_LinesDownloaded(this->m_linesDownloaded);
    this->m_lineAttempt = 0;
    if (this->m_abortRequested) {
        this->finishDownload(false);
    } else if (this->m_linesReceived >= this->m_linesExpected) {
        this->finishDownload(true);
    } else {
        this->requestLine();
    }
}

void KissCamV2Mgr::finishDownload(bool complete) {
    if (complete) {
        this->log_ACTIVITY_HI_DownloadComplete(this->m_downloadSlot, this->m_downloadImageMode,
                                               this->m_downloadResolution, this->m_linesExpected,
                                               static_cast<U32>(this->m_linesReceived) * this->m_pixelsPerLine);
    } else {
        this->log_ACTIVITY_HI_DownloadAborted(this->m_downloadSlot, this->m_linesReceived);
    }
    this->closeDownload(Fw::CmdResponse::OK);
}

void KissCamV2Mgr::closeDownload(Fw::CmdResponse::T response) {
    // the product was allocated at the command: whatever was received is delivered
    this->dpSend(this->m_container);
    this->m_productsSent++;
    this->tlmWrite_ProductsSent(this->m_productsSent);
    this->respond(response);
    if (this->m_abortRequested) {
        this->cmdResponse_out(this->m_abortOpCode, this->m_abortCmdSeq, Fw::CmdResponse::OK);
    }
    this->endOperation();
}

void KissCamV2Mgr::failDownload(DownloadFailCause::T cause) {
    this->log_WARNING_HI_DownloadFailed(this->m_downloadSlot, this->m_linesReceived, cause);
    this->closeDownload(Fw::CmdResponse::EXECUTION_ERROR);
}

// ----------------------------------------------------------------------
// Telemetry
// ----------------------------------------------------------------------

void KissCamV2Mgr::writeStateChannels() {
    this->tlmWrite_CurrentOperation(this->m_operation);
}

void KissCamV2Mgr::writeCounterChannels() {
    this->tlmWrite_Exchanges(this->m_exchanges);
    this->tlmWrite_CameraErrors(this->m_cameraErrors);
    this->tlmWrite_Timeouts(this->m_timeouts);
    this->tlmWrite_DiscardedBytes(this->m_discardedBytes);
    this->tlmWrite_MalformedReplies(this->m_malformedReplies);
    this->tlmWrite_ImagesCaptured(this->m_imagesCaptured);
    this->tlmWrite_LinesDownloaded(this->m_linesDownloaded);
    this->tlmWrite_ProductsSent(this->m_productsSent);
    this->tlmWrite_QueueOverflows(this->m_queueOverflows);
}

}  // namespace KissCam
