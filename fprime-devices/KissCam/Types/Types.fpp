module KissCam {
    @ Download line requests per slot (SDD Table 4): 480 full, 48 preview; an HD image is 4 slots
    constant FULL_LINES = 480
    constant PREVIEW_LINES = 48
    @ Pixel bytes per Download line reply (SDD Table 4)
    constant FULL_PIXELS = 640
    constant PREVIEW_PIXELS = 64
    @ ImageHeader exposure of a slot with no capture recorded (outside the valid 2..960)
    constant EXPOSURE_UNKNOWN = 0xFFFF

    @ Camera mode as the camera reports it in every reply (datasheet §6.2, §7.2)
    enum Mode : U8 {
        SLEEP = 0 @< Image sensor held in reset
        SD = 1 @< Standard definition, 640 x 480 (preview 64 x 48), one of four slots
        ZOOM = 2 @< Centre 640 x 480 of the sensor (preview 64 x 48), one of four slots
        HD = 3 @< High definition, 1280 x 960 (preview 128 x 96) across slots 0..3 as quadrants
    }
    @ Modes an image can be captured in (the CAPTURE and DOWNLOAD mode argument)
    enum CaptureMode : U8 {
        SD = 1
        ZOOM = 2
        HD = 3
    }
    @ Ping type (datasheet §7.4.1)
    enum PingType : U8 {
        MCU = 0 @< Command/reply check of the microcontroller only
        MCU_AND_SENSOR = 1 @< Also reads the image sensor ID register over I2C
    }
    @ Capture test-pattern flag (datasheet §7.4.5)
    enum TestPattern : U8 {
        OFF = 0
        ON = 1
    }
    @ Download resolution (datasheet §7.4.6)
    enum Resolution : U8 {
        FULL = 0 @< 640 x 480, 480 lines of 640 pixels
        PREVIEW = 1 @< 64 x 48, 48 lines of 64 pixels (SDD §Hardware notes)
    }
    @ Camera memory slot, the Capture/Download slot byte (datasheet §7.4.5; HD: SLOT_0 names the four-slot image)
    enum Slot : U8 {
        SLOT_0 = 0
        SLOT_1 = 1
        SLOT_2 = 2
        SLOT_3 = 3
    }
    @ Camera error type (datasheet §7.4.9)
    enum ErrorType : U8 {
        UNKNOWN = 0
        UNRECOGNISED_COMMAND = 1
        INVALID_PARAMETER = 2
        WRONG_MODE = 3
        SENSOR_PROBLEM = 4
    }
    @ Why a ground command was rejected
    enum RejectCause : U8 {
        BUSY = 0 @< An operation is in progress
        NO_DOWNLOAD = 1 @< DOWNLOAD_ABORT with no download in progress
        HD_SLOT = 2 @< CAPTURE or DOWNLOAD with mode HD and a slot other than SLOT_0 (REQ-035)
    }
    @ Why received bytes were discarded
    enum DiscardCause : U8 {
        NO_OPERATION = 0 @< Bytes arrived with no exchange outstanding
        MALFORMED = 1 @< No start byte, bad length, or missing terminator
        WRONG_COMMAND = 2 @< Well-formed reply acknowledging a command other than the outstanding one
    }
    @ Why a download failed before every line was received (a commanded abort is DownloadAborted)
    enum DownloadFailCause : U8 {
        LINE_FAILED = 0 @< A line failed LINE_RETRIES re-requests
        SEND_FAILED = 1 @< The UART driver refused a Download frame
        PRODUCT_FULL = 2 @< The data-product container could not hold the next record
        CAMERA_RESTART = 3 @< The camera's power-on line arrived during the download (REQ-034)
    }
    @ Ground commands, for rejection and outcome events
    enum Operation : U8 {
        PING = 0
        CAPTURE = 1
        DOWNLOAD = 2
        DOWNLOAD_ABORT = 3
        READ_REGISTER = 4
        NONE = 5 @< No operation in progress (CurrentOperation channel only)
        SET_MODE = 6
        WRITE_REGISTER = 7
    }
    @ Queue inputs that can overflow (SDD REQ-029)
    enum QueueInput : U8 {
        COMMAND = 0
        UART_RECEIVE = 1
        RUN_TICK = 2
        HEALTH_PING = 3
    }
    @ First bytes of a discarded frame, zero-padded (FrameDiscarded event)
    array FrameHead = [8] U8

    @ The last camera error reply (datasheet §7.4.9)
    struct CameraErrorInfo {
        cmdByte: U8 @< Command byte that caused the error
        errorType: ErrorType
        count: U8 @< Invalid commands since camera boot (rolls over at 256)
    }
    @ A Read Register reply (datasheet §7.4.7) or an acknowledged Write Register (§7.4.8)
    struct RegisterValue {
        address: U16
        value: U16
    }
    @ First record of every Image data product (SDD Table 4)
    struct ImageHeader {
        slot: Slot @< Slot commanded (SLOT_0 for an HD image, which spans slots 0..3)
        imageMode: Mode @< The DOWNLOAD mode argument: the mode the operator states the image was captured in
        resolution: Resolution
        width: U16 @< Image width in pixels: 640 (FULL) / 64 (PREVIEW); HD 1280 / 128
        height: U16 @< Image height in lines: 480 (FULL) / 48 (PREVIEW); HD 960 / 96
        exposure: U16 @< Exposure recorded when the slot was captured; EXPOSURE_UNKNOWN when it was not captured since the software started
        linesExpected: U16 @< ImageLine records in a complete product: 480 (FULL) / 48 (PREVIEW); HD 1920 / 192
    }
}
