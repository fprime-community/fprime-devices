module KissCam {

    @ Manager of an MVP Aerospace KissCAM V2 camera over a UART byte-stream driver.
    @ One camera operation at a time; mode and exposure are command arguments; images as data products.
    active component KissCamV2Mgr {

        # ----------------------------------------------------------------------
        # UART driver (Drv.ByteStreamDriver client, receive made asynchronous)
        # ----------------------------------------------------------------------

        @ Driver (re)connected: handler is empty, no state is kept, no probe is sent (the camera may be off)
        async input port drvConnected: Drv.ByteStreamReady drop

        @ Bytes from the camera, framed on the component thread (one reply arrives in several buffers).
        @ Queue-full hook, in the driver's thread: returns the buffer and counts the drop — nothing else
        async input port drvReceiveIn: Drv.ByteStreamData hook

        @ Returns the driver's receive buffers
        output port drvReceiveReturnOut: Fw.BufferSend

        @ Sends one seven-byte command frame; the component keeps ownership of the frame buffer
        output port drvSendOut: Drv.ByteStreamSend

        # ----------------------------------------------------------------------
        # Framework services
        # ----------------------------------------------------------------------

        @ Rate-group tick (10 Hz), synchronous: the handler test-and-sets the atomic "run queued" flag and, when it
        @ was clear, invokes runInternal — at most one run message is ever on the queue
        sync input port run: Svc.Sched

        @ The tick work on the component thread: reply timeouts (parameter REPLY_TIMEOUT_TICKS),
        @ periodic channels. The handler clears the atomic; the queue-full hook clears it too
        @ and counts the drop (QueueInput.RUN_TICK)
        internal port runInternal hook

        @ Health ping; queue-full hook only counts the drop
        async input port pingIn: Svc.Ping hook

        @ Health ping reply
        output port pingOut: Svc.Ping

        @ Data product allocation (synchronous)
        product get port productGetOut

        @ Data product delivery
        product send port productSendOut

        command recv port cmdIn
        command reg port cmdRegOut
        command resp port cmdResponseOut
        event port eventOut
        text event port textEventOut
        telemetry port tlmOut
        time get port timeGetOut
        param get port prmGetOut
        param set port prmSetOut

        # ----------------------------------------------------------------------
        # Data products (SDD Table 4)
        # ----------------------------------------------------------------------

        @ First record of an Image product
        product record ImageHeader: KissCam.ImageHeader id 0

        @ One image line: slot (1 byte), line number (2 bytes, MSB first), then 640 (FULL) or 64 (PREVIEW) pixel bytes; in HD the
        @ slot tag places the line in its quadrant (0 TL, 1 TR, 2 BL, 3 BR)
        product record ImageLine: U8 array id 1

        @ One product per image: the one slot downloaded (SD, Zoom) or slots 0..3 in order (HD)
        product container Image id 0 default priority KissCamConfig.IMAGE_DP_PRIORITY

        # ----------------------------------------------------------------------
        # Parameters (SDD Table 1); read when used, never sent to the camera
        # ----------------------------------------------------------------------

        @ run ticks allowed for one camera reply before the exchange fails. The wait is between this count minus one
        @ and this count times the period of the rate group driving run (20 ticks at 10 Hz for the datasheet's
        @ 2000 ms): the first tick may follow the frame at once. 0 selects the default (KissCamConfig.REPLY_TIMEOUT_TICKS)
        param REPLY_TIMEOUT_TICKS: U32 default KissCamConfig.REPLY_TIMEOUT_TICKS \
            set opcode 7 save opcode 8

        @ Priority of the Image product when DOWNLOAD is commanded with priority 0
        param IMAGE_DP_PRIORITY: FwDpPriorityType default KissCamConfig.IMAGE_DP_PRIORITY \
            set opcode 9 save opcode 10

        # ----------------------------------------------------------------------
        # Commands (SDD Table 2). Queue-full hooks run in the dispatcher's thread and only answer
        # the command BUSY and count the drop; the component thread reports QueueOverflow on its next tick.
        # ----------------------------------------------------------------------

        @ Ping the camera; reply counters and uptime go to events and telemetry
        async command PING(pingType: PingType) opcode 0 hook

        @ Capture an image into a slot, optionally the test pattern (in HD only SLOT_0, the camera fills slots 0..3).
        @ Sends Set Mode when the camera is not known to be in `mode`, then Set Exposure, then Capture; Capture is sent
        @ only after a reply reporting `mode`. exposure is in steps of 89.5 us, EXPOSURE_MIN..EXPOSURE_MAX
        async command CAPTURE(slot: Slot, mode: CaptureMode, exposure: U16, testPattern: TestPattern) opcode 1 hook

        @ Download an image into one Image data product: 480 (FULL) or 48 (PREVIEW) line requests in order of the
        @ commanded slot, or of slots 0, 1, 2, 3 when mode is HD (slot must be SLOT_0). mode is the mode the image was
        @ captured in; it is not checked against the camera, whose Download does not depend on its mode.
        @ priority is set on the product at allocation: 1..2^32-1 as commanded (lower is sent first by Svc.DpCatalog),
        @ 0 selects the parameter IMAGE_DP_PRIORITY
        async command DOWNLOAD(slot: Slot, mode: CaptureMode, resolution: Resolution, $priority: FwDpPriorityType) \
            opcode 2 hook

        @ Stop the download in progress after the pending line; the lines received are still delivered (ACTIVITY_HI)
        async command DOWNLOAD_ABORT opcode 3 hook

        @ Read a 16-bit image sensor register
        async command READ_REGISTER(address: U16) opcode 4 hook

        @ Command the camera mode (Set Mode). A mode change resets the image sensor registers, exposure included.
        @ Clears the FrameDiscarded, QueueOverflow and CameraPoweredOn throttles
        async command SET_MODE(mode: Mode) opcode 5 hook

        @ Write a 16-bit image sensor register; address and value are sent as given. The vendor warns that incorrect
        @ register settings can permanently damage the camera (datasheet 7.4.8). A later mode change resets the registers
        async command WRITE_REGISTER(address: U16, value: U16) opcode 6 hook

        # ----------------------------------------------------------------------
        # Events
        # ----------------------------------------------------------------------

        @ Ping reply
        event PingReply(pingType: PingType, validCmds: U8, invalidCmds: U8, uptime: U16) severity activity low \
            format "Camera ping {}: {} valid, {} invalid commands, uptime {} s"

        @ Capture acknowledged: exposure as commanded and acknowledged by Set Exposure (the Capture ACK carries none), mode from the reply
        event CaptureComplete(slot: Slot, testPattern: TestPattern, exposure: U16, mode: Mode) severity activity high \
            format "Captured slot {} (test pattern {}) at exposure {} in mode {}"

        @ First line reply received: imageMode = the DOWNLOAD mode argument, ImageHeader record written (product allocated at the command)
        event DownloadStarted(slot: Slot, imageMode: Mode, resolution: Resolution, lines: U16) severity activity low \
            format "Download of slot {} ({} image) at {} started: {} lines"

        @ Every line received; product sent
        event DownloadComplete(
            slot: Slot,
            imageMode: Mode,
            resolution: Resolution,
            lines: U16,
            bytes: U32 @< Image bytes received: lines x 640 (FULL) or x 64 (PREVIEW), all slots of an HD image; not the serialized record bytes
        ) severity activity high \
            format "Download of slot {} ({} image) at {} complete: {} lines, {} bytes"

        @ DOWNLOAD_ABORT ended the download; lines received so far were delivered
        event DownloadAborted(slot: Slot, linesReceived: U16) severity activity high \
            format "Download of slot {} aborted by command after {} lines"

        @ The download ended early on a fault; lines received so far were delivered when a product existed
        event DownloadFailed(slot: Slot, linesReceived: U16, cause: DownloadFailCause) severity warning high \
            format "Download of slot {} failed after {} lines: {}"

        @ An image line is being re-requested
        event LineRetry(line: U16, attempt: U8) severity diagnostic format "Re-requesting line {} (attempt {})"

        @ Read Register reply
        event RegisterRead(address: U16, value: U16) severity activity high \
            format "Register 0x{x} = {}"

        @ A ground command was rejected: BUSY, NO_DOWNLOAD, HD_SLOT (response EXECUTION_ERROR, or BUSY for cause BUSY)
        event CommandRejected(operation: Operation, cause: RejectCause) severity warning low \
            format "{} rejected: {}"

        @ The camera answered with an error reply
        event CameraError(operation: Operation, cmdByte: U8, errorType: ErrorType, count: U8) severity warning high \
            format "Camera error during {}: command 0x{x} {} (invalid count {})"

        @ No reply within REPLY_TIMEOUT_TICKS
        event ReplyTimeout(operation: Operation, cmdByte: U8) severity warning high \
            format "Camera reply timeout during {} (command 0x{x})"

        @ Received bytes discarded; throttled, SET_MODE clears the throttle
        event FrameDiscarded(cause: DiscardCause, bytes: U32, head: FrameHead) severity warning low \
            format "Discarded {} bytes: {} head {}" throttle 10

        @ The camera's 21-byte power-on line (SDD Table 4 POWER_ON_LINE) arrived during an operation: the camera
        @ restarted in Sleep and the operation failed with CAMERA_RESTART
        event CameraRestarted(operation: Operation) severity warning high \
            format "Camera power-on line received during {}; camera in Sleep"

        @ A reply reported a mode other than the expected one; the operation failed and the reported mode is now expected.
        @ commanded is the mode that was expected
        event ModeMismatch(commanded: Mode, reported: Mode) severity warning high \
            format "Camera mode {} expected, {} reported"

        @ The UART driver refused a command frame
        event SendFailed(operation: Operation, status: Drv.ByteStreamStatus) severity warning high \
            format "UART send failed during {}: {}"

        @ No data-product container of the needed size was available
        event ProductAllocationFailed(bytes: U32) severity warning high \
            format "Image data product allocation of {} bytes failed"

        @ Queue-full drops since the last tick, reported from the component thread; SET_MODE clears the throttle
        event QueueOverflow(source: QueueInput, dropped: U32) severity warning high \
            format "Queue full: {} dropped {} times" throttle 10

        @ Set Mode acknowledged (SET_MODE, or CAPTURE when the camera was not known to be in the requested mode)
        event ModeSet(mode: Mode) severity activity high format "Camera mode set to {}"

        @ Write Register acknowledged
        event RegisterWritten(address: U16, value: U16) severity activity high \
            format "Register 0x{x} written: {}"

        @ After a register write: Set Mode acknowledged or a mode mismatch (the image sensor registers were reset,
        @ datasheet 6.2), or a Set Mode of unknown outcome (they may have been). mode: the mode reported or commanded
        event RegisterWritesLost(mode: Mode) severity warning low \
            format "Camera mode {}: earlier register writes are lost"

        @ A CAPTURE exposure outside EXPOSURE_MIN..EXPOSURE_MAX was refused before any camera frame
        event ExposureRejected(value: U16, min: U16, max: U16) severity warning low \
            format "Exposure {} rejected: range {}..{}"

        @ The camera's power-on line arrived with no operation in progress: the camera is in Sleep; throttled,
        @ SET_MODE clears the throttle
        event CameraPoweredOn severity activity high format "Camera power-on line received; camera in Sleep" \
            throttle 5

        # ----------------------------------------------------------------------
        # Telemetry (SDD Table 3)
        # ----------------------------------------------------------------------

        @ Operation in progress; NONE when idle
        telemetry CurrentOperation: Operation
        @ Camera mode from the mode byte of the last reply
        telemetry CameraMode: Mode
        @ Exposure of the last CAPTURE whose Set Exposure the camera acknowledged (steps of 89.5 us); a later mode change
        @ or camera restart resets the camera's exposure without changing this channel
        telemetry Exposure: U16
        @ Camera uptime from the last Ping reply (s, rolls over at 65536)
        telemetry CameraUptime: U16 format "{} s"
        @ Valid commands counted by the camera since its boot (last Ping reply; rolls over at 256)
        telemetry CameraValidCmds: U8
        @ Invalid commands counted by the camera since its boot (last Ping or error reply; rolls over at 256)
        telemetry CameraInvalidCmds: U8
        @ Last Read Register reply
        telemetry RegisterValue: RegisterValue
        @ Last camera error reply
        telemetry LastCameraError: CameraErrorInfo
        @ Command/reply exchanges completed with an acknowledgement (since boot)
        telemetry Exchanges: U32
        @ Error replies received (since boot)
        telemetry CameraErrors: U32
        @ Reply timeouts (since boot)
        telemetry Timeouts: U32
        @ Bytes discarded outside an operation, malformed or for another command (since boot)
        telemetry DiscardedBytes: U32
        @ Discarded frames (since boot)
        telemetry MalformedReplies: U32
        @ Capture acknowledgements (since boot)
        telemetry ImagesCaptured: U32
        @ Image lines stored in products (since boot)
        telemetry LinesDownloaded: U32
        @ Image data products sent (since boot)
        telemetry ProductsSent: U32
        @ Inputs dropped by queue-full hooks (since boot): sum of the per-source mutex-guarded counts, read on the run tick
        telemetry QueueOverflows: U32
        @ Last Write Register the camera acknowledged
        telemetry RegisterWritten: RegisterValue
    }
}
