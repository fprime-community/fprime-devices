// ======================================================================
// \title  KissCamV2MgrTester.cpp
// \author lestarch-autobot
// \brief  cpp file for KissCamV2Mgr component test harness implementation class
// ======================================================================

#include "KissCamV2MgrTester.hpp"

#include <cstring>

#include "Fw/Dp/DpContainer.hpp"
#include "fprime-devices/KissCam/KissCamConfig/FppConstantsAc.hpp"

namespace KissCam {

// Definitions for the static constants that are odr-used by the gtest assertions
const U16 KissCamV2MgrTester::DEFAULT_EXPOSURE;
const U16 KissCamV2MgrTester::UNKNOWN_EXPOSURE;
const U8 KissCamV2MgrTester::CMD_SET_MODE;
const U8 KissCamV2MgrTester::CMD_SET_EXPOSURE;
const U8 KissCamV2MgrTester::FRAME_SIZE;
const FwSizeType KissCamV2MgrTester::MAX_REPLY;

namespace {

//! Builds the FrameHead array argument of FrameDiscarded
KissCam::FrameHead head(U8 b0, U8 b1, U8 b2, U8 b3, U8 b4, U8 b5, U8 b6, U8 b7) {
    const U8 bytes[8] = {b0, b1, b2, b3, b4, b5, b6, b7};
    return KissCam::FrameHead(bytes);
}
}  // namespace

// ----------------------------------------------------------------------
// Construction and destruction
// ----------------------------------------------------------------------

KissCamV2MgrTester::KissCamV2MgrTester()
    : KissCamV2MgrGTestBase("KissCamV2MgrTester", KissCamV2MgrTester::MAX_HISTORY_SIZE),
      component("KissCamV2Mgr"),
      m_lastFrameSize(0),
      m_frameCount(0),
      m_sendStatus(Drv::ByteStreamStatus::OP_OK),
      m_productGetStatus(Fw::Success::SUCCESS),
      m_productGetShrink(0) {
    ::memset(this->m_lastFrame, 0, sizeof this->m_lastFrame);
    ::memset(this->m_rxStore, 0, sizeof this->m_rxStore);
    ::memset(this->m_dpStore, 0, sizeof this->m_dpStore);
    this->initComponents();
    this->connectPorts();
}

KissCamV2MgrTester::~KissCamV2MgrTester() {
    this->component.deinit();
}

// ----------------------------------------------------------------------
// Handlers for typed from ports
// ----------------------------------------------------------------------

Drv::ByteStreamStatus KissCamV2MgrTester::from_drvSendOut_handler(FwIndexType portNum, Fw::Buffer& sendBuffer) {
    this->pushFromPortEntry_drvSendOut(sendBuffer);
    this->m_lastFrameSize = FW_MIN(sendBuffer.getSize(), static_cast<FwSizeType>(FRAME_SIZE));
    ::memcpy(this->m_lastFrame, sendBuffer.getData(), this->m_lastFrameSize);
    this->m_frameCount++;
    return this->m_sendStatus;
}

// ----------------------------------------------------------------------
// Handlers for data product ports
// ----------------------------------------------------------------------

Fw::Success::T KissCamV2MgrTester::productGet_handler(FwDpIdType id, FwSizeType dataSize, Fw::Buffer& buffer) {
    this->pushProductGetEntry(id, dataSize);
    if (this->m_productGetStatus != Fw::Success::SUCCESS) {
        return Fw::Success::FAILURE;
    }
    // dataSize is the packet size the component asked for (DpContainer header + records + hashes)
    EXPECT_LE(dataSize, sizeof this->m_dpStore);
    if (dataSize > sizeof this->m_dpStore) {
        return Fw::Success::FAILURE;
    }
    buffer = Fw::Buffer(this->m_dpStore, dataSize - this->m_productGetShrink);
    return Fw::Success::SUCCESS;
}

// ----------------------------------------------------------------------
// Helpers
// ----------------------------------------------------------------------

void KissCamV2MgrTester::dispatch(U32 count) {
    for (U32 i = 0; i < count; i++) {
        ASSERT_EQ(this->component.doDispatch(), Fw::QueuedComponentBase::MSG_DISPATCH_OK);
    }
}

void KissCamV2MgrTester::tick(U32 n) {
    for (U32 i = 0; i < n; i++) {
        this->invoke_to_run(0, 0);
        this->dispatch();
    }
}

void KissCamV2MgrTester::receive(const U8* bytes, FwSizeType size, Drv::ByteStreamStatus status) {
    ASSERT_LE(size, sizeof this->m_rxStore);
    if (size > 0) {
        ::memcpy(this->m_rxStore, bytes, size);
    }
    Fw::Buffer buffer((size > 0) ? this->m_rxStore : nullptr, size);
    const U32 returned = static_cast<U32>(this->fromPortHistory_drvReceiveReturnOut->size());
    this->invoke_to_drvReceiveIn(0, buffer, status);
    this->dispatch();
    // Every receive buffer that carried data comes back; a null notice has nothing to return
    if (size > 0) {
        ASSERT_EQ(this->fromPortHistory_drvReceiveReturnOut->size(), returned + 1);
        ASSERT_EQ(this->fromPortHistory_drvReceiveReturnOut->at(returned).fwBuffer.getData(), this->m_rxStore);
    } else {
        ASSERT_EQ(this->fromPortHistory_drvReceiveReturnOut->size(), returned);
    }
}

void KissCamV2MgrTester::reply(U8 ack, U8 mode, const U8* payload, U16 length) {
    U8 frame[MAX_REPLY];
    ASSERT_LE(static_cast<FwSizeType>(length) + 6, sizeof frame);
    frame[0] = START;
    frame[1] = ack;
    frame[2] = mode;
    frame[3] = static_cast<U8>(length >> 8);
    frame[4] = static_cast<U8>(length & 0xFF);
    if (length > 0) {
        ::memcpy(&frame[5], payload, length);
    }
    frame[5 + length] = END;
    this->receive(frame, static_cast<FwSizeType>(length) + 6);
}

void KissCamV2MgrTester::ack(U8 cmd, U8 mode) {
    this->reply(cmd, mode, nullptr, 0);
}

void KissCamV2MgrTester::errorReply(U8 cmd, U8 errorType, U8 count, U8 mode) {
    const U8 payload[3] = {cmd, errorType, count};
    this->reply(CMD_ERROR, mode, payload, sizeof payload);
}

void KissCamV2MgrTester::pingReply(U8 valid, U8 invalid, U16 uptime, U8 mode) {
    const U8 payload[4] = {valid, invalid, static_cast<U8>(uptime >> 8), static_cast<U8>(uptime & 0xFF)};
    this->reply(CMD_PING, mode, payload, sizeof payload);
}

void KissCamV2MgrTester::registerReply(U16 address, U16 value, U8 mode) {
    const U8 payload[4] = {static_cast<U8>(address >> 8), static_cast<U8>(address & 0xFF), static_cast<U8>(value >> 8),
                           static_cast<U8>(value & 0xFF)};
    this->reply(CMD_READ_REGISTER, mode, payload, sizeof payload);
}

void KissCamV2MgrTester::powerOnLine(FwSizeType split) {
    ASSERT_LE(split, KissCamV2Mgr::POWER_ON_LINE_SIZE);
    if (split > 0) {
        this->receive(KissCamV2Mgr::POWER_ON_LINE, split, Drv::ByteStreamStatus::OP_OK);
        this->receive(&KissCamV2Mgr::POWER_ON_LINE[split], KissCamV2Mgr::POWER_ON_LINE_SIZE - split,
                      Drv::ByteStreamStatus::OP_OK);
    } else {
        this->receive(KissCamV2Mgr::POWER_ON_LINE, KissCamV2Mgr::POWER_ON_LINE_SIZE, Drv::ByteStreamStatus::OP_OK);
    }
}

void KissCamV2MgrTester::lineReply(U16 line, U16 pixels, U8 fill, U8 mode) {
    U8 payload[2 + FULL_PIXELS];
    ASSERT_LE(pixels, FULL_PIXELS);
    payload[0] = static_cast<U8>(line >> 8);
    payload[1] = static_cast<U8>(line & 0xFF);
    ::memset(&payload[2], fill, pixels);
    this->reply(CMD_DOWNLOAD, mode, payload, static_cast<U16>(pixels + 2));
}

void KissCamV2MgrTester::assertFrame(U8 cmd, U8 p1, U8 p2, U8 p3, U8 p4, U32 expectedCount) {
    const U8 expected[FRAME_SIZE] = {START, cmd, p1, p2, p3, p4, END};
    ASSERT_EQ(this->m_frameCount, expectedCount);
    ASSERT_EQ(this->m_lastFrameSize, static_cast<FwSizeType>(FRAME_SIZE));
    for (U32 i = 0; i < FRAME_SIZE; i++) {
        ASSERT_EQ(this->m_lastFrame[i], expected[i]) << "frame byte " << i;
    }
}

FwSizeType KissCamV2MgrTester::imageDataSize(FwSizeType lines, FwSizeType pixels) {
    return KissCamV2Mgr::SIZE_OF_ImageHeader_RECORD + lines * KissCamV2Mgr::SIZE_OF_ImageLine_RECORD(pixels + 3);
}

void KissCamV2MgrTester::overflowCycle() {
    for (U32 i = 0; i < TEST_INSTANCE_QUEUE_DEPTH; i++) {
        this->invoke_to_pingIn(0, i);
    }
    this->sendCmd_SET_MODE(0, 300, Mode::SLEEP);
    const U8 bytes[1] = {0x55};
    ::memcpy(this->m_rxStore, bytes, sizeof bytes);
    Fw::Buffer buffer(this->m_rxStore, sizeof bytes);
    this->invoke_to_drvReceiveIn(0, buffer, Drv::ByteStreamStatus::OP_OK);
    this->invoke_to_run(0, 0);
    this->invoke_to_pingIn(0, 99);
    this->dispatch(TEST_INSTANCE_QUEUE_DEPTH);
    this->tick();
}

void KissCamV2MgrTester::setMode(U8 modeByte) {
    const U32 base = this->m_frameCount;
    this->sendCmd_SET_MODE(0, 0, static_cast<Mode::T>(modeByte));
    this->dispatch();
    this->assertFrame(CMD_SET_MODE, modeByte, 0, 0, 0, base + 1);
    this->ack(CMD_SET_MODE, modeByte);
    this->clearHistory();
}

void KissCamV2MgrTester::sendCapture(Slot slot, U8 modeByte, U16 exposure, TestPattern testPattern, U32 cmdSeq) {
    this->sendCmd_CAPTURE(0, cmdSeq, slot, static_cast<CaptureMode::T>(modeByte), exposure, testPattern);
    this->dispatch();
}

void KissCamV2MgrTester::captureNominal(Slot slot, U8 modeByte, U16 exposure, bool expectSetMode) {
    const U32 base = this->m_frameCount;
    U32 frames = base;
    this->sendCapture(slot, modeByte, exposure, TestPattern::OFF, 0);
    if (expectSetMode) {
        frames++;
        this->assertFrame(CMD_SET_MODE, modeByte, 0, 0, 0, frames);
        this->ack(CMD_SET_MODE, modeByte);
    }
    frames++;
    this->assertFrame(CMD_SET_EXPOSURE, static_cast<U8>(exposure >> 8), static_cast<U8>(exposure & 0xFF), 0, 0, frames);
    this->ack(CMD_SET_EXPOSURE, modeByte);
    frames++;
    this->assertFrame(CMD_CAPTURE, static_cast<U8>(slot.e), 0, 0, 0, frames);
    this->ack(CMD_CAPTURE, modeByte);
    ASSERT_EVENTS_CaptureComplete_SIZE(1);
    this->clearHistory();
}

void KissCamV2MgrTester::startDownload(Slot slot,
                                       U8 modeByte,
                                       Resolution resolution,
                                       U32 cmdSeq,
                                       FwDpPriorityType priority) {
    const U32 base = this->m_frameCount;
    this->sendCmd_DOWNLOAD(0, cmdSeq, slot, static_cast<CaptureMode::T>(modeByte), resolution, priority);
    this->dispatch();
    this->assertFrame(CMD_DOWNLOAD, static_cast<U8>(slot.e), static_cast<U8>(resolution.e), 0, 0, base + 1);
}

void KissCamV2MgrTester::downloadPreviewAtPriority(FwDpPriorityType priority, FwDpPriorityType expected, U32 cmdSeq) {
    this->clearHistory();
    this->m_frameCount = 0;
    this->startDownload(Slot::SLOT_1, MODE_SD, Resolution::PREVIEW, cmdSeq, priority);
    for (U16 line = 0; line < PREVIEW_LINES; line++) {
        this->lineReply(line, PREVIEW_PIXELS, static_cast<U8>(line));
    }
    ASSERT_EQ(this->productSendHistory->size(), 1u);
    Fw::DpContainer container(0, this->productSendHistory->at(0).buffer);
    ASSERT_EQ(container.deserializeHeader(), Fw::FW_SERIALIZE_OK);
    ASSERT_EQ(container.getPriority(), expected);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_DOWNLOAD, cmdSeq, Fw::CmdResponse::OK);
}

U32 KissCamV2MgrTester::checkProduct(const KissCam::ImageHeader& expectedHeader,
                                     U16 pixels,
                                     U32 expectedLines,
                                     U8 firstSlot) {
    EXPECT_EQ(this->productSendHistory->size(), 1u);
    if (this->productSendHistory->size() != 1) {
        return 0;
    }
    const Fw::Buffer buffer = this->productSendHistory->at(0).buffer;
    EXPECT_EQ(this->productSendHistory->at(0).id, static_cast<FwDpIdType>(0));
    Fw::DpContainer container(0, buffer);
    EXPECT_EQ(container.deserializeHeader(), Fw::FW_SERIALIZE_OK);
    EXPECT_EQ(container.getPriority(), static_cast<FwDpPriorityType>(KissCamConfig::IMAGE_DP_PRIORITY));
    const FwSizeType dataSize = container.getDataSize();
    const FwSizeType lineRecord = KissCamV2Mgr::SIZE_OF_ImageLine_RECORD(static_cast<FwSizeType>(pixels) + 3);
    EXPECT_EQ(dataSize, KissCamV2Mgr::SIZE_OF_ImageHeader_RECORD + expectedLines * lineRecord);
    Fw::ExternalSerializeBuffer data(&buffer.getData()[Fw::DpContainer::DATA_OFFSET], dataSize);
    EXPECT_EQ(data.setBuffLen(dataSize), Fw::FW_SERIALIZE_OK);
    FwDpIdType id = 0;
    EXPECT_EQ(data.deserializeTo(id), Fw::FW_SERIALIZE_OK);
    EXPECT_EQ(id, static_cast<FwDpIdType>(0));
    KissCam::ImageHeader header;
    EXPECT_EQ(data.deserializeTo(header), Fw::FW_SERIALIZE_OK);
    EXPECT_EQ(header, expectedHeader);
    U32 lines = 0;
    const U16 linesPerSlot = (pixels == FULL_PIXELS) ? static_cast<U16>(FULL_LINES) : static_cast<U16>(PREVIEW_LINES);
    while ((data.getDeserializeSizeLeft() > 0) && (lines < expectedLines)) {
        EXPECT_EQ(data.deserializeTo(id), Fw::FW_SERIALIZE_OK);
        EXPECT_EQ(id, static_cast<FwDpIdType>(1));
        FwSizeStoreType size = 0;
        EXPECT_EQ(data.deserializeTo(size), Fw::FW_SERIALIZE_OK);
        EXPECT_EQ(size, static_cast<FwSizeStoreType>(pixels + 3));
        const U8* record = data.getBuffAddrLeft();
        const U8 expectedSlot = static_cast<U8>(firstSlot + lines / linesPerSlot);
        const U16 expectedLine = static_cast<U16>(lines % linesPerSlot);
        EXPECT_EQ(record[0], expectedSlot) << "line record " << lines;
        EXPECT_EQ(record[1], static_cast<U8>(expectedLine >> 8)) << "line record " << lines;
        EXPECT_EQ(record[2], static_cast<U8>(expectedLine & 0xFF)) << "line record " << lines;
        EXPECT_EQ(record[3], static_cast<U8>(expectedLine & 0xFF)) << "pixel fill of line record " << lines;
        EXPECT_EQ(data.moveDeserToOffset(dataSize - data.getDeserializeSizeLeft() + size), Fw::FW_SERIALIZE_OK);
        lines++;
    }
    EXPECT_EQ(data.getDeserializeSizeLeft(), 0u);
    return lines;
}

// ----------------------------------------------------------------------
// Tests
// ----------------------------------------------------------------------

void KissCamV2MgrTester::testSetMode() {
    this->tick();  // first tick: initial state channels
    ASSERT_TLM_CurrentOperation(0, Operation::NONE);
    this->clearHistory();

    // every mode, Sleep included, from an unknown camera mode and then from each other
    const U8 modes[5] = {MODE_SD, MODE_HD, MODE_SLEEP, MODE_ZOOM, MODE_ZOOM};
    for (U32 i = 0; i < 5; i++) {
        this->clearHistory();
        this->sendCmd_SET_MODE(0, i, static_cast<Mode::T>(modes[i]));
        this->dispatch();
        ASSERT_TLM_CurrentOperation(0, Operation::SET_MODE);
        ASSERT_CMD_RESPONSE_SIZE(0);
        this->assertFrame(CMD_SET_MODE, modes[i], 0, 0, 0, i + 1);
        this->ack(CMD_SET_MODE, modes[i]);
        ASSERT_EVENTS_ModeSet_SIZE(1);
        ASSERT_EVENTS_ModeSet(0, static_cast<Mode::T>(modes[i]));
        ASSERT_EVENTS_ModeMismatch_SIZE(0);
        ASSERT_TLM_CameraMode(0, static_cast<Mode::T>(modes[i]));
        ASSERT_TLM_Exchanges(0, i + 1);
        ASSERT_TLM_CurrentOperation(1, Operation::NONE);
        ASSERT_CMD_RESPONSE_SIZE(1);
        ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_SET_MODE, i, Fw::CmdResponse::OK);
    }
    // the mode set is the expected mode of the next reply
    this->sendCmd_PING(0, 10, PingType::MCU);
    this->dispatch();
    this->pingReply(1, 0, 1, MODE_ZOOM);
    ASSERT_EVENTS_ModeMismatch_SIZE(0);
    ASSERT_CMD_RESPONSE(1, KissCamV2Mgr::OPCODE_PING, 10, Fw::CmdResponse::OK);

    // an acknowledgement reporting another mode than the one sent
    this->clearHistory();
    this->sendCmd_SET_MODE(0, 11, Mode::HD);
    this->dispatch();
    this->ack(CMD_SET_MODE, MODE_SLEEP);
    ASSERT_EVENTS_ModeMismatch_SIZE(1);
    ASSERT_EVENTS_ModeMismatch(0, Mode::HD, Mode::SLEEP);
    ASSERT_EVENTS_ModeSet_SIZE(0);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_SET_MODE, 11, Fw::CmdResponse::EXECUTION_ERROR);
    // the reported mode is now the expected one
    this->sendCmd_PING(0, 12, PingType::MCU);
    this->dispatch();
    this->pingReply(1, 0, 1, MODE_SLEEP);
    ASSERT_EVENTS_ModeMismatch_SIZE(1);
    ASSERT_CMD_RESPONSE(1, KissCamV2Mgr::OPCODE_PING, 12, Fw::CmdResponse::OK);

    // camera error
    this->clearHistory();
    this->sendCmd_SET_MODE(0, 13, Mode::SD);
    this->dispatch();
    this->errorReply(CMD_SET_MODE, 0x04, 2, MODE_SLEEP);
    ASSERT_EVENTS_CameraError(0, Operation::SET_MODE, CMD_SET_MODE, ErrorType::SENSOR_PROBLEM, 2);
    ASSERT_EVENTS_ModeSet_SIZE(0);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_SET_MODE, 13, Fw::CmdResponse::EXECUTION_ERROR);

    // timeout: the camera may have changed mode or not, so the next reply is not checked
    this->clearHistory();
    this->sendCmd_SET_MODE(0, 14, Mode::SD);
    this->dispatch();
    this->tick(KissCamConfig::REPLY_TIMEOUT_TICKS);
    ASSERT_EVENTS_ReplyTimeout(0, Operation::SET_MODE, CMD_SET_MODE);
    ASSERT_EVENTS_ModeSet_SIZE(0);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_SET_MODE, 14, Fw::CmdResponse::EXECUTION_ERROR);
    this->sendCmd_PING(0, 15, PingType::MCU);
    this->dispatch();
    this->pingReply(1, 0, 1, MODE_SD);
    ASSERT_EVENTS_ModeMismatch_SIZE(0);
    ASSERT_CMD_RESPONSE(1, KissCamV2Mgr::OPCODE_PING, 15, Fw::CmdResponse::OK);
}

void KissCamV2MgrTester::testNoFramesUntilCommanded() {
    this->tick(3);
    this->invoke_to_drvConnected(0);
    this->dispatch();
    this->tick(KissCamConfig::TLM_PERIOD_TICKS);
    ASSERT_EQ(this->m_frameCount, 0u);
    ASSERT_EVENTS_SIZE(0);
    ASSERT_CMD_RESPONSE_SIZE(0);
}

void KissCamV2MgrTester::testCommandsInAnyMode() {
    // camera mode unknown (no reply yet), then Sleep, then SD: no command is refused for the camera's mode
    for (U32 pass = 0; pass < 3; pass++) {
        const U8 mode = (pass == 2) ? MODE_SD : MODE_SLEEP;
        if (pass > 0) {
            this->setMode(mode);
        }
        this->clearHistory();
        const U32 base = this->m_frameCount;
        this->sendCmd_PING(0, 1, PingType::MCU);
        this->dispatch();
        this->assertFrame(CMD_PING, 0, 0, 0, 0, base + 1);
        this->pingReply(1, 0, 1, mode);
        this->sendCmd_READ_REGISTER(0, 2, 0x3012);
        this->dispatch();
        this->assertFrame(CMD_READ_REGISTER, 0x30, 0x12, 0, 0, base + 2);
        this->registerReply(0x3012, 5, mode);
        this->sendCmd_WRITE_REGISTER(0, 3, 0x3012, 6);
        this->dispatch();
        this->assertFrame(CMD_WRITE_REGISTER, 0x30, 0x12, 0, 6, base + 3);
        this->ack(CMD_WRITE_REGISTER, mode);
        this->startDownload(Slot::SLOT_1, MODE_SD, Resolution::PREVIEW, 4);
        for (U16 line = 0; line < PREVIEW_LINES; line++) {
            this->lineReply(line, PREVIEW_PIXELS, 0, mode);
        }
        ASSERT_EVENTS_DownloadComplete_SIZE(1);
        ASSERT_EVENTS_CommandRejected_SIZE(0);
        ASSERT_EVENTS_ModeMismatch_SIZE(0);
        ASSERT_CMD_RESPONSE_SIZE(4);
        for (U32 i = 0; i < 4; i++) {
            ASSERT_EQ(this->cmdResponseHistory->at(i).response, Fw::CmdResponse(Fw::CmdResponse::OK));
        }
    }
}

void KissCamV2MgrTester::testBusyRejection() {
    this->sendCmd_READ_REGISTER(0, 1, 0x3012);
    this->dispatch();
    ASSERT_EQ(this->m_frameCount, 1u);

    this->sendCmd_SET_MODE(0, 10, Mode::SD);
    this->sendCmd_WRITE_REGISTER(0, 11, 0x3012, 1);
    this->sendCmd_PING(0, 12, PingType::MCU);
    this->sendCmd_CAPTURE(0, 13, Slot::SLOT_2, CaptureMode::SD, DEFAULT_EXPOSURE, TestPattern::ON);
    this->sendCmd_DOWNLOAD(0, 14, Slot::SLOT_1, CaptureMode::SD, Resolution::FULL, 0);
    this->sendCmd_READ_REGISTER(0, 15, 0x3012);
    this->dispatch(6);
    ASSERT_EVENTS_CommandRejected_SIZE(6);
    const Operation::T ops[6] = {Operation::SET_MODE, Operation::WRITE_REGISTER, Operation::PING,
                                 Operation::CAPTURE,  Operation::DOWNLOAD,       Operation::READ_REGISTER};
    const FwOpcodeType opcodes[6] = {KissCamV2Mgr::OPCODE_SET_MODE, KissCamV2Mgr::OPCODE_WRITE_REGISTER,
                                     KissCamV2Mgr::OPCODE_PING,     KissCamV2Mgr::OPCODE_CAPTURE,
                                     KissCamV2Mgr::OPCODE_DOWNLOAD, KissCamV2Mgr::OPCODE_READ_REGISTER};
    for (U32 i = 0; i < 6; i++) {
        ASSERT_EVENTS_CommandRejected(i, ops[i], RejectCause::BUSY);
        ASSERT_CMD_RESPONSE(i, opcodes[i], 10 + i, Fw::CmdResponse::BUSY);
    }
    // DOWNLOAD_ABORT during a non-download operation: NO_DOWNLOAD, not BUSY
    this->sendCmd_DOWNLOAD_ABORT(0, 16);
    this->dispatch();
    ASSERT_EVENTS_CommandRejected_SIZE(7);
    ASSERT_EVENTS_CommandRejected(6, Operation::DOWNLOAD_ABORT, RejectCause::NO_DOWNLOAD);
    ASSERT_CMD_RESPONSE(6, KissCamV2Mgr::OPCODE_DOWNLOAD_ABORT, 16, Fw::CmdResponse::EXECUTION_ERROR);
    ASSERT_EQ(this->m_frameCount, 1u);
    // the operation in progress is unaffected
    this->registerReply(0x3012, DEFAULT_EXPOSURE);
    ASSERT_CMD_RESPONSE(7, KissCamV2Mgr::OPCODE_READ_REGISTER, 1, Fw::CmdResponse::OK);
    // every exchange of a CAPTURE is busy too
    this->clearHistory();
    this->sendCapture(Slot::SLOT_0, MODE_SD, DEFAULT_EXPOSURE, TestPattern::OFF, 20);
    for (U32 step = 0; step < 3; step++) {
        this->sendCmd_SET_MODE(0, 21 + step, Mode::SLEEP);
        this->dispatch();
        ASSERT_CMD_RESPONSE(step, KissCamV2Mgr::OPCODE_SET_MODE, 21 + step, Fw::CmdResponse::BUSY);
        const U8 cmds[3] = {CMD_SET_MODE, CMD_SET_EXPOSURE, CMD_CAPTURE};
        this->ack(cmds[step]);
    }
    ASSERT_CMD_RESPONSE(3, KissCamV2Mgr::OPCODE_CAPTURE, 20, Fw::CmdResponse::OK);
}

void KissCamV2MgrTester::testCaptureSequence() {
    // camera mode unknown: Set Mode, Set Exposure, Capture
    this->sendCapture(Slot::SLOT_3, MODE_SD, 300, TestPattern::ON, 1);
    ASSERT_TLM_CurrentOperation(0, Operation::CAPTURE);
    this->assertFrame(CMD_SET_MODE, MODE_SD, 0, 0, 0, 1);
    this->ack(CMD_SET_MODE, MODE_SD);
    ASSERT_EVENTS_ModeSet_SIZE(1);
    ASSERT_EVENTS_ModeSet(0, Mode::SD);
    ASSERT_TLM_Exposure_SIZE(0);
    this->assertFrame(CMD_SET_EXPOSURE, 0x01, 0x2C, 0, 0, 2);
    this->ack(CMD_SET_EXPOSURE, MODE_SD);
    ASSERT_TLM_Exposure(0, 300);
    ASSERT_CMD_RESPONSE_SIZE(0);
    ASSERT_EVENTS_CaptureComplete_SIZE(0);
    this->assertFrame(CMD_CAPTURE, 3, 1, 0, 0, 3);
    this->ack(CMD_CAPTURE, MODE_SD);  // the Capture ACK carries no payload
    ASSERT_EVENTS_CaptureComplete_SIZE(1);
    ASSERT_EVENTS_CaptureComplete(0, Slot::SLOT_3, TestPattern::ON, 300, Mode::SD);
    ASSERT_TLM_ImagesCaptured(0, 1);
    ASSERT_TLM_Exchanges(2, 3);
    ASSERT_CMD_RESPONSE_SIZE(1);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_CAPTURE, 1, Fw::CmdResponse::OK);
    ASSERT_EQ(this->tlmHistory_CurrentOperation->at(this->tlmHistory_CurrentOperation->size() - 1).arg,
              Operation::NONE);

    // camera already in the requested mode: no Set Mode; the exposure is always sent
    this->clearHistory();
    this->sendCapture(Slot::SLOT_0, MODE_SD, 300, TestPattern::OFF, 2);
    this->assertFrame(CMD_SET_EXPOSURE, 0x01, 0x2C, 0, 0, 4);
    this->ack(CMD_SET_EXPOSURE, MODE_SD);
    this->assertFrame(CMD_CAPTURE, 0, 0, 0, 0, 5);
    this->ack(CMD_CAPTURE, MODE_SD);
    ASSERT_EVENTS_ModeSet_SIZE(0);
    ASSERT_EVENTS_CaptureComplete(0, Slot::SLOT_0, TestPattern::OFF, 300, Mode::SD);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_CAPTURE, 2, Fw::CmdResponse::OK);

    // another mode: Set Mode again; the CAPTURE arguments override an earlier SET_MODE
    this->clearHistory();
    this->captureNominal(Slot::SLOT_1, MODE_ZOOM, 2, true);
    this->setMode(MODE_HD);
    this->captureNominal(Slot::SLOT_1, MODE_SD, 960, true);
    this->setMode(MODE_SLEEP);
    this->captureNominal(Slot::SLOT_1, MODE_SD, 960, true);
    // a SET_MODE to the mode of the CAPTURE makes its Set Mode unnecessary
    this->setMode(MODE_HD);
    this->captureNominal(Slot::SLOT_0, MODE_HD, 100, false);

    // an ACK with a 2-byte payload is malformed: no CaptureComplete, the exchange times out
    this->sendCapture(Slot::SLOT_0, MODE_HD, 100, TestPattern::OFF, 3);
    this->ack(CMD_SET_EXPOSURE, MODE_HD);
    const U8 payload[2] = {0x00, 0x0A};
    this->reply(CMD_CAPTURE, MODE_HD, payload, sizeof payload);
    ASSERT_EVENTS_FrameDiscarded_SIZE(1);
    ASSERT_EQ(this->eventHistory_FrameDiscarded->at(0).cause, DiscardCause::MALFORMED);
    ASSERT_EVENTS_CaptureComplete_SIZE(0);
    ASSERT_CMD_RESPONSE_SIZE(0);
    this->tick(KissCamConfig::REPLY_TIMEOUT_TICKS);
    ASSERT_EVENTS_ReplyTimeout_SIZE(1);
    ASSERT_EVENTS_ReplyTimeout(0, Operation::CAPTURE, CMD_CAPTURE);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_CAPTURE, 3, Fw::CmdResponse::EXECUTION_ERROR);
    ASSERT_EVENTS_CaptureComplete_SIZE(0);
    ASSERT_EQ(this->tlmHistory_ImagesCaptured->at(this->tlmHistory_ImagesCaptured->size() - 1).arg, 6u);
}

void KissCamV2MgrTester::testCaptureFailsEachStep() {
    const U8 cmds[3] = {CMD_SET_MODE, CMD_SET_EXPOSURE, CMD_CAPTURE};
    for (U32 failAt = 0; failAt < 3; failAt++) {
        for (U32 byTimeout = 0; byTimeout < 2; byTimeout++) {
            this->setMode(MODE_ZOOM);  // so that every CAPTURE(SD) starts with Set Mode
            this->m_frameCount = 0;
            this->sendCapture(Slot::SLOT_1, MODE_SD, DEFAULT_EXPOSURE, TestPattern::OFF, failAt);
            for (U32 step = 0; step < failAt; step++) {
                this->ack(cmds[step]);
            }
            ASSERT_EQ(this->m_frameCount, failAt + 1);
            ASSERT_EQ(this->m_lastFrame[1], cmds[failAt]);
            if (byTimeout == 1) {
                this->tick(KissCamConfig::REPLY_TIMEOUT_TICKS);
                ASSERT_EVENTS_ReplyTimeout_SIZE(1);
                ASSERT_EVENTS_ReplyTimeout(0, Operation::CAPTURE, cmds[failAt]);
            } else {
                // a refused Set Mode reports the mode the camera stayed in
                this->errorReply(cmds[failAt], 0x03, 7, (failAt == 0) ? MODE_ZOOM : MODE_SD);
                ASSERT_EVENTS_CameraError_SIZE(1);
                ASSERT_EVENTS_CameraError(0, Operation::CAPTURE, cmds[failAt], ErrorType::WRONG_MODE, 7);
            }
            ASSERT_EVENTS_ModeMismatch_SIZE(0);
            ASSERT_EVENTS_CaptureComplete_SIZE(0);
            ASSERT_CMD_RESPONSE_SIZE(1);
            ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_CAPTURE, failAt, Fw::CmdResponse::EXECUTION_ERROR);
            ASSERT_EQ(this->tlmHistory_CurrentOperation->at(this->tlmHistory_CurrentOperation->size() - 1).arg,
                      Operation::NONE);
            // no further frame after the failure
            ASSERT_EQ(this->m_frameCount, failAt + 1);
            this->clearHistory();
        }
    }
    this->tick(KissCamConfig::TLM_PERIOD_TICKS);
    ASSERT_EQ(this->tlmHistory_ImagesCaptured->at(this->tlmHistory_ImagesCaptured->size() - 1).arg, 0u);
}

void KissCamV2MgrTester::testNoCaptureInSleep() {
    // the camera was power-cycled without the power-on line being seen: the component still expects SD
    this->setMode(MODE_SD);
    this->sendCapture(Slot::SLOT_0, MODE_SD, DEFAULT_EXPOSURE, TestPattern::OFF, 1);
    this->assertFrame(CMD_SET_EXPOSURE, 0x02, 0xA0, 0, 0, 2);
    this->ack(CMD_SET_EXPOSURE, MODE_SLEEP);
    ASSERT_EVENTS_ModeMismatch_SIZE(1);
    ASSERT_EVENTS_ModeMismatch(0, Mode::SD, Mode::SLEEP);
    ASSERT_TLM_CameraMode(0, Mode::SLEEP);
    ASSERT_TLM_Exposure_SIZE(0);
    ASSERT_EVENTS_CaptureComplete_SIZE(0);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_CAPTURE, 1, Fw::CmdResponse::EXECUTION_ERROR);
    ASSERT_EQ(this->m_frameCount, 2u);  // no Capture frame
    // no automatic retry; the same command again sets the mode first
    this->tick(3);
    ASSERT_EQ(this->m_frameCount, 2u);
    this->clearHistory();
    this->captureNominal(Slot::SLOT_0, MODE_SD, DEFAULT_EXPOSURE, true);

    // the Set Mode of a CAPTURE acknowledged in Sleep: no Set Exposure, no Capture
    this->setMode(MODE_ZOOM);
    this->m_frameCount = 0;
    this->sendCapture(Slot::SLOT_0, MODE_SD, DEFAULT_EXPOSURE, TestPattern::OFF, 2);
    this->ack(CMD_SET_MODE, MODE_SLEEP);
    ASSERT_EVENTS_ModeMismatch(0, Mode::SD, Mode::SLEEP);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_CAPTURE, 2, Fw::CmdResponse::EXECUTION_ERROR);
    ASSERT_EQ(this->m_frameCount, 1u);

    // after the power-on line the camera is known to be in Sleep: CAPTURE sets the mode
    this->setMode(MODE_SD);
    this->powerOnLine();
    ASSERT_EVENTS_CameraPoweredOn_SIZE(1);
    this->clearHistory();
    this->powerOnLine();
    ASSERT_TLM_CameraMode_SIZE(1);
    ASSERT_TLM_CameraMode(0, Mode::SLEEP);
    this->sendCapture(Slot::SLOT_0, MODE_SD, DEFAULT_EXPOSURE, TestPattern::OFF, 20);
    ASSERT_EQ(this->m_lastFrame[1], CMD_SET_MODE);
    this->ack(CMD_SET_MODE);
    this->ack(CMD_SET_EXPOSURE);
    this->ack(CMD_CAPTURE);
    ASSERT_EVENTS_ModeMismatch_SIZE(0);
    ASSERT_EVENTS_CaptureComplete_SIZE(1);

    // a Set Mode with no answer, alone or inside a CAPTURE, leaves the mode unknown: a CAPTURE in the mode
    // expected before it still sends Set Mode
    for (U32 i = 0; i < 2; i++) {
        this->setMode(MODE_SD);
        if (i == 0) {
            this->sendCmd_SET_MODE(0, 21, Mode::HD);
            this->dispatch();
        } else {
            this->sendCapture(Slot::SLOT_0, MODE_HD, DEFAULT_EXPOSURE, TestPattern::OFF, 21);
        }
        this->tick(KissCamConfig::REPLY_TIMEOUT_TICKS);
        this->sendCapture(Slot::SLOT_0, MODE_SD, DEFAULT_EXPOSURE, TestPattern::OFF, 22);
        ASSERT_EQ(this->m_lastFrame[1], CMD_SET_MODE);
        this->ack(CMD_SET_MODE);
        this->ack(CMD_SET_EXPOSURE);
        this->ack(CMD_CAPTURE);
        ASSERT_EVENTS_ModeMismatch_SIZE(0);
    }
    // same after a refused Set Mode whose reply reports the requested mode
    this->setMode(MODE_SD);
    this->sendCmd_SET_MODE(0, 23, Mode::HD);
    this->dispatch();
    this->errorReply(CMD_SET_MODE, 0x04, 1, MODE_HD);
    this->sendCapture(Slot::SLOT_0, MODE_SD, DEFAULT_EXPOSURE, TestPattern::OFF, 24);
    ASSERT_EQ(this->m_lastFrame[1], CMD_SET_MODE);
    this->ack(CMD_SET_MODE);
    this->ack(CMD_SET_EXPOSURE);
    // a Capture acknowledged in another mode fails the command
    this->clearHistory();
    this->ack(CMD_CAPTURE, MODE_SLEEP);
    ASSERT_EVENTS_ModeMismatch_SIZE(1);
    ASSERT_EVENTS_ModeMismatch(0, Mode::SD, Mode::SLEEP);
    ASSERT_EVENTS_CaptureComplete_SIZE(0);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_CAPTURE, 24, Fw::CmdResponse::EXECUTION_ERROR);
}

void KissCamV2MgrTester::testExposureRangeCheck() {
    this->setMode(MODE_SD);
    const U16 rejected[2] = {KissCamConfig::EXPOSURE_MIN - 1, KissCamConfig::EXPOSURE_MAX + 1};
    for (U32 i = 0; i < 2; i++) {
        this->sendCapture(Slot::SLOT_0, MODE_SD, rejected[i], TestPattern::OFF, i);
        ASSERT_EVENTS_ExposureRejected_SIZE(i + 1);
        ASSERT_EVENTS_ExposureRejected(i, rejected[i], KissCamConfig::EXPOSURE_MIN, KissCamConfig::EXPOSURE_MAX);
        ASSERT_CMD_RESPONSE(i, KissCamV2Mgr::OPCODE_CAPTURE, i, Fw::CmdResponse::EXECUTION_ERROR);
        ASSERT_EQ(this->m_frameCount, 1u);
        ASSERT_EQ(this->tlmHistory_CurrentOperation->at(this->tlmHistory_CurrentOperation->size() - 1).arg,
                  Operation::NONE);
    }
    ASSERT_TLM_Exposure_SIZE(0);
    this->clearHistory();
    const U16 accepted[2] = {KissCamConfig::EXPOSURE_MIN, KissCamConfig::EXPOSURE_MAX};
    for (U32 i = 0; i < 2; i++) {
        this->captureNominal(Slot::SLOT_0, MODE_SD, accepted[i], false);
    }
    ASSERT_EVENTS_ExposureRejected_SIZE(0);
}

void KissCamV2MgrTester::testCommandFrameBytes() {
    this->sendCmd_PING(0, 0, PingType::MCU);
    this->dispatch();
    this->assertFrame(CMD_PING, 0x00, 0, 0, 0, 1);
    this->pingReply(1, 0, 1, MODE_SLEEP);
    this->sendCmd_PING(0, 0, PingType::MCU_AND_SENSOR);
    this->dispatch();
    this->assertFrame(CMD_PING, 0x01, 0, 0, 0, 2);
    this->pingReply(1, 0, 1, MODE_SLEEP);
    this->sendCmd_SET_MODE(0, 0, Mode::SLEEP);
    this->dispatch();
    this->assertFrame(CMD_SET_MODE, 0x00, 0, 0, 0, 3);
    this->ack(CMD_SET_MODE, MODE_SLEEP);
    this->sendCapture(Slot::SLOT_0, MODE_HD, 0x0234, TestPattern::OFF, 0);
    this->assertFrame(CMD_SET_MODE, 0x03, 0, 0, 0, 4);
    this->ack(CMD_SET_MODE, MODE_HD);
    this->assertFrame(CMD_SET_EXPOSURE, 0x02, 0x34, 0, 0, 5);
    this->ack(CMD_SET_EXPOSURE, MODE_HD);
    this->assertFrame(CMD_CAPTURE, 0x00, 0x00, 0, 0, 6);
    this->ack(CMD_CAPTURE, MODE_HD);
    this->sendCmd_READ_REGISTER(0, 0, 0xBEEF);
    this->dispatch();
    this->assertFrame(CMD_READ_REGISTER, 0xBE, 0xEF, 0, 0, 7);
    this->registerReply(0xBEEF, 1, MODE_HD);
    this->sendCmd_WRITE_REGISTER(0, 0, 0xBEEF, 0x1234);
    this->dispatch();
    this->assertFrame(CMD_WRITE_REGISTER, 0xBE, 0xEF, 0x12, 0x34, 8);
    this->ack(CMD_WRITE_REGISTER, MODE_HD);
    // HD preview download: slot byte 0..3, resolution byte 1, line number 16-bit MSB first
    this->sendCmd_DOWNLOAD(0, 0, Slot::SLOT_0, CaptureMode::HD, Resolution::PREVIEW, 0);
    this->dispatch();
    this->assertFrame(CMD_DOWNLOAD, 0x00, 0x01, 0x00, 0x00, 9);
    this->lineReply(0, PREVIEW_PIXELS, 0, MODE_HD);
    this->assertFrame(CMD_DOWNLOAD, 0x00, 0x01, 0x00, 0x01, 10);
    for (U16 line = 1; line < PREVIEW_LINES - 1; line++) {
        this->lineReply(line, PREVIEW_PIXELS, static_cast<U8>(line), MODE_HD);
    }
    this->assertFrame(CMD_DOWNLOAD, 0x00, 0x01, 0x00, PREVIEW_LINES - 1, 9 + PREVIEW_LINES - 1);
    this->lineReply(PREVIEW_LINES - 1, PREVIEW_PIXELS, 0, MODE_HD);
    this->assertFrame(CMD_DOWNLOAD, 0x01, 0x01, 0x00, 0x00, 9 + PREVIEW_LINES);  // slot 1 follows slot 0
    this->sendCmd_DOWNLOAD_ABORT(0, 0);
    this->dispatch();
    this->lineReply(0, PREVIEW_PIXELS, 0, MODE_HD);
    ASSERT_EVENTS_DownloadAborted_SIZE(1);
    // a full-resolution line request past 255 carries the MSB
    this->sendCmd_DOWNLOAD(0, 0, Slot::SLOT_0, CaptureMode::HD, Resolution::FULL, 0);
    this->dispatch();
    for (U16 line = 0; line < 0x0100; line++) {
        this->lineReply(line, FULL_PIXELS, static_cast<U8>(line), MODE_HD);
    }
    this->assertFrame(CMD_DOWNLOAD, 0x00, 0x00, 0x01, 0x00, 9 + PREVIEW_LINES + 1 + 0x0100);
}

void KissCamV2MgrTester::testChannelsFromReplies() {
    this->setMode(MODE_SD);
    this->sendCmd_PING(0, 0, PingType::MCU);
    this->dispatch();
    this->pingReply(12, 3, 0xABCD, MODE_SD);
    ASSERT_TLM_CameraUptime(0, 0xABCD);
    ASSERT_TLM_CameraValidCmds(0, 12);
    ASSERT_TLM_CameraInvalidCmds(0, 3);
    ASSERT_TLM_CameraMode(0, Mode::SD);

    this->sendCmd_READ_REGISTER(0, 0, 0x3012);
    this->dispatch();
    this->registerReply(0x3012, 0x0123);
    ASSERT_TLM_RegisterValue_SIZE(1);
    ASSERT_TLM_RegisterValue(0, RegisterValue(0x3012, 0x0123));

    this->sendCmd_WRITE_REGISTER(0, 0, 0x3040, 0x4567);
    this->dispatch();
    this->ack(CMD_WRITE_REGISTER);
    ASSERT_TLM_RegisterWritten_SIZE(1);
    ASSERT_TLM_RegisterWritten(0, RegisterValue(0x3040, 0x4567));
    ASSERT_TLM_RegisterValue_SIZE(1);

    this->sendCmd_READ_REGISTER(0, 0, 0x3000);
    this->dispatch();
    this->errorReply(CMD_READ_REGISTER, 0x02, 9);
    ASSERT_TLM_LastCameraError_SIZE(1);
    ASSERT_TLM_LastCameraError(0, CameraErrorInfo(CMD_READ_REGISTER, ErrorType::INVALID_PARAMETER, 9));
    ASSERT_TLM_CameraInvalidCmds(1, 9);
    ASSERT_EQ(this->tlmHistory_CameraErrors->at(this->tlmHistory_CameraErrors->size() - 1).arg, 1u);
    ASSERT_EQ(this->tlmHistory_Exchanges->at(this->tlmHistory_Exchanges->size() - 1).arg, 4u);
}

void KissCamV2MgrTester::testOutcomeEventPerCommand() {
    // OK outcomes
    this->sendCmd_SET_MODE(0, 1, Mode::SD);
    this->dispatch();
    this->ack(CMD_SET_MODE);
    ASSERT_EVENTS_ModeSet(0, Mode::SD);
    this->sendCmd_PING(0, 2, PingType::MCU);
    this->dispatch();
    this->pingReply(1, 2, 3);
    ASSERT_EVENTS_PingReply(0, PingType::MCU, 1, 2, 3);
    this->sendCapture(Slot::SLOT_1, MODE_SD, DEFAULT_EXPOSURE, TestPattern::OFF, 3);
    this->ack(CMD_SET_EXPOSURE);
    this->ack(CMD_CAPTURE);
    ASSERT_EVENTS_CaptureComplete(0, Slot::SLOT_1, TestPattern::OFF, DEFAULT_EXPOSURE, Mode::SD);
    this->sendCmd_READ_REGISTER(0, 4, 0x3012);
    this->dispatch();
    this->registerReply(0x3012, DEFAULT_EXPOSURE);
    ASSERT_EVENTS_RegisterRead_SIZE(1);
    ASSERT_EVENTS_RegisterRead(0, 0x3012, DEFAULT_EXPOSURE);
    this->sendCmd_WRITE_REGISTER(0, 5, 0x3012, 7);
    this->dispatch();
    this->ack(CMD_WRITE_REGISTER);
    ASSERT_EVENTS_RegisterWritten_SIZE(1);
    ASSERT_EVENTS_RegisterWritten(0, 0x3012, 7);
    ASSERT_CMD_RESPONSE_SIZE(5);
    for (U32 i = 0; i < 5; i++) {
        ASSERT_EQ(this->cmdResponseHistory->at(i).response, Fw::CmdResponse(Fw::CmdResponse::OK));
        ASSERT_EQ(this->cmdResponseHistory->at(i).cmdSeq, i + 1);
    }
    // rejected outcomes are reported by CommandRejected with the operation name
    this->clearHistory();
    this->sendCmd_CAPTURE(0, 6, Slot::SLOT_1, CaptureMode::HD, DEFAULT_EXPOSURE, TestPattern::OFF);
    this->sendCmd_DOWNLOAD_ABORT(0, 7);
    this->dispatch(2);
    ASSERT_EVENTS_CommandRejected_SIZE(2);
    ASSERT_EVENTS_CommandRejected(0, Operation::CAPTURE, RejectCause::HD_SLOT);
    ASSERT_EVENTS_CommandRejected(1, Operation::DOWNLOAD_ABORT, RejectCause::NO_DOWNLOAD);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_CAPTURE, 6, Fw::CmdResponse::EXECUTION_ERROR);
    ASSERT_CMD_RESPONSE(1, KissCamV2Mgr::OPCODE_DOWNLOAD_ABORT, 7, Fw::CmdResponse::EXECUTION_ERROR);
}

void KissCamV2MgrTester::testDownloadFullAndPreview() {
    this->setMode(MODE_SD);
    this->captureNominal(Slot::SLOT_2, MODE_SD, DEFAULT_EXPOSURE, false);
    const U32 base = this->m_frameCount;
    // FULL, SD: the product is allocated at the command, the header written on the first reply
    this->startDownload(Slot::SLOT_2, MODE_SD, Resolution::FULL, 1);
    ASSERT_PRODUCT_GET_SIZE(1);
    ASSERT_PRODUCT_GET(0, 0, Fw::DpContainer::getPacketSizeForDataSize(imageDataSize(FULL_LINES, FULL_PIXELS)));
    ASSERT_EVENTS_DownloadStarted_SIZE(0);
    for (U16 line = 0; line < FULL_LINES; line++) {
        this->assertFrame(CMD_DOWNLOAD, 2, 0, static_cast<U8>(line >> 8), static_cast<U8>(line & 0xFF),
                          base + 1 + line);
        this->lineReply(line, FULL_PIXELS, static_cast<U8>(line));
        ASSERT_EVENTS_DownloadStarted_SIZE(1);
    }
    ASSERT_EVENTS_DownloadStarted(0, Slot::SLOT_2, Mode::SD, Resolution::FULL, FULL_LINES);
    ASSERT_EQ(this->m_frameCount, base + FULL_LINES);
    ASSERT_EVENTS_DownloadComplete_SIZE(1);
    ASSERT_EVENTS_DownloadFailed_SIZE(0);
    const ImageHeader fullHeader(Slot::SLOT_2, Mode::SD, Resolution::FULL, 640, 480, DEFAULT_EXPOSURE, FULL_LINES);
    ASSERT_EQ(this->checkProduct(fullHeader, FULL_PIXELS, FULL_LINES, 2), FULL_LINES);
    ASSERT_EVENTS_DownloadComplete(0, Slot::SLOT_2, Mode::SD, Resolution::FULL, FULL_LINES,
                                   static_cast<U32>(FULL_LINES) * FULL_PIXELS);
    ASSERT_TLM_ProductsSent(0, 1);
    ASSERT_EQ(this->tlmHistory_LinesDownloaded->at(this->tlmHistory_LinesDownloaded->size() - 1).arg, FULL_LINES);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_DOWNLOAD, 1, Fw::CmdResponse::OK);
    ASSERT_EQ(this->tlmHistory_CurrentOperation->at(this->tlmHistory_CurrentOperation->size() - 1).arg,
              Operation::NONE);

    // PREVIEW, with mode ZOOM while the camera is in SD: the image mode is the argument, the camera's mode is
    // not consulted and a reply in SD is no mismatch
    this->clearHistory();
    this->m_frameCount = 0;
    this->startDownload(Slot::SLOT_3, MODE_ZOOM, Resolution::PREVIEW, 2);
    ASSERT_PRODUCT_GET(0, 0, Fw::DpContainer::getPacketSizeForDataSize(imageDataSize(PREVIEW_LINES, PREVIEW_PIXELS)));
    for (U16 line = 0; line < PREVIEW_LINES; line++) {
        this->assertFrame(CMD_DOWNLOAD, 3, 1, 0, static_cast<U8>(line), 1 + line);
        this->lineReply(line, PREVIEW_PIXELS, static_cast<U8>(line), MODE_SD);
    }
    ASSERT_EVENTS_ModeMismatch_SIZE(0);
    ASSERT_EVENTS_DownloadStarted(0, Slot::SLOT_3, Mode::ZOOM, Resolution::PREVIEW, PREVIEW_LINES);
    // SLOT_3 was not captured since the software started
    const ImageHeader previewHeader(Slot::SLOT_3, Mode::ZOOM, Resolution::PREVIEW, 64, 48, UNKNOWN_EXPOSURE,
                                    PREVIEW_LINES);
    ASSERT_EQ(this->checkProduct(previewHeader, PREVIEW_PIXELS, PREVIEW_LINES, 3), PREVIEW_LINES);
    ASSERT_EVENTS_DownloadComplete_SIZE(1);
    ASSERT_EVENTS_DownloadComplete(0, Slot::SLOT_3, Mode::ZOOM, Resolution::PREVIEW, PREVIEW_LINES,
                                   static_cast<U32>(PREVIEW_LINES) * PREVIEW_PIXELS);
    ASSERT_TLM_ProductsSent(0, 2);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_DOWNLOAD, 2, Fw::CmdResponse::OK);
}

void KissCamV2MgrTester::testDownloadHdFourSlots() {
    // with mode HD only SLOT_0 names the image (REQ-035), whatever mode the camera is in
    this->setMode(MODE_SD);
    this->sendCmd_CAPTURE(0, 1, Slot::SLOT_1, CaptureMode::HD, DEFAULT_EXPOSURE, TestPattern::OFF);
    this->sendCmd_DOWNLOAD(0, 2, Slot::SLOT_3, CaptureMode::HD, Resolution::PREVIEW, 0);
    this->dispatch(2);
    ASSERT_EVENTS_CommandRejected_SIZE(2);
    ASSERT_EVENTS_CommandRejected(0, Operation::CAPTURE, RejectCause::HD_SLOT);
    ASSERT_EVENTS_CommandRejected(1, Operation::DOWNLOAD, RejectCause::HD_SLOT);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_CAPTURE, 1, Fw::CmdResponse::EXECUTION_ERROR);
    ASSERT_CMD_RESPONSE(1, KissCamV2Mgr::OPCODE_DOWNLOAD, 2, Fw::CmdResponse::EXECUTION_ERROR);
    ASSERT_PRODUCT_GET_SIZE(0);
    ASSERT_EQ(this->m_frameCount, 1u);
    ASSERT_EQ(this->tlmHistory_CurrentOperation->at(this->tlmHistory_CurrentOperation->size() - 1).arg,
              Operation::NONE);
    this->clearHistory();
    this->captureNominal(Slot::SLOT_0, MODE_HD, DEFAULT_EXPOSURE, true);
    // the camera's mode at download does not matter: here it is back in SD
    this->setMode(MODE_SD);
    const U32 base = this->m_frameCount;
    // PREVIEW: slots 0, 1, 2, 3 in order into one product
    this->sendCmd_DOWNLOAD(0, 3, Slot::SLOT_0, CaptureMode::HD, Resolution::PREVIEW, 0);
    this->dispatch();
    const U16 hdLines = 4 * PREVIEW_LINES;
    ASSERT_PRODUCT_GET(0, 0, Fw::DpContainer::getPacketSizeForDataSize(imageDataSize(hdLines, PREVIEW_PIXELS)));
    for (U16 i = 0; i < hdLines; i++) {
        const U8 slot = static_cast<U8>(i / PREVIEW_LINES);
        const U16 line = static_cast<U16>(i % PREVIEW_LINES);
        this->assertFrame(CMD_DOWNLOAD, slot, 1, 0, static_cast<U8>(line), base + 1 + i);
        this->lineReply(line, PREVIEW_PIXELS, static_cast<U8>(line), MODE_SD);
    }
    ASSERT_EVENTS_DownloadStarted(0, Slot::SLOT_0, Mode::HD, Resolution::PREVIEW, hdLines);
    const ImageHeader header(Slot::SLOT_0, Mode::HD, Resolution::PREVIEW, 128, 96, DEFAULT_EXPOSURE, hdLines);
    ASSERT_EQ(this->checkProduct(header, PREVIEW_PIXELS, hdLines, 0), hdLines);
    ASSERT_EVENTS_DownloadComplete(0, Slot::SLOT_0, Mode::HD, Resolution::PREVIEW, hdLines,
                                   static_cast<U32>(hdLines) * PREVIEW_PIXELS);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_DOWNLOAD, 3, Fw::CmdResponse::OK);
    // FULL HD header geometry and line count
    this->clearHistory();
    this->sendCmd_DOWNLOAD(0, 4, Slot::SLOT_0, CaptureMode::HD, Resolution::FULL, 0);
    this->dispatch();
    ASSERT_PRODUCT_GET(0, 0, Fw::DpContainer::getPacketSizeForDataSize(imageDataSize(4 * FULL_LINES, FULL_PIXELS)));
    this->sendCmd_DOWNLOAD_ABORT(0, 5);
    this->dispatch();
    this->lineReply(0, FULL_PIXELS, 0, MODE_SD);
    ASSERT_EVENTS_DownloadStarted(0, Slot::SLOT_0, Mode::HD, Resolution::FULL, 4 * FULL_LINES);
    const ImageHeader fullHeader(Slot::SLOT_0, Mode::HD, Resolution::FULL, 1280, 960, DEFAULT_EXPOSURE, 4 * FULL_LINES);
    ASSERT_EQ(this->checkProduct(fullHeader, FULL_PIXELS, 1, 0), 1u);
    // one quadrant of the HD image as an SD image: the slot argument is free again
    this->clearHistory();
    this->startDownload(Slot::SLOT_2, MODE_SD, Resolution::PREVIEW, 6);
    for (U16 line = 0; line < PREVIEW_LINES; line++) {
        this->lineReply(line, PREVIEW_PIXELS, static_cast<U8>(line), MODE_SD);
    }
    const ImageHeader quadrant(Slot::SLOT_2, Mode::SD, Resolution::PREVIEW, 64, 48, DEFAULT_EXPOSURE, PREVIEW_LINES);
    ASSERT_EQ(this->checkProduct(quadrant, PREVIEW_PIXELS, PREVIEW_LINES, 2), PREVIEW_LINES);
}

void KissCamV2MgrTester::testSlotExposureRecord() {
    // each slot keeps the exposure of its last acknowledged Capture
    this->captureNominal(Slot::SLOT_1, MODE_SD, 100, true);
    this->captureNominal(Slot::SLOT_2, MODE_SD, 200, false);
    // a failed capture records nothing, although its Set Exposure was acknowledged
    this->sendCapture(Slot::SLOT_1, MODE_SD, 300, TestPattern::OFF, 1);
    this->ack(CMD_SET_EXPOSURE);
    ASSERT_TLM_Exposure(0, 300);
    this->errorReply(CMD_CAPTURE, 0x04, 1);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_CAPTURE, 1, Fw::CmdResponse::EXECUTION_ERROR);
    // a Capture sent and not answered, or answered in another mode, may have stored an image: unknown
    this->captureNominal(Slot::SLOT_2, MODE_SD, 200, false);
    this->captureNominal(Slot::SLOT_3, MODE_SD, 250, false);
    this->sendCapture(Slot::SLOT_2, MODE_SD, 300, TestPattern::OFF, 2);
    this->ack(CMD_SET_EXPOSURE);
    this->tick(KissCamConfig::REPLY_TIMEOUT_TICKS);
    this->sendCapture(Slot::SLOT_3, MODE_SD, 300, TestPattern::OFF, 3);
    this->ack(CMD_SET_EXPOSURE);
    this->ack(CMD_CAPTURE, MODE_ZOOM);
    ASSERT_EVENTS_ModeMismatch_SIZE(1);
    // a Capture refused by an error reply stored no image, also when that reply reports another mode
    this->sendCapture(Slot::SLOT_1, MODE_ZOOM, 300, TestPattern::OFF, 4);
    this->ack(CMD_SET_EXPOSURE, MODE_ZOOM);
    this->errorReply(CMD_CAPTURE, 0x04, 1, MODE_SD);
    ASSERT_EVENTS_ModeMismatch_SIZE(2);
    // the record survives a mode change and a camera restart (the images stay in the camera)
    this->setMode(MODE_ZOOM);
    this->powerOnLine();
    const U16 expected[4] = {UNKNOWN_EXPOSURE, 100, UNKNOWN_EXPOSURE, UNKNOWN_EXPOSURE};
    for (U8 slot = 0; slot < 4; slot++) {
        this->clearHistory();
        this->startDownload(static_cast<Slot::T>(slot), MODE_SD, Resolution::PREVIEW, slot);
        this->sendCmd_DOWNLOAD_ABORT(0, 9);
        this->dispatch();
        this->lineReply(0, PREVIEW_PIXELS, 0, MODE_SLEEP);
        const ImageHeader header(static_cast<Slot::T>(slot), Mode::SD, Resolution::PREVIEW, 64, 48, expected[slot],
                                 PREVIEW_LINES);
        ASSERT_EQ(this->checkProduct(header, PREVIEW_PIXELS, 1, slot), 1u);
    }
    // an HD capture fills the four slots; a later SD capture replaces one of them
    this->captureNominal(Slot::SLOT_0, MODE_HD, 400, true);
    this->captureNominal(Slot::SLOT_3, MODE_SD, 500, true);
    const U16 expectedHd[4] = {400, 400, 400, 500};
    for (U8 slot = 0; slot < 4; slot++) {
        this->clearHistory();
        this->startDownload(static_cast<Slot::T>(slot), MODE_SD, Resolution::PREVIEW, slot);
        this->sendCmd_DOWNLOAD_ABORT(0, 9);
        this->dispatch();
        this->lineReply(0, PREVIEW_PIXELS, 0, MODE_SD);
        const ImageHeader header(static_cast<Slot::T>(slot), Mode::SD, Resolution::PREVIEW, 64, 48, expectedHd[slot],
                                 PREVIEW_LINES);
        ASSERT_EQ(this->checkProduct(header, PREVIEW_PIXELS, 1, slot), 1u);
    }
}

void KissCamV2MgrTester::testDownloadPriority() {
    this->setMode(MODE_SD);
    this->downloadPreviewAtPriority(7, 7, 1);
    this->downloadPreviewAtPriority(1, 1, 2);
    this->downloadPreviewAtPriority(0xFFFFFFFF, 0xFFFFFFFF, 3);
    this->downloadPreviewAtPriority(0, static_cast<FwDpPriorityType>(KissCamConfig::IMAGE_DP_PRIORITY), 4);
    // priority 0 selects the IMAGE_DP_PRIORITY parameter; a non-zero argument still wins
    this->paramSet_IMAGE_DP_PRIORITY(33, Fw::ParamValid::VALID);
    this->component.loadParameters();
    this->downloadPreviewAtPriority(0, 33, 5);
    this->downloadPreviewAtPriority(7, 7, 6);
    // the parameter set by command
    this->clearHistory();
    this->paramSet_IMAGE_DP_PRIORITY(44, Fw::ParamValid::VALID);
    this->paramSend_IMAGE_DP_PRIORITY(0, 20);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_IMAGE_DP_PRIORITY_SET, 20, Fw::CmdResponse::OK);
    this->downloadPreviewAtPriority(0, 44, 7);
}

void KissCamV2MgrTester::testDownloadLineRetryAndFail() {
    this->setMode(MODE_SD);
    this->startDownload(Slot::SLOT_1, MODE_SD, Resolution::PREVIEW, 1);
    this->lineReply(0, PREVIEW_PIXELS, 0);
    this->lineReply(1, PREVIEW_PIXELS, 1);
    this->assertFrame(CMD_DOWNLOAD, 1, 1, 0, 2, 4);
    // a line reply with the wrong pixel count is discarded, not stored, and the line is re-requested on timeout
    this->lineReply(2, PREVIEW_PIXELS - 1, 2);
    this->lineReply(2, PREVIEW_PIXELS + 1, 2);
    ASSERT_EVENTS_FrameDiscarded_SIZE(2);
    ASSERT_EVENTS_FrameDiscarded(0, DiscardCause::MALFORMED, 71,
                                 head(0x40, CMD_DOWNLOAD, 0x01, 0x00, 0x41, 0x00, 0x02, 0x02));
    ASSERT_EVENTS_FrameDiscarded(1, DiscardCause::MALFORMED, 73,
                                 head(0x40, CMD_DOWNLOAD, 0x01, 0x00, 0x43, 0x00, 0x02, 0x02));
    ASSERT_EQ(this->tlmHistory_MalformedReplies->at(this->tlmHistory_MalformedReplies->size() - 1).arg, 2u);
    ASSERT_EQ(this->tlmHistory_DiscardedBytes->at(this->tlmHistory_DiscardedBytes->size() - 1).arg, 144u);
    ASSERT_EVENTS_LineRetry_SIZE(0);
    this->assertFrame(CMD_DOWNLOAD, 1, 1, 0, 2, 4);
    for (U8 attempt = 1; attempt <= KissCamConfig::LINE_RETRIES; attempt++) {
        this->tick(KissCamConfig::REPLY_TIMEOUT_TICKS);
        ASSERT_EVENTS_ReplyTimeout_SIZE(attempt);
        ASSERT_EVENTS_LineRetry_SIZE(attempt);
        ASSERT_EVENTS_LineRetry(attempt - 1, 2, attempt);
        this->assertFrame(CMD_DOWNLOAD, 1, 1, 0, 2, 4u + attempt);
        ASSERT_EVENTS_DownloadFailed_SIZE(0);
    }
    // an error reply on the last retry fails the download
    this->errorReply(CMD_DOWNLOAD, 0x02, 4);
    ASSERT_EVENTS_LineRetry_SIZE(KissCamConfig::LINE_RETRIES);
    ASSERT_EVENTS_DownloadFailed_SIZE(1);
    ASSERT_EVENTS_DownloadFailed(0, Slot::SLOT_1, 2, DownloadFailCause::LINE_FAILED);
    ASSERT_EVENTS_DownloadComplete_SIZE(0);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_DOWNLOAD, 1, Fw::CmdResponse::EXECUTION_ERROR);
    const ImageHeader header(Slot::SLOT_1, Mode::SD, Resolution::PREVIEW, 64, 48, UNKNOWN_EXPOSURE, PREVIEW_LINES);
    ASSERT_EQ(this->checkProduct(header, PREVIEW_PIXELS, 2, 1), 2u);
    ASSERT_EQ(this->tlmHistory_ProductsSent->at(this->tlmHistory_ProductsSent->size() - 1).arg, 1u);
    ASSERT_EQ(this->m_frameCount, 4u + KissCamConfig::LINE_RETRIES);
    ASSERT_EQ(this->tlmHistory_CurrentOperation->at(this->tlmHistory_CurrentOperation->size() - 1).arg,
              Operation::NONE);
}

void KissCamV2MgrTester::testDownloadFailedSendAndProductFull() {
    this->setMode(MODE_SD);
    // Download frame refused by the driver: the product allocated at the command is delivered empty
    this->m_sendStatus = Drv::ByteStreamStatus::OTHER_ERROR;
    this->sendCmd_DOWNLOAD(0, 1, Slot::SLOT_1, CaptureMode::SD, Resolution::PREVIEW, 0);
    this->dispatch();
    this->m_sendStatus = Drv::ByteStreamStatus::OP_OK;
    ASSERT_EVENTS_SendFailed_SIZE(1);
    ASSERT_EVENTS_SendFailed(0, Operation::DOWNLOAD, Drv::ByteStreamStatus::OTHER_ERROR);
    ASSERT_EVENTS_DownloadFailed_SIZE(1);
    ASSERT_EVENTS_DownloadFailed(0, Slot::SLOT_1, 0, DownloadFailCause::SEND_FAILED);
    ASSERT_EVENTS_DownloadStarted_SIZE(0);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_DOWNLOAD, 1, Fw::CmdResponse::EXECUTION_ERROR);
    ASSERT_PRODUCT_GET_SIZE(1);
    ASSERT_PRODUCT_SEND_SIZE(1);
    {
        Fw::DpContainer container(0, this->productSendHistory->at(0).buffer);
        ASSERT_EQ(container.deserializeHeader(), Fw::FW_SERIALIZE_OK);
        ASSERT_EQ(container.getDataSize(), 0u);  // no line reply arrived: no header, no lines
    }
    this->clearHistory();

    // Container full: a product one byte short of the requested size cannot take the last line
    this->m_productGetShrink = 1;
    this->startDownload(Slot::SLOT_1, MODE_SD, Resolution::PREVIEW, 3);
    const U16 linesThatFit = PREVIEW_LINES - 1;
    for (U16 line = 0; line <= linesThatFit; line++) {
        ASSERT_EVENTS_DownloadFailed_SIZE(0);
        this->lineReply(line, PREVIEW_PIXELS, static_cast<U8>(line));
    }
    this->m_productGetShrink = 0;
    ASSERT_EVENTS_DownloadFailed_SIZE(1);
    ASSERT_EVENTS_DownloadFailed(0, Slot::SLOT_1, linesThatFit, DownloadFailCause::PRODUCT_FULL);
    const ImageHeader header(Slot::SLOT_1, Mode::SD, Resolution::PREVIEW, 64, 48, UNKNOWN_EXPOSURE, PREVIEW_LINES);
    ASSERT_EQ(this->checkProduct(header, PREVIEW_PIXELS, linesThatFit, 1), linesThatFit);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_DOWNLOAD, 3, Fw::CmdResponse::EXECUTION_ERROR);
}

void KissCamV2MgrTester::testDownloadAbortCommanded() {
    this->setMode(MODE_SD);
    this->sendCmd_DOWNLOAD_ABORT(0, 1);
    this->dispatch();
    ASSERT_EVENTS_CommandRejected(0, Operation::DOWNLOAD_ABORT, RejectCause::NO_DOWNLOAD);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_DOWNLOAD_ABORT, 1, Fw::CmdResponse::EXECUTION_ERROR);
    this->clearHistory();

    this->startDownload(Slot::SLOT_3, MODE_SD, Resolution::FULL, 2);
    this->lineReply(0, FULL_PIXELS, 0);
    this->lineReply(1, FULL_PIXELS, 1);
    // the pixel-count check follows the full-resolution line length too
    {
        const U32 frames = this->m_frameCount;
        this->lineReply(2, FULL_PIXELS - 1, 2);
        ASSERT_EVENTS_FrameDiscarded_SIZE(1);
        ASSERT_EQ(this->eventHistory_FrameDiscarded->at(0).cause, DiscardCause::MALFORMED);
        ASSERT_EQ(this->m_frameCount, frames);
    }
    this->sendCmd_DOWNLOAD_ABORT(0, 3);
    this->dispatch();
    ASSERT_CMD_RESPONSE_SIZE(0);  // the pending line is still awaited
    ASSERT_EQ(this->m_frameCount, 4u);
    this->lineReply(2, FULL_PIXELS, 2);
    ASSERT_EQ(this->m_frameCount, 4u);  // no further request
    ASSERT_EVENTS_DownloadAborted_SIZE(1);
    ASSERT_EVENTS_DownloadAborted(0, Slot::SLOT_3, 3);
    ASSERT_EVENTS_DownloadFailed_SIZE(0);
    ASSERT_CMD_RESPONSE_SIZE(2);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_DOWNLOAD, 2, Fw::CmdResponse::OK);
    ASSERT_CMD_RESPONSE(1, KissCamV2Mgr::OPCODE_DOWNLOAD_ABORT, 3, Fw::CmdResponse::OK);
    const ImageHeader header(Slot::SLOT_3, Mode::SD, Resolution::FULL, 640, 480, UNKNOWN_EXPOSURE, FULL_LINES);
    ASSERT_EQ(this->checkProduct(header, FULL_PIXELS, 3, 3), 3u);
    ASSERT_EQ(this->tlmHistory_CurrentOperation->at(this->tlmHistory_CurrentOperation->size() - 1).arg,
              Operation::NONE);
    // abort while the pending line times out: no retry, abort completes
    this->clearHistory();
    this->startDownload(Slot::SLOT_1, MODE_SD, Resolution::PREVIEW, 4);
    this->sendCmd_DOWNLOAD_ABORT(0, 5);
    this->dispatch();
    this->tick(KissCamConfig::REPLY_TIMEOUT_TICKS);
    ASSERT_EVENTS_LineRetry_SIZE(0);
    ASSERT_EVENTS_DownloadAborted(0, Slot::SLOT_1, 0);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_DOWNLOAD, 4, Fw::CmdResponse::OK);
    ASSERT_CMD_RESPONSE(1, KissCamV2Mgr::OPCODE_DOWNLOAD_ABORT, 5, Fw::CmdResponse::OK);
    // abort before the first line reply; a second abort while one is pending is refused BUSY
    this->clearHistory();
    this->sendCmd_DOWNLOAD(0, 6, Slot::SLOT_2, CaptureMode::SD, Resolution::PREVIEW, 0);
    this->dispatch();
    this->sendCmd_DOWNLOAD_ABORT(0, 7);
    this->sendCmd_DOWNLOAD_ABORT(0, 8);
    this->dispatch(2);
    ASSERT_EVENTS_CommandRejected_SIZE(1);
    ASSERT_EVENTS_CommandRejected(0, Operation::DOWNLOAD_ABORT, RejectCause::BUSY);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_DOWNLOAD_ABORT, 8, Fw::CmdResponse::BUSY);
    this->lineReply(0, PREVIEW_PIXELS, 0);
    ASSERT_EVENTS_DownloadAborted_SIZE(1);
    ASSERT_EVENTS_DownloadAborted(0, Slot::SLOT_2, 1);
    ASSERT_PRODUCT_SEND_SIZE(1);
    ASSERT_CMD_RESPONSE(1, KissCamV2Mgr::OPCODE_DOWNLOAD, 6, Fw::CmdResponse::OK);
    ASSERT_CMD_RESPONSE(2, KissCamV2Mgr::OPCODE_DOWNLOAD_ABORT, 7, Fw::CmdResponse::OK);
}

void KissCamV2MgrTester::testReplyTimeoutTicks() {
    this->setMode(MODE_SD);
    this->sendCmd_PING(0, 1, PingType::MCU);
    this->dispatch();
    this->tick(KissCamConfig::REPLY_TIMEOUT_TICKS - 1);
    ASSERT_EVENTS_ReplyTimeout_SIZE(0);
    ASSERT_CMD_RESPONSE_SIZE(0);
    this->tick();
    ASSERT_EVENTS_ReplyTimeout_SIZE(1);
    ASSERT_EVENTS_ReplyTimeout(0, Operation::PING, CMD_PING);
    ASSERT_EQ(this->tlmHistory_Timeouts->at(this->tlmHistory_Timeouts->size() - 1).arg, 1u);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_PING, 1, Fw::CmdResponse::EXECUTION_ERROR);
    // a reply arriving on the last tick before expiry is accepted
    this->clearHistory();
    this->sendCmd_PING(0, 2, PingType::MCU);
    this->dispatch();
    this->tick(KissCamConfig::REPLY_TIMEOUT_TICKS - 1);
    this->pingReply(1, 0, 1);
    ASSERT_EVENTS_ReplyTimeout_SIZE(0);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_PING, 2, Fw::CmdResponse::OK);
    // the timeout counter restarts per exchange
    this->tick(KissCamConfig::REPLY_TIMEOUT_TICKS * 2);
    ASSERT_EVENTS_ReplyTimeout_SIZE(0);
    // a reply left incomplete when the exchange times out is discarded and does not frame the next reply
    this->clearHistory();
    this->sendCmd_PING(0, 3, PingType::MCU);
    this->dispatch();
    const U8 partial[5] = {0x40, 0x50, 0x01, 0x00, 0x04};
    this->receive(partial, sizeof partial, Drv::ByteStreamStatus::OP_OK);
    ASSERT_EVENTS_FrameDiscarded_SIZE(0);
    this->tick(KissCamConfig::REPLY_TIMEOUT_TICKS);
    ASSERT_EVENTS_ReplyTimeout_SIZE(1);
    ASSERT_EVENTS_FrameDiscarded_SIZE(1);
    ASSERT_EVENTS_FrameDiscarded(0, DiscardCause::MALFORMED, 5, head(0x40, 0x50, 0x01, 0x00, 0x04, 0, 0, 0));
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_PING, 3, Fw::CmdResponse::EXECUTION_ERROR);
    this->clearHistory();
    this->sendCmd_PING(0, 4, PingType::MCU);
    this->dispatch();
    this->pingReply(1, 0, 1);
    // the REPLY_TIMEOUT_TICKS parameter replaces the default, also for an exchange already waiting
    this->clearHistory();
    this->paramSet_REPLY_TIMEOUT_TICKS(3, Fw::ParamValid::VALID);
    this->component.loadParameters();
    this->sendCmd_PING(0, 5, PingType::MCU);
    this->dispatch();
    this->tick(2);
    ASSERT_EVENTS_ReplyTimeout_SIZE(0);
    this->tick();
    ASSERT_EVENTS_ReplyTimeout_SIZE(1);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_PING, 5, Fw::CmdResponse::EXECUTION_ERROR);
    this->clearHistory();
    this->sendCmd_PING(0, 6, PingType::MCU);
    this->dispatch();
    this->tick(2);
    this->paramSet_REPLY_TIMEOUT_TICKS(2 * KissCamConfig::REPLY_TIMEOUT_TICKS, Fw::ParamValid::VALID);
    this->component.loadParameters();
    this->tick(2 * KissCamConfig::REPLY_TIMEOUT_TICKS - 3);
    ASSERT_EVENTS_ReplyTimeout_SIZE(0);
    this->tick();
    ASSERT_EVENTS_ReplyTimeout_SIZE(1);
    // the parameter set by command
    this->clearHistory();
    this->paramSet_REPLY_TIMEOUT_TICKS(4, Fw::ParamValid::VALID);
    this->paramSend_REPLY_TIMEOUT_TICKS(0, 20);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_REPLY_TIMEOUT_TICKS_SET, 20, Fw::CmdResponse::OK);
    this->sendCmd_PING(0, 21, PingType::MCU);
    this->dispatch();
    this->tick(3);
    ASSERT_EVENTS_ReplyTimeout_SIZE(0);
    this->tick();
    ASSERT_EVENTS_ReplyTimeout_SIZE(1);
    // 0 selects the default
    this->clearHistory();
    this->paramSet_REPLY_TIMEOUT_TICKS(0, Fw::ParamValid::VALID);
    this->component.loadParameters();
    this->sendCmd_PING(0, 7, PingType::MCU);
    this->dispatch();
    this->tick(KissCamConfig::REPLY_TIMEOUT_TICKS - 1);
    ASSERT_EVENTS_ReplyTimeout_SIZE(0);
    this->tick();
    ASSERT_EVENTS_ReplyTimeout_SIZE(1);
    this->clearHistory();
    this->sendCmd_PING(0, 8, PingType::MCU);
    this->dispatch();
    this->pingReply(1, 0, 1);
    ASSERT_EVENTS_FrameDiscarded_SIZE(0);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_PING, 8, Fw::CmdResponse::OK);
    // a fragment received while idle is discarded when the next exchange starts
    this->clearHistory();
    this->receive(partial, sizeof partial, Drv::ByteStreamStatus::OP_OK);
    ASSERT_EVENTS_FrameDiscarded_SIZE(0);
    this->sendCmd_PING(0, 5, PingType::MCU);
    this->dispatch();
    ASSERT_EVENTS_FrameDiscarded_SIZE(1);
    ASSERT_EVENTS_FrameDiscarded(0, DiscardCause::NO_OPERATION, 5, head(0x40, 0x50, 0x01, 0x00, 0x04, 0, 0, 0));
    this->pingReply(1, 0, 1);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_PING, 5, Fw::CmdResponse::OK);
}

void KissCamV2MgrTester::testCameraErrorReply() {
    this->setMode(MODE_SD);
    this->sendCapture(Slot::SLOT_1, MODE_SD, DEFAULT_EXPOSURE, TestPattern::OFF, 1);
    this->ack(CMD_SET_EXPOSURE);
    this->errorReply(CMD_CAPTURE, 0x03, 42);
    ASSERT_EVENTS_CameraError_SIZE(1);
    ASSERT_EVENTS_CameraError(0, Operation::CAPTURE, CMD_CAPTURE, ErrorType::WRONG_MODE, 42);
    ASSERT_TLM_LastCameraError(0, CameraErrorInfo(CMD_CAPTURE, ErrorType::WRONG_MODE, 42));
    ASSERT_TLM_CameraErrors(0, 1);
    ASSERT_EVENTS_CaptureComplete_SIZE(0);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_CAPTURE, 1, Fw::CmdResponse::EXECUTION_ERROR);
    // an error reply naming another command is not this exchange's reply
    this->sendCmd_PING(0, 2, PingType::MCU);
    this->dispatch();
    this->errorReply(CMD_CAPTURE, 0x01, 43);
    ASSERT_EVENTS_CameraError_SIZE(1);
    ASSERT_EVENTS_FrameDiscarded_SIZE(1);
    ASSERT_CMD_RESPONSE_SIZE(1);
    this->pingReply(1, 0, 1);
    ASSERT_CMD_RESPONSE(1, KissCamV2Mgr::OPCODE_PING, 2, Fw::CmdResponse::OK);
}

void KissCamV2MgrTester::testMalformedAndStrayFrames() {
    this->setMode(MODE_SD);
    // no operation in progress
    this->pingReply(1, 0, 1);
    ASSERT_EVENTS_FrameDiscarded_SIZE(1);
    ASSERT_EVENTS_FrameDiscarded(0, DiscardCause::NO_OPERATION, 10,
                                 head(0x40, 0x50, 0x01, 0x00, 0x04, 0x01, 0x00, 0x00));
    ASSERT_TLM_DiscardedBytes(0, 10);

    this->sendCmd_PING(0, 1, PingType::MCU);
    this->dispatch();
    // wrong command byte
    this->ack(CMD_SET_MODE);
    ASSERT_EVENTS_FrameDiscarded_SIZE(2);
    ASSERT_EVENTS_FrameDiscarded(1, DiscardCause::WRONG_COMMAND, 6, head(0x40, 0x4D, 0x01, 0x00, 0x00, 0x0D, 0, 0));
    ASSERT_TLM_DiscardedBytes(1, 16);
    // bad length: declared length larger than the assembler
    const U8 tooLong[6] = {START, CMD_PING, MODE_SD, 0x02, 0x83, END};
    this->receive(tooLong, sizeof tooLong);
    ASSERT_EVENTS_FrameDiscarded_SIZE(3);
    ASSERT_EVENTS_FrameDiscarded(2, DiscardCause::MALFORMED, 6, head(0x40, 0x50, 0x01, 0x02, 0x83, 0x0D, 0, 0));
    ASSERT_TLM_MalformedReplies(0, 1);
    // missing terminator: the frame ends on a byte other than 0x0D, then resync on the next 0x40
    const U8 noEnd[10] = {START, CMD_PING, MODE_SD, 0x00, 0x04, 1, 2, 3, 4, 0x55};
    this->receive(noEnd, sizeof noEnd);
    ASSERT_EVENTS_FrameDiscarded_SIZE(4);
    ASSERT_EVENTS_FrameDiscarded(3, DiscardCause::MALFORMED, 10, head(0x40, 0x50, 0x01, 0x00, 0x04, 1, 2, 3));
    ASSERT_TLM_MalformedReplies(1, 2);
    // stray bytes before a start byte are discarded; the frame after them is accepted
    const U8 stray[13] = {0x11, 0x22, 0x33, START, CMD_PING, MODE_SD, 0x00, 0x04, 9, 8, 0x00, 0x07, END};
    this->receive(stray, sizeof stray);
    ASSERT_EVENTS_FrameDiscarded_SIZE(5);
    ASSERT_EVENTS_FrameDiscarded(4, DiscardCause::MALFORMED, 3, head(0x11, 0x22, 0x33, 0, 0, 0, 0, 0));
    ASSERT_EVENTS_PingReply_SIZE(1);
    ASSERT_EVENTS_PingReply(0, PingType::MCU, 9, 8, 7);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_PING, 1, Fw::CmdResponse::OK);
    // late reply after the exchange timed out
    this->sendCmd_PING(0, 2, PingType::MCU);
    this->dispatch();
    this->tick(KissCamConfig::REPLY_TIMEOUT_TICKS);
    this->pingReply(1, 0, 1);
    ASSERT_EVENTS_FrameDiscarded_SIZE(6);
    ASSERT_EVENTS_FrameDiscarded(5, DiscardCause::NO_OPERATION, 10,
                                 head(0x40, 0x50, 0x01, 0x00, 0x04, 0x01, 0x00, 0x00));
    // non-OK buffer with data: discarded and returned; a null notice has nothing to return
    const U8 junk[4] = {1, 2, 3, 4};
    this->receive(junk, sizeof junk, Drv::ByteStreamStatus::OTHER_ERROR);
    ASSERT_EVENTS_FrameDiscarded_SIZE(7);
    ASSERT_EVENTS_FrameDiscarded(6, DiscardCause::MALFORMED, 4, head(1, 2, 3, 4, 0, 0, 0, 0));
    this->receive(nullptr, 0, Drv::ByteStreamStatus::RECV_NO_DATA);
    ASSERT_EVENTS_FrameDiscarded_SIZE(7);
    ASSERT_EQ(this->tlmHistory_DiscardedBytes->at(this->tlmHistory_DiscardedBytes->size() - 1).arg, 49u);
    // replies that cannot be decoded are malformed and leave the exchange pending: an error reply of the
    // wrong length or with an unknown error type, an acknowledgement of the wrong length, a mode byte that
    // is not a Mode, a Download line without its line number
    this->sendCmd_PING(0, 3, PingType::MCU);
    this->dispatch();
    const U8 shortError[2] = {CMD_PING, 0x01};
    this->reply(CMD_ERROR, MODE_SD, shortError, sizeof shortError);
    const U8 unknownType[3] = {CMD_PING, 0x05, 1};
    this->reply(CMD_ERROR, MODE_SD, unknownType, sizeof unknownType);
    const U8 shortPing[3] = {1, 2, 3};
    this->reply(CMD_PING, MODE_SD, shortPing, sizeof shortPing);
    const U8 pingPayload[4] = {1, 2, 0, 3};
    this->reply(CMD_PING, 0x04, pingPayload, sizeof pingPayload);
    ASSERT_EQ(this->tlmHistory_MalformedReplies->at(this->tlmHistory_MalformedReplies->size() - 1).arg, 8u);
    ASSERT_EVENTS_CameraError_SIZE(0);
    ASSERT_CMD_RESPONSE_SIZE(2);
    this->pingReply(1, 0, 1);
    ASSERT_CMD_RESPONSE(2, KissCamV2Mgr::OPCODE_PING, 3, Fw::CmdResponse::OK);
    this->startDownload(Slot::SLOT_1, MODE_SD, Resolution::PREVIEW, 4);
    const U8 shortLine[1] = {0};
    this->reply(CMD_DOWNLOAD, MODE_SD, shortLine, sizeof shortLine);
    ASSERT_EQ(this->tlmHistory_MalformedReplies->at(this->tlmHistory_MalformedReplies->size() - 1).arg, 9u);
    ASSERT_EVENTS_DownloadFailed_SIZE(0);
    this->lineReply(0, PREVIEW_PIXELS, 0);
    ASSERT_EQ(this->tlmHistory_LinesDownloaded->at(this->tlmHistory_LinesDownloaded->size() - 1).arg, 1u);
    // FrameDiscarded is throttled after ten; SET_MODE clears the throttle
    ASSERT_EVENTS_FrameDiscarded_SIZE(10);
    for (U16 line = 1; line < PREVIEW_LINES; line++) {
        this->lineReply(line, PREVIEW_PIXELS, 0);
    }
    ASSERT_EVENTS_DownloadComplete_SIZE(1);
    this->ack(CMD_PING);  // no operation in progress: discarded, the event throttled
    ASSERT_EVENTS_FrameDiscarded_SIZE(10);
    this->sendCmd_SET_MODE(0, 5, Mode::SD);
    this->dispatch();
    this->ack(CMD_PING);  // not the reply to the pending Set Mode
    ASSERT_EVENTS_FrameDiscarded_SIZE(11);
    ASSERT_EVENTS_FrameDiscarded(10, DiscardCause::WRONG_COMMAND, 6, head(0x40, 0x50, 0x01, 0x00, 0x00, 0x0D, 0, 0));
}

void KissCamV2MgrTester::testPowerOnBanner() {
    const FrameHead bannerHead = head(0x4d, 0x56, 0x50, 0x20, 0x43, 0x61, 0x6d, 0x65);  // "MVP Came"
    // idle: the line is discarded as stray bytes (REQ-020) and reported as a normal power-on
    this->powerOnLine();
    ASSERT_EVENTS_FrameDiscarded_SIZE(1);
    ASSERT_EVENTS_FrameDiscarded(0, DiscardCause::MALFORMED, 21, bannerHead);
    ASSERT_TLM_DiscardedBytes(0, 21);
    ASSERT_EVENTS_CameraPoweredOn_SIZE(1);
    // split across two receive buffers: still one discard of 21 bytes
    this->powerOnLine(10);
    ASSERT_EVENTS_FrameDiscarded_SIZE(2);
    ASSERT_EVENTS_FrameDiscarded(1, DiscardCause::MALFORMED, 21, bannerHead);
    ASSERT_TLM_DiscardedBytes(1, 42);
    ASSERT_EVENTS_CameraPoweredOn_SIZE(2);
    // noise before the line, line split across buffers: the noise is its own discard
    U8 mixed[12] = {0xAA, 0x55};
    ::memcpy(&mixed[2], KissCamV2Mgr::POWER_ON_LINE, 10);
    this->receive(mixed, sizeof mixed, Drv::ByteStreamStatus::OP_OK);
    ASSERT_EVENTS_FrameDiscarded_SIZE(3);
    ASSERT_EVENTS_FrameDiscarded(2, DiscardCause::MALFORMED, 2, head(0xAA, 0x55, 0, 0, 0, 0, 0, 0));
    ASSERT_EVENTS_CameraPoweredOn_SIZE(2);
    this->receive(&KissCamV2Mgr::POWER_ON_LINE[10], 11, Drv::ByteStreamStatus::OP_OK);
    ASSERT_EVENTS_FrameDiscarded_SIZE(4);
    ASSERT_EVENTS_FrameDiscarded(3, DiscardCause::MALFORMED, 21, bannerHead);
    ASSERT_TLM_DiscardedBytes(3, 65);
    ASSERT_EVENTS_CameraPoweredOn_SIZE(3);
    // a malformed frame (oversize length) immediately followed by the line in one buffer
    U8 bad[5 + 21] = {START, CMD_PING, MODE_SD, 0xFF, 0xFF};
    ::memcpy(&bad[5], KissCamV2Mgr::POWER_ON_LINE, 21);
    this->receive(bad, sizeof bad, Drv::ByteStreamStatus::OP_OK);
    ASSERT_EVENTS_FrameDiscarded_SIZE(6);
    ASSERT_EVENTS_FrameDiscarded(4, DiscardCause::MALFORMED, 5, head(START, CMD_PING, MODE_SD, 0xFF, 0xFF, 0, 0, 0));
    ASSERT_EVENTS_FrameDiscarded(5, DiscardCause::MALFORMED, 21, bannerHead);
    ASSERT_TLM_DiscardedBytes(5, 91);
    ASSERT_EVENTS_CameraPoweredOn_SIZE(4);
    ASSERT_EVENTS_CameraRestarted_SIZE(0);
    ASSERT_EQ(this->m_frameCount, 0u);
    ASSERT_CMD_RESPONSE_SIZE(0);
    // the camera is now expected in Sleep: a reply in Sleep is no mismatch, one in SD is
    this->sendCmd_PING(0, 1, PingType::MCU);
    this->dispatch();
    this->pingReply(1, 0, 1, MODE_SLEEP);
    ASSERT_EVENTS_ModeMismatch_SIZE(0);
    this->setMode(MODE_SD);  // also clears the FrameDiscarded throttle
    this->powerOnLine();
    this->sendCmd_PING(0, 2, PingType::MCU);
    this->dispatch();
    this->pingReply(1, 0, 1, MODE_SD);
    ASSERT_EVENTS_ModeMismatch(0, Mode::SLEEP, Mode::SD);
    // mid-download, split across two buffers
    this->clearHistory();
    this->startDownload(Slot::SLOT_1, MODE_SD, Resolution::PREVIEW, 1);
    this->lineReply(0, PREVIEW_PIXELS, 0);
    this->lineReply(1, PREVIEW_PIXELS, 1);
    this->powerOnLine(5);
    ASSERT_EVENTS_FrameDiscarded(0, DiscardCause::MALFORMED, 21, bannerHead);
    ASSERT_EVENTS_CameraRestarted_SIZE(1);
    ASSERT_EVENTS_CameraRestarted(0, Operation::DOWNLOAD);
    ASSERT_EVENTS_CameraPoweredOn_SIZE(0);
    ASSERT_EVENTS_DownloadFailed_SIZE(1);
    ASSERT_EVENTS_DownloadFailed(0, Slot::SLOT_1, 2, DownloadFailCause::CAMERA_RESTART);
    const ImageHeader header(Slot::SLOT_1, Mode::SD, Resolution::PREVIEW, 64, 48, UNKNOWN_EXPOSURE, PREVIEW_LINES);
    ASSERT_EQ(this->checkProduct(header, PREVIEW_PIXELS, 2, 1), 2u);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_DOWNLOAD, 1, Fw::CmdResponse::EXECUTION_ERROR);
    ASSERT_EQ(this->tlmHistory_CurrentOperation->at(this->tlmHistory_CurrentOperation->size() - 1).arg,
              Operation::NONE);
    // CameraPoweredOn is throttled; SET_MODE clears the throttle
    this->setMode(MODE_SD);
    for (U32 i = 0; i < 7; i++) {
        this->powerOnLine();
    }
    ASSERT_EVENTS_CameraPoweredOn_SIZE(5);
    this->setMode(MODE_SD);
    this->powerOnLine();
    ASSERT_EVENTS_CameraPoweredOn_SIZE(1);
    // mid-capture: no further frame
    this->clearHistory();
    this->sendCapture(Slot::SLOT_0, MODE_SD, DEFAULT_EXPOSURE, TestPattern::OFF, 2);
    this->ack(CMD_SET_MODE);
    const U32 frames = this->m_frameCount;
    this->powerOnLine();
    ASSERT_EVENTS_CameraRestarted(0, Operation::CAPTURE);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_CAPTURE, 2, Fw::CmdResponse::EXECUTION_ERROR);
    ASSERT_EQ(this->m_frameCount, frames);
    // the camera is in Sleep again: the next CAPTURE sets the mode
    this->clearHistory();
    this->captureNominal(Slot::SLOT_0, MODE_SD, DEFAULT_EXPOSURE, true);
    // a framed reply following the line in the same buffer is still parsed, after the operation has failed
    this->sendCmd_PING(0, 3, PingType::MCU);
    this->dispatch();
    U8 bytes[KissCamV2Mgr::POWER_ON_LINE_SIZE + 10];
    ::memcpy(bytes, KissCamV2Mgr::POWER_ON_LINE, KissCamV2Mgr::POWER_ON_LINE_SIZE);
    const U8 ping[10] = {0x40, CMD_PING, MODE_SLEEP, 0x00, 0x04, 0x01, 0x00, 0x00, 0x07, 0x0D};
    ::memcpy(&bytes[KissCamV2Mgr::POWER_ON_LINE_SIZE], ping, sizeof ping);
    this->receive(bytes, sizeof bytes, Drv::ByteStreamStatus::OP_OK);
    ASSERT_EVENTS_FrameDiscarded_SIZE(2);
    ASSERT_EVENTS_FrameDiscarded(0, DiscardCause::MALFORMED, 21, bannerHead);
    ASSERT_EVENTS_FrameDiscarded(1, DiscardCause::NO_OPERATION, 10,
                                 head(0x40, CMD_PING, MODE_SLEEP, 0x00, 0x04, 0x01, 0x00, 0x00));
    ASSERT_EVENTS_CameraRestarted_SIZE(1);
    ASSERT_EVENTS_CameraRestarted(0, Operation::PING);
    ASSERT_EVENTS_PingReply_SIZE(0);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_PING, 3, Fw::CmdResponse::EXECUTION_ERROR);
    // a run ending in a false prefix ("M") at the buffer end is kept until the next framed byte drops it
    this->clearHistory();
    const U8 falsePrefix[2] = {0x11, 0x4D};
    this->receive(falsePrefix, sizeof falsePrefix, Drv::ByteStreamStatus::OP_OK);
    ASSERT_EVENTS_FrameDiscarded_SIZE(1);
    ASSERT_EVENTS_FrameDiscarded(0, DiscardCause::MALFORMED, 1, head(0x11, 0, 0, 0, 0, 0, 0, 0));
    this->sendCmd_PING(0, 4, PingType::MCU);
    this->dispatch();
    this->pingReply(1, 0, 1, MODE_SLEEP);
    ASSERT_EVENTS_FrameDiscarded_SIZE(2);
    ASSERT_EVENTS_FrameDiscarded(1, DiscardCause::MALFORMED, 1, head(0x4D, 0, 0, 0, 0, 0, 0, 0));
    ASSERT_EVENTS_PingReply_SIZE(1);
    ASSERT_EVENTS_CameraRestarted_SIZE(0);
    ASSERT_EVENTS_CameraPoweredOn_SIZE(0);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_PING, 4, Fw::CmdResponse::OK);
}

void KissCamV2MgrTester::testSplitAndCrPayloadReply() {
    this->setMode(MODE_SD);
    this->startDownload(Slot::SLOT_1, MODE_SD, Resolution::PREVIEW, 1);
    // one line reply (72 bytes) whose pixels are all 0x0D, delivered in three buffers
    U8 frame[72];
    frame[0] = START;
    frame[1] = CMD_DOWNLOAD;
    frame[2] = MODE_SD;
    frame[3] = 0x00;
    frame[4] = 0x42;
    frame[5] = 0x00;
    frame[6] = 0x00;
    ::memset(&frame[7], END, PREVIEW_PIXELS);
    frame[71] = END;
    this->receive(frame, 3);
    this->receive(&frame[3], 40);
    ASSERT_EQ(this->m_frameCount, 2u);  // still waiting for the rest of the line
    ASSERT_EVENTS_FrameDiscarded_SIZE(0);
    this->receive(&frame[43], 29);
    ASSERT_EVENTS_FrameDiscarded_SIZE(0);
    this->assertFrame(CMD_DOWNLOAD, 1, 1, 0, 1, 3);
    ASSERT_EQ(this->tlmHistory_LinesDownloaded->at(this->tlmHistory_LinesDownloaded->size() - 1).arg, 1u);
    // two replies in one buffer: the second line follows the first
    U8 two[2 * 72];
    ::memcpy(two, frame, 72);
    ::memcpy(&two[72], frame, 72);
    two[6] = 0x01;
    two[72 + 6] = 0x02;
    this->receive(two, sizeof two);
    this->assertFrame(CMD_DOWNLOAD, 1, 1, 0, 3, 5);
    ASSERT_EQ(this->tlmHistory_LinesDownloaded->at(this->tlmHistory_LinesDownloaded->size() - 1).arg, 3u);
    // a reply echoing the wrong line number is not this exchange's reply
    this->lineReply(7, PREVIEW_PIXELS, 0);
    ASSERT_EVENTS_FrameDiscarded_SIZE(1);
    ASSERT_EVENTS_FrameDiscarded(0, DiscardCause::WRONG_COMMAND, 72,
                                 head(0x40, 0x44, 0x01, 0x00, 0x42, 0x00, 0x07, 0x00));
    this->assertFrame(CMD_DOWNLOAD, 1, 1, 0, 3, 5);
}

void KissCamV2MgrTester::testModeMismatch() {
    // camera mode unknown: the mode byte of the first reply, an error reply here, is not checked ...
    this->sendCmd_PING(0, 1, PingType::MCU);
    this->dispatch();
    this->errorReply(CMD_PING, 0x01, 4, MODE_HD);
    ASSERT_EVENTS_ModeMismatch_SIZE(0);
    ASSERT_TLM_CameraMode(0, Mode::HD);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_PING, 1, Fw::CmdResponse::EXECUTION_ERROR);
    // ... and becomes the expected mode
    this->clearHistory();
    this->sendCmd_PING(0, 2, PingType::MCU);
    this->dispatch();
    this->pingReply(1, 0, 1, MODE_SD);
    ASSERT_EVENTS_ModeMismatch_SIZE(1);
    ASSERT_EVENTS_ModeMismatch(0, Mode::HD, Mode::SD);
    ASSERT_EVENTS_PingReply_SIZE(0);
    ASSERT_TLM_CameraMode(0, Mode::SD);
    ASSERT_TLM_Exchanges_SIZE(0);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_PING, 2, Fw::CmdResponse::EXECUTION_ERROR);
    // the reported mode is expected from then on: the same command again succeeds
    this->clearHistory();
    this->sendCmd_PING(0, 3, PingType::MCU);
    this->dispatch();
    this->pingReply(1, 0, 1, MODE_SD);
    ASSERT_EVENTS_ModeMismatch_SIZE(0);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_PING, 3, Fw::CmdResponse::OK);
    // register commands are checked too
    const U8 cmds[2] = {CMD_READ_REGISTER, CMD_WRITE_REGISTER};
    for (U32 i = 0; i < 2; i++) {
        this->setMode(MODE_SD);
        if (i == 0) {
            this->sendCmd_READ_REGISTER(0, 4, 0x3012);
            this->dispatch();
            this->registerReply(0x3012, 1, MODE_ZOOM);
        } else {
            this->sendCmd_WRITE_REGISTER(0, 4, 0x3012, 1);
            this->dispatch();
            this->ack(cmds[i], MODE_ZOOM);
        }
        ASSERT_EVENTS_ModeMismatch(0, Mode::SD, Mode::ZOOM);
        ASSERT_EVENTS_RegisterRead_SIZE(0);
        // the write the camera acknowledged is recorded although the command fails
        ASSERT_EVENTS_RegisterWritten_SIZE(i);
        ASSERT_CMD_RESPONSE(
            0, cmds[i] == CMD_READ_REGISTER ? KissCamV2Mgr::OPCODE_READ_REGISTER : KissCamV2Mgr::OPCODE_WRITE_REGISTER,
            4, Fw::CmdResponse::EXECUTION_ERROR);
    }
    ASSERT_EVENTS_RegisterWritten(0, 0x3012, 1);
    ASSERT_TLM_RegisterWritten(0, RegisterValue(0x3012, 1));
    ASSERT_EVENTS_RegisterWritesLost_SIZE(0);
    // ... so the next Set Mode reports it lost
    this->clearHistory();
    this->sendCmd_SET_MODE(0, 7, Mode::SD);
    this->dispatch();
    this->ack(CMD_SET_MODE, MODE_SD);
    ASSERT_EVENTS_RegisterWritesLost_SIZE(1);
    ASSERT_EVENTS_RegisterWritesLost(0, Mode::SD);
    // acknowledged in Sleep, where the sensor is held in reset: not recorded
    this->clearHistory();
    this->sendCmd_WRITE_REGISTER(0, 8, 0x3012, 1);
    this->dispatch();
    this->ack(CMD_WRITE_REGISTER, MODE_SLEEP);
    ASSERT_EVENTS_ModeMismatch(0, Mode::SD, Mode::SLEEP);
    ASSERT_EVENTS_RegisterWritten_SIZE(0);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_WRITE_REGISTER, 8, Fw::CmdResponse::EXECUTION_ERROR);
    this->clearHistory();
    this->sendCmd_SET_MODE(0, 9, Mode::SD);
    this->dispatch();
    this->ack(CMD_SET_MODE, MODE_SD);
    ASSERT_EVENTS_RegisterWritesLost_SIZE(0);
    // a line reply in another mode ends the download
    this->setMode(MODE_SD);
    this->startDownload(Slot::SLOT_1, MODE_SD, Resolution::PREVIEW, 5);
    this->lineReply(0, PREVIEW_PIXELS, 0, MODE_HD);
    ASSERT_EVENTS_ModeMismatch(0, Mode::SD, Mode::HD);
    ASSERT_EVENTS_DownloadFailed(0, Slot::SLOT_1, 0, DownloadFailCause::LINE_FAILED);
    ASSERT_PRODUCT_SEND_SIZE(1);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_DOWNLOAD, 5, Fw::CmdResponse::EXECUTION_ERROR);
    // an error reply carries the mode byte too
    this->setMode(MODE_SD);
    this->sendCmd_READ_REGISTER(0, 6, 0x3012);
    this->dispatch();
    this->errorReply(CMD_READ_REGISTER, 0x03, 1, MODE_SLEEP);
    ASSERT_EVENTS_CameraError_SIZE(1);
    ASSERT_EVENTS_ModeMismatch_SIZE(1);
    ASSERT_EVENTS_ModeMismatch(0, Mode::SD, Mode::SLEEP);
    ASSERT_TLM_CameraMode(0, Mode::SLEEP);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_READ_REGISTER, 6, Fw::CmdResponse::EXECUTION_ERROR);
    // in a download it ends the download instead of re-requesting the line
    this->setMode(MODE_SD);
    const U32 frames = this->m_frameCount;
    this->startDownload(Slot::SLOT_1, MODE_SD, Resolution::PREVIEW, 7);
    this->errorReply(CMD_DOWNLOAD, 0x03, 2, MODE_SLEEP);
    ASSERT_EVENTS_ModeMismatch(0, Mode::SD, Mode::SLEEP);
    ASSERT_EVENTS_LineRetry_SIZE(0);
    ASSERT_EVENTS_DownloadFailed(0, Slot::SLOT_1, 0, DownloadFailCause::LINE_FAILED);
    ASSERT_EQ(this->m_frameCount, frames + 1);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_DOWNLOAD, 7, Fw::CmdResponse::EXECUTION_ERROR);
    // a refused Set Mode reporting the mode the camera stayed in: no mismatch, that mode stays expected
    this->setMode(MODE_SD);
    this->sendCmd_SET_MODE(0, 8, Mode::HD);
    this->dispatch();
    this->errorReply(CMD_SET_MODE, 0x04, 3, MODE_SD);
    ASSERT_EVENTS_ModeMismatch_SIZE(0);
    ASSERT_EVENTS_CameraError_SIZE(1);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_SET_MODE, 8, Fw::CmdResponse::EXECUTION_ERROR);
    this->sendCapture(Slot::SLOT_0, MODE_SD, DEFAULT_EXPOSURE, TestPattern::OFF, 9);
    ASSERT_EQ(this->m_lastFrame[1], CMD_SET_EXPOSURE);
    this->ack(CMD_SET_EXPOSURE);
    this->ack(CMD_CAPTURE);
    // one reporting the requested mode: no mismatch either, and the camera's mode is unknown afterwards, so
    // the next reply is not checked and a CAPTURE in the requested mode still sends Set Mode
    this->clearHistory();
    this->sendCmd_SET_MODE(0, 10, Mode::ZOOM);
    this->dispatch();
    this->errorReply(CMD_SET_MODE, 0x04, 3, MODE_ZOOM);
    ASSERT_EVENTS_ModeMismatch_SIZE(0);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_SET_MODE, 10, Fw::CmdResponse::EXECUTION_ERROR);
    this->sendCapture(Slot::SLOT_0, MODE_ZOOM, DEFAULT_EXPOSURE, TestPattern::OFF, 11);
    ASSERT_EQ(this->m_lastFrame[1], CMD_SET_MODE);
    this->ack(CMD_SET_MODE, MODE_ZOOM);
    this->ack(CMD_SET_EXPOSURE, MODE_ZOOM);
    this->ack(CMD_CAPTURE, MODE_ZOOM);
    ASSERT_EVENTS_ModeMismatch_SIZE(0);
    ASSERT_CMD_RESPONSE(1, KissCamV2Mgr::OPCODE_CAPTURE, 11, Fw::CmdResponse::OK);
    // any other mode is a mismatch
    this->clearHistory();
    this->sendCmd_SET_MODE(0, 12, Mode::HD);
    this->dispatch();
    this->errorReply(CMD_SET_MODE, 0x04, 3, MODE_SLEEP);
    ASSERT_EVENTS_ModeMismatch(0, Mode::ZOOM, Mode::SLEEP);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_SET_MODE, 12, Fw::CmdResponse::EXECUTION_ERROR);
}

void KissCamV2MgrTester::testReadRegister() {
    this->setMode(MODE_SD);
    this->sendCmd_READ_REGISTER(0, 2, 0x3012);
    this->dispatch();
    this->assertFrame(CMD_READ_REGISTER, 0x30, 0x12, 0, 0, 2);
    // address echo mismatch: discarded, exchange still pending
    this->registerReply(0x3013, 0x0100);
    ASSERT_EVENTS_FrameDiscarded_SIZE(1);
    ASSERT_EVENTS_FrameDiscarded(0, DiscardCause::WRONG_COMMAND, 10,
                                 head(0x40, 0x52, 0x01, 0x00, 0x04, 0x30, 0x13, 0x01));
    ASSERT_EVENTS_RegisterRead_SIZE(0);
    this->registerReply(0x3012, 0x0100);
    ASSERT_EVENTS_RegisterRead(0, 0x3012, 0x0100);
    ASSERT_TLM_RegisterValue(0, RegisterValue(0x3012, 0x0100));
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_READ_REGISTER, 2, Fw::CmdResponse::OK);
}

void KissCamV2MgrTester::testWriteRegister() {
    this->setMode(MODE_SD);
    this->sendCmd_WRITE_REGISTER(0, 1, 0x3012, 0x0155);
    this->dispatch();
    ASSERT_TLM_CurrentOperation(0, Operation::WRITE_REGISTER);
    this->assertFrame(CMD_WRITE_REGISTER, 0x30, 0x12, 0x01, 0x55, 2);
    // an ACK with a payload is malformed: the exchange stays pending
    const U8 payload[4] = {0x30, 0x12, 0x01, 0x55};
    this->reply(CMD_WRITE_REGISTER, MODE_SD, payload, sizeof payload);
    ASSERT_EVENTS_FrameDiscarded_SIZE(1);
    ASSERT_EVENTS_RegisterWritten_SIZE(0);
    ASSERT_CMD_RESPONSE_SIZE(0);
    this->ack(CMD_WRITE_REGISTER);
    ASSERT_EVENTS_RegisterWritten_SIZE(1);
    ASSERT_EVENTS_RegisterWritten(0, 0x3012, 0x0155);
    ASSERT_TLM_RegisterWritten_SIZE(1);
    ASSERT_TLM_RegisterWritten(0, RegisterValue(0x3012, 0x0155));
    ASSERT_TLM_Exposure_SIZE(0);  // a write to the exposure register is not the Exposure channel
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_WRITE_REGISTER, 1, Fw::CmdResponse::OK);
    ASSERT_EQ(this->m_frameCount, 2u);

    // a CAPTURE in the same mode sends no Set Mode: the write survives, no warning
    this->clearHistory();
    this->sendCapture(Slot::SLOT_0, MODE_SD, DEFAULT_EXPOSURE, TestPattern::OFF, 2);
    this->assertFrame(CMD_SET_EXPOSURE, 0x02, 0xA0, 0, 0, 3);
    this->ack(CMD_SET_EXPOSURE);
    this->ack(CMD_CAPTURE);
    ASSERT_EVENTS_RegisterWritesLost_SIZE(0);
    // a CAPTURE in another mode resets the registers: warned once
    this->sendCapture(Slot::SLOT_0, MODE_ZOOM, DEFAULT_EXPOSURE, TestPattern::OFF, 3);
    this->ack(CMD_SET_MODE, MODE_ZOOM);
    ASSERT_EVENTS_RegisterWritesLost_SIZE(1);
    ASSERT_EVENTS_RegisterWritesLost(0, Mode::ZOOM);
    this->ack(CMD_SET_EXPOSURE, MODE_ZOOM);
    this->ack(CMD_CAPTURE, MODE_ZOOM);
    this->clearHistory();
    this->sendCmd_SET_MODE(0, 0, Mode::SD);
    this->dispatch();
    this->ack(CMD_SET_MODE);
    ASSERT_EVENTS_ModeSet_SIZE(1);
    ASSERT_EVENTS_RegisterWritesLost_SIZE(0);
    this->clearHistory();

    // SET_MODE after a write, to the same mode too
    this->sendCmd_WRITE_REGISTER(0, 4, 0x3040, 1);
    this->dispatch();
    this->ack(CMD_WRITE_REGISTER);
    this->sendCmd_SET_MODE(0, 5, Mode::SD);
    this->dispatch();
    this->ack(CMD_SET_MODE);
    ASSERT_EVENTS_RegisterWritesLost_SIZE(1);
    ASSERT_EVENTS_RegisterWritesLost(0, Mode::SD);
    ASSERT_EVENTS_ModeSet_SIZE(1);
    ASSERT_CMD_RESPONSE(1, KissCamV2Mgr::OPCODE_SET_MODE, 5, Fw::CmdResponse::OK);

    // a refused or unanswered write is no write
    this->clearHistory();
    this->sendCmd_WRITE_REGISTER(0, 6, 0x3040, 1);
    this->dispatch();
    this->errorReply(CMD_WRITE_REGISTER, 0x02, 1);
    ASSERT_EVENTS_CameraError(0, Operation::WRITE_REGISTER, CMD_WRITE_REGISTER, ErrorType::INVALID_PARAMETER, 1);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_WRITE_REGISTER, 6, Fw::CmdResponse::EXECUTION_ERROR);
    this->sendCmd_WRITE_REGISTER(0, 7, 0x3040, 1);
    this->dispatch();
    this->tick(KissCamConfig::REPLY_TIMEOUT_TICKS);
    ASSERT_EVENTS_ReplyTimeout(0, Operation::WRITE_REGISTER, CMD_WRITE_REGISTER);
    ASSERT_CMD_RESPONSE(1, KissCamV2Mgr::OPCODE_WRITE_REGISTER, 7, Fw::CmdResponse::EXECUTION_ERROR);
    ASSERT_EVENTS_RegisterWritten_SIZE(0);
    ASSERT_TLM_RegisterWritten_SIZE(0);
    this->clearHistory();
    this->sendCmd_SET_MODE(0, 0, Mode::HD);
    this->dispatch();
    this->ack(CMD_SET_MODE, MODE_HD);
    ASSERT_EVENTS_ModeSet_SIZE(1);
    ASSERT_EVENTS_RegisterWritesLost_SIZE(0);

    // a Set Mode acknowledged in another mode is a mismatch: the registers are reported lost then, once
    this->sendCmd_WRITE_REGISTER(0, 10, 0x3040, 1);
    this->dispatch();
    this->ack(CMD_WRITE_REGISTER, MODE_HD);
    this->clearHistory();
    this->sendCmd_PING(0, 11, PingType::MCU);
    this->dispatch();
    this->pingReply(1, 0, 1, MODE_ZOOM);
    ASSERT_EVENTS_ModeMismatch_SIZE(1);
    ASSERT_EVENTS_RegisterWritesLost_SIZE(1);
    ASSERT_EVENTS_RegisterWritesLost(0, Mode::ZOOM);
    this->sendCapture(Slot::SLOT_0, MODE_ZOOM, DEFAULT_EXPOSURE, TestPattern::OFF, 12);
    ASSERT_EQ(this->m_lastFrame[1], CMD_SET_EXPOSURE);
    this->ack(CMD_SET_EXPOSURE, MODE_ZOOM);
    this->ack(CMD_CAPTURE, MODE_ZOOM);
    ASSERT_EVENTS_RegisterWritesLost_SIZE(1);
    this->setMode(MODE_HD);

    // a Set Mode whose outcome is unknown may have reset the registers: reported lost then, not again later
    this->sendCmd_WRITE_REGISTER(0, 13, 0x3040, 1);
    this->dispatch();
    this->ack(CMD_WRITE_REGISTER, MODE_HD);
    this->clearHistory();
    this->sendCmd_SET_MODE(0, 14, Mode::SD);
    this->dispatch();
    this->tick(KissCamConfig::REPLY_TIMEOUT_TICKS);
    ASSERT_EVENTS_ReplyTimeout(0, Operation::SET_MODE, CMD_SET_MODE);
    ASSERT_EVENTS_RegisterWritesLost_SIZE(1);
    ASSERT_EVENTS_RegisterWritesLost(0, Mode::SD);
    this->sendCmd_PING(0, 15, PingType::MCU);
    this->dispatch();
    this->pingReply(1, 0, 1, MODE_SD);  // the mode is learned again: no mismatch
    this->sendCapture(Slot::SLOT_0, MODE_SD, DEFAULT_EXPOSURE, TestPattern::OFF, 16);
    ASSERT_EQ(this->m_lastFrame[1], CMD_SET_EXPOSURE);
    this->ack(CMD_SET_EXPOSURE);
    this->ack(CMD_CAPTURE);
    ASSERT_EVENTS_ModeMismatch_SIZE(0);
    ASSERT_EVENTS_RegisterWritesLost_SIZE(1);
    this->sendCmd_WRITE_REGISTER(0, 17, 0x3040, 1);
    this->dispatch();
    this->ack(CMD_WRITE_REGISTER);
    this->clearHistory();
    this->sendCmd_SET_MODE(0, 18, Mode::HD);
    this->dispatch();
    this->errorReply(CMD_SET_MODE, 0x03, 1, MODE_HD);  // refused, reporting the requested mode
    ASSERT_EVENTS_RegisterWritesLost_SIZE(1);
    ASSERT_EVENTS_RegisterWritesLost(0, Mode::HD);
    this->sendCmd_SET_MODE(0, 19, Mode::HD);
    this->dispatch();
    this->ack(CMD_SET_MODE, MODE_HD);
    ASSERT_EVENTS_RegisterWritesLost_SIZE(1);

    // the camera's power-on line resets the registers itself: the later mode change loses nothing
    this->sendCmd_WRITE_REGISTER(0, 8, 0x3040, 1);
    this->dispatch();
    this->ack(CMD_WRITE_REGISTER, MODE_HD);
    this->powerOnLine();
    this->clearHistory();
    this->sendCmd_SET_MODE(0, 9, Mode::SD);
    this->dispatch();
    this->ack(CMD_SET_MODE);
    ASSERT_EVENTS_ModeSet_SIZE(1);
    ASSERT_EVENTS_RegisterWritesLost_SIZE(0);
}

void KissCamV2MgrTester::testSendAndAllocationFailure() {
    // the first frame of every command refused by the driver
    this->m_sendStatus = Drv::ByteStreamStatus::SEND_RETRY;
    this->sendCmd_PING(0, 1, PingType::MCU);
    this->dispatch();
    ASSERT_EVENTS_SendFailed(0, Operation::PING, Drv::ByteStreamStatus::SEND_RETRY);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_PING, 1, Fw::CmdResponse::EXECUTION_ERROR);
    ASSERT_EQ(this->tlmHistory_CurrentOperation->at(this->tlmHistory_CurrentOperation->size() - 1).arg,
              Operation::NONE);
    this->m_sendStatus = Drv::ByteStreamStatus::OTHER_ERROR;
    this->sendCmd_CAPTURE(0, 2, Slot::SLOT_1, CaptureMode::SD, DEFAULT_EXPOSURE, TestPattern::OFF);
    this->sendCmd_DOWNLOAD(0, 3, Slot::SLOT_1, CaptureMode::SD, Resolution::FULL, 0);
    this->sendCmd_READ_REGISTER(0, 4, 0x3012);
    this->sendCmd_SET_MODE(0, 5, Mode::SD);
    this->sendCmd_WRITE_REGISTER(0, 6, 0x3012, 1);
    this->dispatch(5);
    ASSERT_EVENTS_SendFailed_SIZE(6);
    const Operation::T ops[6] = {Operation::PING,          Operation::CAPTURE,  Operation::DOWNLOAD,
                                 Operation::READ_REGISTER, Operation::SET_MODE, Operation::WRITE_REGISTER};
    for (U32 i = 1; i < 6; i++) {
        ASSERT_EVENTS_SendFailed(i, ops[i], Drv::ByteStreamStatus::OTHER_ERROR);
    }
    ASSERT_EVENTS_DownloadFailed_SIZE(1);
    ASSERT_EVENTS_DownloadFailed(0, Slot::SLOT_1, 0, DownloadFailCause::SEND_FAILED);
    ASSERT_PRODUCT_GET_SIZE(1);  // the product allocated at the command is delivered empty
    ASSERT_PRODUCT_SEND_SIZE(1);
    ASSERT_CMD_RESPONSE_SIZE(6);
    for (U32 i = 0; i < 6; i++) {
        ASSERT_EQ(this->cmdResponseHistory->at(i).cmdSeq, i + 1);
        ASSERT_EQ(this->cmdResponseHistory->at(i).response, Fw::CmdResponse(Fw::CmdResponse::EXECUTION_ERROR));
    }
    ASSERT_EVENTS_ModeSet_SIZE(0);
    ASSERT_EVENTS_RegisterWritten_SIZE(0);
    // a later frame of a CAPTURE refused
    this->m_sendStatus = Drv::ByteStreamStatus::OP_OK;
    this->clearHistory();
    this->sendCapture(Slot::SLOT_1, MODE_SD, DEFAULT_EXPOSURE, TestPattern::OFF, 7);
    this->m_sendStatus = Drv::ByteStreamStatus::OTHER_ERROR;
    this->ack(CMD_SET_MODE);
    ASSERT_EVENTS_SendFailed(0, Operation::CAPTURE, Drv::ByteStreamStatus::OTHER_ERROR);
    ASSERT_EVENTS_CaptureComplete_SIZE(0);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_CAPTURE, 7, Fw::CmdResponse::EXECUTION_ERROR);
    this->m_sendStatus = Drv::ByteStreamStatus::OP_OK;
    this->clearHistory();
    // product allocation failure
    this->m_productGetStatus = Fw::Success::FAILURE;
    const U32 frames = this->m_frameCount;
    this->sendCmd_DOWNLOAD(0, 8, Slot::SLOT_1, CaptureMode::SD, Resolution::FULL, 0);
    this->dispatch();
    ASSERT_EVENTS_ProductAllocationFailed_SIZE(1);
    ASSERT_EVENTS_ProductAllocationFailed(0, static_cast<U32>(imageDataSize(FULL_LINES, FULL_PIXELS)));
    ASSERT_EVENTS_DownloadStarted_SIZE(0);
    ASSERT_PRODUCT_SEND_SIZE(0);
    ASSERT_CMD_RESPONSE(0, KissCamV2Mgr::OPCODE_DOWNLOAD, 8, Fw::CmdResponse::EXECUTION_ERROR);
    ASSERT_EQ(this->m_frameCount, frames);  // no Download frame
    ASSERT_EQ(this->tlmHistory_CurrentOperation->at(this->tlmHistory_CurrentOperation->size() - 1).arg,
              Operation::NONE);
}

void KissCamV2MgrTester::testQueueFullHooks() {
    // fill the queue with commands that will not be dispatched yet, then overflow each input
    for (U32 i = 0; i < TEST_INSTANCE_QUEUE_DEPTH; i++) {
        this->sendCmd_PING(0, i, PingType::MCU);
    }
    this->sendCmd_SET_MODE(0, 100, Mode::SD);
    this->sendCmd_WRITE_REGISTER(0, 101, 0x3012, 1);
    this->sendCmd_PING(0, 102, PingType::MCU);
    this->sendCmd_CAPTURE(0, 103, Slot::SLOT_1, CaptureMode::SD, DEFAULT_EXPOSURE, TestPattern::OFF);
    this->sendCmd_DOWNLOAD(0, 104, Slot::SLOT_1, CaptureMode::SD, Resolution::FULL, 0);
    this->sendCmd_DOWNLOAD_ABORT(0, 105);
    this->sendCmd_READ_REGISTER(0, 106, 0x3012);
    const FwOpcodeType opcodes[7] = {KissCamV2Mgr::OPCODE_SET_MODE,     KissCamV2Mgr::OPCODE_WRITE_REGISTER,
                                     KissCamV2Mgr::OPCODE_PING,         KissCamV2Mgr::OPCODE_CAPTURE,
                                     KissCamV2Mgr::OPCODE_DOWNLOAD,     KissCamV2Mgr::OPCODE_DOWNLOAD_ABORT,
                                     KissCamV2Mgr::OPCODE_READ_REGISTER};
    ASSERT_CMD_RESPONSE_SIZE(7);
    for (U32 i = 0; i < 7; i++) {
        ASSERT_CMD_RESPONSE(i, opcodes[i], 100 + i, Fw::CmdResponse::BUSY);
    }
    const U8 bytes[3] = {1, 2, 3};
    Fw::Buffer buffer(this->m_rxStore, sizeof bytes);
    ::memcpy(this->m_rxStore, bytes, sizeof bytes);
    this->invoke_to_drvReceiveIn(0, buffer, Drv::ByteStreamStatus::OP_OK);
    ASSERT_from_drvReceiveReturnOut_SIZE(1);
    this->invoke_to_pingIn(0, 7);
    this->invoke_to_pingIn(0, 8);
    this->invoke_to_pingIn(0, 9);
    this->invoke_to_run(0, 0);
    this->invoke_to_run(0, 0);  // the hook cleared the atomic, so this tick is attempted and dropped too
    this->dispatch(TEST_INSTANCE_QUEUE_DEPTH);
    ASSERT_from_pingOut_SIZE(0);
    ASSERT_EVENTS_QueueOverflow_SIZE(0);
    // the next tick reports the drops per source
    this->tick();
    ASSERT_EVENTS_QueueOverflow_SIZE(4);
    ASSERT_EVENTS_QueueOverflow(0, QueueInput::COMMAND, 7);
    ASSERT_EVENTS_QueueOverflow(1, QueueInput::UART_RECEIVE, 1);
    ASSERT_EVENTS_QueueOverflow(2, QueueInput::RUN_TICK, 2);
    ASSERT_EVENTS_QueueOverflow(3, QueueInput::HEALTH_PING, 3);
    ASSERT_EQ(this->tlmHistory_QueueOverflows->at(this->tlmHistory_QueueOverflows->size() - 1).arg, 13u);
    this->tick();
    ASSERT_EVENTS_QueueOverflow_SIZE(4);
    // QueueOverflow is throttled after ten; SET_MODE clears the throttle
    this->tick(KissCamConfig::REPLY_TIMEOUT_TICKS);  // the accepted PING times out: no operation in progress
    this->clearHistory();
    for (U32 cycle = 0; cycle < 3; cycle++) {
        this->overflowCycle();
    }
    ASSERT_EVENTS_QueueOverflow_SIZE(6);  // 16 fired since boot, the throttle stops at 10 (4 before clearHistory)
    ASSERT_EQ(this->tlmHistory_QueueOverflows->at(this->tlmHistory_QueueOverflows->size() - 1).arg, 13u + 12u);
    this->sendCmd_SET_MODE(0, 200, Mode::SD);
    this->dispatch();
    this->clearHistory();
    this->overflowCycle();
    ASSERT_EVENTS_QueueOverflow_SIZE(4);
    ASSERT_EVENTS_QueueOverflow(0, QueueInput::COMMAND, 1);
}

void KissCamV2MgrTester::testPeriodicChannelWrite() {
    this->tick();
    ASSERT_TLM_CurrentOperation_SIZE(1);
    ASSERT_TLM_Exchanges_SIZE(1);
    ASSERT_TLM_Exchanges(0, 0);
    ASSERT_TLM_QueueOverflows(0, 0);
    ASSERT_TLM_CameraMode_SIZE(0);  // camera channels only on reply
    this->tick(KissCamConfig::TLM_PERIOD_TICKS - 1);
    ASSERT_TLM_CurrentOperation_SIZE(1);
    this->tick();
    ASSERT_TLM_CurrentOperation_SIZE(2);
    ASSERT_TLM_Exchanges_SIZE(2);
    ASSERT_TLM_CameraErrors_SIZE(2);
    ASSERT_TLM_Timeouts_SIZE(2);
    ASSERT_TLM_DiscardedBytes_SIZE(2);
    ASSERT_TLM_MalformedReplies_SIZE(2);
    ASSERT_TLM_ImagesCaptured_SIZE(2);
    ASSERT_TLM_LinesDownloaded_SIZE(2);
    ASSERT_TLM_ProductsSent_SIZE(2);
    ASSERT_TLM_QueueOverflows_SIZE(2);
    ASSERT_TLM_CameraMode_SIZE(0);
    // on change
    this->clearHistory();
    this->sendCmd_SET_MODE(0, 0, Mode::SD);
    this->dispatch();
    ASSERT_TLM_CurrentOperation_SIZE(1);
    ASSERT_TLM_CurrentOperation(0, Operation::SET_MODE);
    ASSERT_TLM_Exchanges_SIZE(0);  // counted on acknowledgement, not on send
}

void KissCamV2MgrTester::testRunPortSingleQueuedTick() {
    for (U32 i = 0; i < 5; i++) {
        this->invoke_to_run(0, 0);
    }
    // exactly one tick message is queued: one dispatch runs it (first-tick channel write) ...
    this->dispatch();
    ASSERT_TLM_CurrentOperation_SIZE(1);
    // ... and the next message in the queue is the health ping queued afterwards, not another tick
    this->invoke_to_pingIn(0, 1);
    this->dispatch();
    ASSERT_from_pingOut_SIZE(1);
    // once dispatched, every later run queues a tick again: tick TLM_PERIOD_TICKS + 1 re-writes the channels
    for (U32 i = 0; i < KissCamConfig::TLM_PERIOD_TICKS; i++) {
        this->invoke_to_run(0, 0);
        this->dispatch();
    }
    ASSERT_TLM_CurrentOperation_SIZE(2);
    // the overflow hook clears the atomic: a tick dropped from a full queue does not block later ticks
    for (U32 i = 0; i < TEST_INSTANCE_QUEUE_DEPTH; i++) {
        this->invoke_to_pingIn(0, i);
    }
    this->invoke_to_run(0, 0);  // dropped by the hook
    this->dispatch(TEST_INSTANCE_QUEUE_DEPTH);
    this->invoke_to_run(0, 0);
    this->dispatch();
    ASSERT_EVENTS_QueueOverflow_SIZE(1);
    ASSERT_EVENTS_QueueOverflow(0, QueueInput::RUN_TICK, 1);
}

void KissCamV2MgrTester::testHealthPingAndDrvConnected() {
    this->invoke_to_pingIn(0, 0xCAFE);
    this->dispatch();
    ASSERT_from_pingOut_SIZE(1);
    ASSERT_from_pingOut(0, 0xCAFE);
    this->invoke_to_drvConnected(0);
    this->dispatch();
    ASSERT_EQ(this->m_frameCount, 0u);
    ASSERT_EVENTS_SIZE(0);
    // nor during an operation
    this->sendCmd_PING(0, 1, PingType::MCU);
    this->dispatch();
    this->invoke_to_drvConnected(0);
    this->dispatch();
    ASSERT_EQ(this->m_frameCount, 1u);
    ASSERT_EVENTS_SIZE(0);
    ASSERT_CMD_RESPONSE_SIZE(0);
}

}  // namespace KissCam
