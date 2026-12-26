# KissCam::KissCamV2Mgr (Active Component)

## 1. Introduction

`KissCam::KissCamV2Mgr` is an active F Prime component that manages an MVP Aerospace KissCAM V2 camera over a UART
byte-stream driver (115200 baud, 8N1, set by the deployment). It turns ground commands into the camera's seven-byte
command frames, parses the camera's reply frames, reflects the camera's reported mode, exposure and counters in telemetry
and events, and delivers each image readout as one F Prime data product (SD and Zoom: the one slot downloaded; HD: the
four quadrant slots 0..3 as one 1280 × 960 / 128 × 96 image). A camera operation is one Table 2 command: a single
command/reply exchange, the up to three exchanges of a `CAPTURE`, or one whole `DOWNLOAD`; at most one operation is in
progress at a time. The camera is powered by another component. There is no set-up step and no persisted setting: the
camera mode and the exposure are arguments of `CAPTURE`, and every command is accepted whatever mode the camera is in.

Reference document: KissCAM V2 Datasheet and User Manual, Revision 1.3 (May 2025), as qualified by §7.1. The camera
reports no firmware revision in-band; at power-on it emits one unframed ASCII line "MVP Camera V2 RS422\r\n" (21 bytes),
which is the camera-restart signal (REQ-034). Memory Status is not implemented by the camera (§7.4.3) and is not commanded.

## 2. Requirements

| ID | Requirement | Verification |
|---|---|---|
| REQ-KissCamV2Mgr-001 | Frames sent and parsed shall comply with Datasheet Rev. 1.3 §7 as qualified by §7.1. | Unit Test |
| REQ-KissCamV2Mgr-002 | Camera frames shall be sent only for a Table 2 command. | Unit Test |
| REQ-KissCamV2Mgr-009 | A command except `DOWNLOAD_ABORT` during an operation shall be rejected BUSY with a WARNING_LO event. | Unit Test |
| REQ-KissCamV2Mgr-013 | `CAPTURE` shall send Set Mode unless the expected mode is its `mode`, then Set Exposure, then Capture with the commanded slot and test-pattern flag. | Unit Test |
| REQ-KissCamV2Mgr-014 | `DOWNLOAD` shall request every line of each Table 2 image slot in order. | Unit Test |
| REQ-KissCamV2Mgr-015 | A download shall produce one data product per image: Table 4 header, then slot-tagged line records. | Unit Test |
| REQ-KissCamV2Mgr-016 | A failed or timed-out line reply shall be retried LINE_RETRIES times before the download fails. | Unit Test |
| REQ-KissCamV2Mgr-017 | A download ended early shall deliver lines received: ACTIVITY_HI event if commanded, WARNING_HI otherwise. | Unit Test |
| REQ-KissCamV2Mgr-018 | No reply within the `REPLY_TIMEOUT_TICKS` parameter's count of `run` ticks shall fail the exchange with a WARNING_HI event. | Unit Test |
| REQ-KissCamV2Mgr-019 | A camera error reply shall raise a WARNING_HI event carrying command, error type and count. | Unit Test |
| REQ-KissCamV2Mgr-020 | Bytes outside a frame and out-of-operation, malformed or wrong-command frames shall be discarded and counted with a WARNING_LO event. | Unit Test |
| REQ-KissCamV2Mgr-021 | A reply (acknowledgement or error) whose mode ≠ the known expected mode shall fail the operation with a WARNING_HI event. | Unit Test |
| REQ-KissCamV2Mgr-022 | The component shall report the Table 3 telemetry from the source named for each channel. | Unit Test |
| REQ-KissCamV2Mgr-023 | Every command outcome shall be reported by an event. | Unit Test |
| REQ-KissCamV2Mgr-024 | A UART send or data-product allocation failure shall end the operation with a WARNING_HI event. | Unit Test |
| REQ-KissCamV2Mgr-025 | Table 2 commands shall run their exchange and report the reply by event and telemetry. | Unit Test |
| REQ-KissCamV2Mgr-026 | `DOWNLOAD_ABORT` with no download in progress shall be rejected with a WARNING_LO event. | Unit Test |
| REQ-KissCamV2Mgr-029 | A full queue shall drop the newest input: buffer returned, command answered BUSY, WARNING_HI event. | Unit Test |
| REQ-KissCamV2Mgr-030 | Component state and counter channels shall be written on change and every TLM_PERIOD_TICKS `run` ticks. | Unit Test |
| REQ-KissCamV2Mgr-031 | A `CAPTURE` exposure outside EXPOSURE_MIN..EXPOSURE_MAX shall be refused with a WARNING_LO event and no frame. | Unit Test |
| REQ-KissCamV2Mgr-033 | A Capture outcome shall report the commanded exposure, acknowledged by Set Exposure, as the exposure used. | Unit Test |
| REQ-KissCamV2Mgr-034 | The camera's power-on line (Table 4) shall set the expected mode to Sleep and fail the operation in progress with a WARNING_HI event. | Unit Test |
| REQ-KissCamV2Mgr-035 | `CAPTURE` and `DOWNLOAD` with `mode` HD shall be rejected with a WARNING_LO event unless slot is SLOT_0. | Unit Test |
| REQ-KissCamV2Mgr-036 | Capture shall be sent only after a reply of the same `CAPTURE` reporting the commanded mode. | Unit Test |
| REQ-KissCamV2Mgr-037 | `DOWNLOAD` shall set the `Image` product priority to its `priority` argument, or the `IMAGE_DP_PRIORITY` parameter when zero. | Unit Test |
| REQ-KissCamV2Mgr-038 | `SET_MODE` shall command the given camera mode, Sleep included. | Unit Test |
| REQ-KissCamV2Mgr-039 | `WRITE_REGISTER` shall write the given value to the given register and report it by event and telemetry. | Unit Test |
| REQ-KissCamV2Mgr-040 | A Set Mode acknowledged or of unknown outcome, or a mode mismatch, after an acknowledged register write shall raise a WARNING_LO event. | Unit Test |
| REQ-KissCamV2Mgr-041 | The exposure of each acknowledged Capture shall be recorded per slot and written in the image header, EXPOSURE_UNKNOWN when none or when a Capture sent was not answered by an acknowledgement or an error reply. | Unit Test |
| REQ-KissCamV2Mgr-042 | `DOWNLOAD` shall take the slots, dimensions and header mode of the image from its `mode` argument. | Unit Test |
| REQ-KissCamV2Mgr-043 | No Table 2 command shall be rejected because of the camera's mode. | Unit Test |

## 3. Design

### 3.1. Component Diagram

```
 drvConnected : Drv.ByteStreamReady ─▶┌─────────────────────────────┐─▶ drvSendOut : Drv.ByteStreamSend
 drvReceiveIn : Drv.ByteStreamData  ─▶│     KissCam.KissCamV2Mgr       │─▶ drvReceiveReturnOut : Fw.BufferSend
 run : Svc.Sched                    ─▶│          (active)           │─▶ pingOut : Svc.Ping
 pingIn : Svc.Ping                  ─▶└─────────────────────────────┘─▶ productGetOut, productSendOut (data products)
```

### 3.2. Ports

| Port | Kind | Type | Purpose |
|---|---|---|---|
| drvConnected | async input, `drop` | Drv.ByteStreamReady | driver ready; handler empty, no state kept |
| drvReceiveIn | async input, `hook` | Drv.ByteStreamData | camera bytes, framed on the component thread |
| drvReceiveReturnOut | output | Fw.BufferSend | return driver receive buffers |
| drvSendOut | output | Drv.ByteStreamSend | send a 7-byte frame from the component's buffer |
| run | sync input | Svc.Sched | rate-group tick; queues at most one `runInternal` |
| runInternal | internal port, `hook` | — | the tick on the component thread: reply timeout, periodic channels |
| pingIn / pingOut | async input `hook` / output | Svc.Ping | health ping |
| productGetOut / productSendOut | product get / send | — | allocate and deliver the Image container |

Hooks are used to report BUSY to the command dispatcher on queue overflow.

### 3.3. State

| State | Values | Meaning |
|---|---|---|
| `CurrentOperation` (channel) | NONE or one Table 2 command | the single operation in progress; a Table 2 command is admitted only when NONE |
| expected mode | unknown, SLEEP, SD, ZOOM, HD | the mode the component believes the camera is in, see below |
| registers written | flag | a Write Register was acknowledged since the last Set Mode (acknowledged or of unknown outcome), mode mismatch or power-on line; only drives `RegisterWritesLost` |
| slot exposure | U16 × 4 | exposure of the last acknowledged Capture of each slot (all four for an HD capture), EXPOSURE_UNKNOWN at start and after a Capture frame that got no reply or an acknowledgement in another mode (the camera may hold a new image); kept across a camera restart, lost at a software restart |
| pending exchange | command byte, echoed parameters, ticks waiting | the one frame awaiting a reply; the REPLY_TIMEOUT_TICKS parameter bounds the wait |
| download bookkeeping | slot, image mode, resolution, lines per slot, lines received, attempt, abort requested, `DpContainer` | the `DOWNLOAD` in progress, see §4 |
| counters | Table 3 component counters | written on change and every TLM_PERIOD_TICKS ticks |

The expected mode is a stored value, not a state machine: no command is admitted or refused because of it (REQ-043).

| When | Expected mode becomes |
|---|---|
| Software start | unknown |
| Any reply while unknown | the reported mode |
| Set Mode acknowledged (`SET_MODE` or `CAPTURE`) | the mode sent |
| Power-on line received | SLEEP |
| A reply reports another mode (`ModeMismatch`) | the reported mode |
| Set Mode times out, or is refused with a reply reporting the requested mode | unknown |

It is used for three things: `CAPTURE` sends Set Mode only when it differs from the `mode` argument or is unknown
(REQ-013), so that registers written beforehand survive a capture in the same mode; the mode byte of every reply,
error replies included, is checked against it (REQ-021); and it is what a mode change is measured against for
`RegisterWritesLost` (REQ-040). An error reply to Set Mode may report the mode the camera stayed in (no mismatch) or the
requested one (the camera's mode is then unknown); any other mode is a mismatch. A Set Mode whose outcome is unknown
(timed out, or refused reporting the requested mode) may have reset the registers: `RegisterWritesLost` is emitted then.

### 3.4. Configuration and Setup

`KissCamConfig` is a `register_fprime_config` module; a deployment overrides `KissCamConfig.fpp` through its config
directory. The constants REPLY_TIMEOUT_TICKS and IMAGE_DP_PRIORITY are the defaults of the parameters of the same name (§5.2).
The deployment drives `run` at 10 Hz (REPLY_TIMEOUT_TICKS × period = 2 s, datasheet §7) and opens the UART at
115200 8N1.

```fpp
constant REPLY_TIMEOUT_TICKS = 20   # default of the parameter: run ticks per reply (2 s at 10 Hz)
constant LINE_RETRIES = 3           # re-requests of one line before the download aborts
constant IMAGE_DP_PRIORITY = 10     # default of the parameter: priority of the Image container
constant TLM_PERIOD_TICKS = 10      # run ticks between periodic channel re-writes (1 s at 10 Hz)
constant EXPOSURE_MIN = 2            # CAPTURE exposure range the component accepts (datasheet §7.4.4)
constant EXPOSURE_MAX = 960
instance kissCamV2Mgr: KissCam.KissCamV2Mgr base id 0x... queue size 64 stack size 65536 priority 100
```

Table 4 — Constants and data-product records

| Name | Value | Meaning |
|---|---|---|
| REPLY_TIMEOUT_TICKS | 20 (configurable) | default of the parameter: `run` ticks allowed per camera reply (datasheet: 2000 ms) |
| LINE_RETRIES | 3 (configurable) | re-requests of one image line before the download fails |
| IMAGE_DP_PRIORITY | 10 (configurable) | default of the parameter: `Image` product priority when `DOWNLOAD` is commanded with priority 0 (REQ-037) |
| TLM_PERIOD_TICKS | 10 (configurable) | `run` ticks between periodic writes of the component state and counter channels (1 s at 10 Hz) |
| EXPOSURE_MIN, EXPOSURE_MAX | 2, 960 | `CAPTURE` exposure values the component accepts (datasheet §7.4.4) |
| EXPOSURE_UNKNOWN | 0xFFFF | `ImageHeader` exposure of a slot with no capture recorded (`KissCam` constant) |
| FULL_LINES, PREVIEW_LINES | 480, 48 | Download line requests per slot (`KissCam` constant; §7.1); an HD image is 4 slots: 1920 / 192 |
| FULL_PIXELS, PREVIEW_PIXELS | 640, 64 | pixel bytes per line reply (`KissCam` constant; §7.1) |
| POWER_ON_LINE | "MVP Camera V2 RS422\r\n" (21 bytes) | unframed line the camera emits at power-on (§7.1); its receipt means the camera restarted in Sleep (REQ-034) |
| ImageHeader record | struct, §4 | first record of every image product, written when the first line reply arrives |
| ImageLine record | U8 array, §4 | one record per line received |

### 3.5. Port Handlers

#### 3.5.1. Commands

A Table 2 command is admitted only when no operation is in progress (else BUSY); `CAPTURE` is also refused for an
exposure outside EXPOSURE_MIN..EXPOSURE_MAX (`ExposureRejected`), and `CAPTURE` and `DOWNLOAD` for `mode` HD with a slot
other than SLOT_0. Every other refusal is one `CommandRejected`. The accepted command sends its 7-byte frame on
`drvSendOut` and its response is returned when the operation ends; `DOWNLOAD_ABORT` stops a running download after the
pending line.

`CAPTURE` runs up to three exchanges: Set Mode (skipped when the expected mode is already the `mode` argument), Set
Exposure, Capture. Each reply is checked against the expected mode before the next frame is sent, so Capture leaves only
after the Set Exposure reply reported the commanded mode (REQ-036): a camera that was power-cycled unnoticed answers in
Sleep, the command fails with `ModeMismatch` and no Capture frame is sent. There is no automatic retry; the expected mode
is then Sleep, so the same command sent again starts with Set Mode.

#### 3.5.2. drvReceiveIn

Assembles reply frames (0x40, length, payload, 0x0D) in a component-local buffer, returns the driver buffer, and matches the
frame to the outstanding command byte and its echoed parameters. A matching reply is decoded into events and channels and
advances the operation (next exchange of a `CAPTURE`, next line, or command response); everything else is counted and discarded or ends the operation (§5.4).

#### 3.5.3. run and runInternal

`run` (rate-group thread) sets the atomic `m_runQueued` and queues at most one `runInternal` message. `runInternal` reports
queue drops, counts the reply timeout and re-writes the state and counter channels every
TLM_PERIOD_TICKS ticks.

## 4. Data Product Format

One `Image` container per downloaded image, allocated at the `DOWNLOAD` command and sent when the download completes, aborts
or fails (the records received so far are delivered). The camera's Download does not depend on its mode (§7.4.6), so the
`mode` argument alone decides one slot or four and the image dimensions; it is not checked against the camera or against
the capture record, and SD on a slot of an HD image downloads that quadrant. The product priority is set at allocation: the `DOWNLOAD` `priority`
argument (1..2^32−1; lower is sent first by `Svc.DpCatalog`), or the `IMAGE_DP_PRIORITY` parameter when it is 0 — priority 0 is
not commandable through `DOWNLOAD`.

| Data product | Kind | Id | Type | Count |
|---|---|---|---|---|
| `Image` | container | 0 | records below | one per downloaded image |
| `ImageHeader` | record | 0 | `KissCam.ImageHeader` struct | 1, written on the first line reply |
| `ImageLine` | record | 1 | `U8 array` | one per line received: 480 / 48 per slot (FULL / PREVIEW); HD 1920 / 192 |

`ImageHeader` fields

| Field | Type | Value |
|---|---|---|
| slot | `Slot` | commanded slot (SLOT_0 for an HD image) |
| imageMode | `Mode` | the `DOWNLOAD` `mode` argument: the mode the operator states the image was captured in |
| resolution | `Resolution` | FULL or PREVIEW |
| width, height | `U16` | 640 × 480 / 64 × 48; HD 1280 × 960 / 128 × 96 |
| exposure | `U16` | exposure recorded when the slot was captured (SLOT_0's for an HD image); EXPOSURE_UNKNOWN (0xFFFF) when the slot was not captured since the software started |
| linesExpected | `U16` | 480 / 48; HD 1920 / 192 |

`ImageLine` layout

| Bytes | Content |
|---|---|
| 0 | slot; in HD the quadrant: 0 top-left, 1 top-right, 2 bottom-left, 3 bottom-right |
| 1–2 | line number, MSB first |
| 3… | 640 (FULL) or 64 (PREVIEW) pixel bytes in camera order |

## 5. Ground Interface

### 5.1. Commands

Table 2 — Commands (ground operations)

| Command | Arguments | Camera exchange(s) |
|---|---|---|
| PING | type: MCU, MCU_AND_SENSOR | Ping |
| CAPTURE | slot: SLOT_0..SLOT_3 (SLOT_0 only with mode HD, REQ-035), mode: SD/ZOOM/HD, exposure: U16 EXPOSURE_MIN..EXPOSURE_MAX in steps of 89.5 µs, testPattern: OFF/ON | Set Mode (only when the expected mode is not `mode`), Set Exposure, Capture |
| DOWNLOAD | slot: SLOT_0..SLOT_3 (SLOT_0 only with mode HD, REQ-035), mode: SD/ZOOM/HD (the mode the image was captured in), resolution: FULL/PREVIEW, priority: FwDpPriorityType 1..2^32−1 (0 = the `IMAGE_DP_PRIORITY` parameter) | Download × FULL_LINES / PREVIEW_LINES of the commanded slot; with mode HD of slots 0, 1, 2, 3 in order |
| DOWNLOAD_ABORT | — (accepted only during a download) | none; the download stops after the pending line |
| READ_REGISTER | address U16 | Read Register |
| SET_MODE | mode: SLEEP/SD/ZOOM/HD | Set Mode; also clears the `FrameDiscarded`, `QueueOverflow` and `CameraPoweredOn` throttles |
| WRITE_REGISTER | address U16, value U16 | Write Register; address and value are sent as given, with no filter |

The commands are renumbered from opcode 0 (`PING` 0 to `WRITE_REGISTER` 6): sequences and dictionaries built before
this change must be rebuilt. The parameter set and save commands (§5.2) are opcodes 7 to 10.

A mode change resets the image sensor registers, exposure included (datasheet §6.2):

| Sequence | Result |
|---|---|
| `SET_MODE(HD)` then `CAPTURE(SD)` | switched to SD, captured; the camera stays in SD |
| `SET_MODE(SLEEP)` then `CAPTURE(SD)` | woken into SD, captured |
| `SET_MODE(SD)`, `WRITE_REGISTER`, `CAPTURE(SD)` | no Set Mode sent: the written registers survive; the exposure is still set by `CAPTURE` |
| `SET_MODE(SD)`, `WRITE_REGISTER`, `CAPTURE(HD)` or `SET_MODE` | the registers are reset: `RegisterWritesLost` |

The vendor warns that incorrect register settings can permanently damage the camera (datasheet §7.4.8).

### 5.2. Parameters

Table 1 — Parameters. Both are read when used and are never sent to the camera; CAMERA_MODE and EXPOSURE are `CAPTURE`
arguments, not parameters.

| Parameter | Type, default | Use |
|---|---|---|
| REPLY_TIMEOUT_TICKS | U32, `KissCamConfig.REPLY_TIMEOUT_TICKS` (20) | `run` ticks allowed for one camera reply (REQ-018); read on every tick of a pending exchange, so a change applies to the exchange in progress. 0, or a parameter not loaded, selects the default. |
| IMAGE_DP_PRIORITY | FwDpPriorityType, `KissCamConfig.IMAGE_DP_PRIORITY` (10) | `Image` product priority when `DOWNLOAD` is commanded with priority 0 (REQ-037); read at the `DOWNLOAD` command; a parameter not loaded leaves the container's default |

REPLY_TIMEOUT_TICKS is a count of `run` ticks, not a duration. The first tick may follow the frame at once, so the
wait is between (count − 1) and count periods of the rate group that drives `run`; a count of 1 can expire almost
immediately. 20 gives the datasheet's 2 s only at 10 Hz; a deployment running the component at another
rate must change the default or the parameter (for example 2 at 1 Hz, 200 at 100 Hz).

### 5.3. Telemetry

Table 3 — Telemetry

| Channel | Type | Source |
|---|---|---|
| CurrentOperation | enum NONE, PING, CAPTURE, DOWNLOAD, READ_REGISTER, SET_MODE, WRITE_REGISTER | component state (NONE when no operation is in progress) |
| CameraMode | enum SLEEP = 0, SD = 1, ZOOM = 2, HD = 3 (the reply mode byte, §7.2) | mode byte of every reply; SLEEP on the power-on line |
| Exposure | U16 | `CAPTURE` exposure whose Set Exposure was acknowledged (the Capture ACK carries none); not changed by a `WRITE_REGISTER` to the exposure register |
| CameraUptime | U16 s | Ping reply |
| RegisterValue | {address, value} | READ_REGISTER command reply |
| RegisterWritten | {address, value} | last WRITE_REGISTER the camera acknowledged |
| CameraValidCmds, CameraInvalidCmds | U8 | Ping / error replies |
| LastCameraError | {command, errorType, count} | error reply |
| Exchanges, CameraErrors, Timeouts, DiscardedBytes, MalformedReplies | U32 | component counters |
| ImagesCaptured, LinesDownloaded, ProductsSent, QueueOverflows | U32 | component counters |

### 5.4. Events

| Event (args) | Severity | When |
|---|---|---|
| ModeSet(mode) | ACTIVITY_HI | Set Mode acknowledged, from `SET_MODE` or from a `CAPTURE` that had to change the mode |
| RegisterWritten(address, value) | ACTIVITY_HI | Write Register acknowledged, also when the acknowledgement is a mode mismatch in a mode other than Sleep (the command then fails, the register holds the value) |
| RegisterWritesLost(mode) | WARNING_LO | after an acknowledged register write: Set Mode acknowledged or a `ModeMismatch` (the registers were reset), or a Set Mode timed out or refused reporting the requested mode (they may have been) |
| ExposureRejected(value, min, max) | WARNING_LO | `CAPTURE` exposure outside EXPOSURE_MIN..MAX refused before any frame |
| CameraPoweredOn | ACTIVITY_HI | the POWER_ON_LINE arrived with no operation in progress; expected mode Sleep; throttle 5 |
| PingReply(pingType, validCmds, invalidCmds, uptime) | ACTIVITY_LO | Ping acknowledged |
| CaptureComplete(slot, testPattern, exposure, mode) | ACTIVITY_HI | Capture acknowledged (slot as sent; exposure = the commanded one, acknowledged by Set Exposure; mode = the commanded one, from the reply) |
| DownloadStarted(slot, imageMode, resolution, lines) | ACTIVITY_LO | first line reply received: imageMode = the `mode` argument, ImageHeader record written (the product was allocated at the command) |
| DownloadComplete(slot, imageMode, resolution, lines, bytes) | ACTIVITY_HI | last line stored, product sent; bytes = image bytes received (lines × 640 or × 64), not serialized record bytes |
| DownloadAborted(slot, linesReceived) | ACTIVITY_HI | DOWNLOAD_ABORT ended the download; lines received delivered |
| DownloadFailed(slot, linesReceived, cause) | WARNING_HI | download ended on a fault (LINE_FAILED, SEND_FAILED, PRODUCT_FULL, CAMERA_RESTART); lines received delivered; a ModeMismatch during the line phase is reported as LINE_FAILED preceded by the ModeMismatch event |
| LineRetry(line, attempt) | DIAGNOSTIC | a line is re-requested |
| RegisterRead(address, value) | ACTIVITY_HI | Read Register acknowledged |
| CommandRejected(operation, cause) | WARNING_LO | BUSY, NO_DOWNLOAD, HD_SLOT; response EXECUTION_ERROR (BUSY for cause BUSY) |
| CameraError(operation, cmdByte, errorType, count) | WARNING_HI | 0xFF reply |
| ReplyTimeout(operation, cmdByte) | WARNING_HI | the REPLY_TIMEOUT_TICKS parameter's count of ticks elapsed |
| FrameDiscarded(cause, bytes, head) | WARNING_LO | NO_OPERATION, MALFORMED, WRONG_COMMAND; first 8 bytes kept; throttle 10 |
| ModeMismatch(commanded, reported) | WARNING_HI | reply mode ≠ the known expected mode (`commanded`); the operation fails and the reported mode becomes the expected one |
| CameraRestarted(operation) | WARNING_HI | the POWER_ON_LINE arrived during an operation, which fails; expected mode Sleep |
| SendFailed(operation, status) | WARNING_HI | driver refused the frame |
| ProductAllocationFailed(bytes) | WARNING_HI | no Image container of the needed size |
| QueueOverflow(source, dropped) | WARNING_HI | drops counted by the hooks since the last tick (COMMAND, UART_RECEIVE, RUN_TICK, HEALTH_PING); throttle 10 |

## 6. Example Uses

### 6.1. Sequence Diagrams

The `DOWNLOAD` operation, from the command to the delivered `Image` product:

```mermaid
sequenceDiagram
    participant G as Ground
    participant M as KissCamV2Mgr
    participant U as UART driver
    participant D as DpManager
    G->>M: DOWNLOAD(slot, mode, FULL, priority)
    M->>D: productGetOut(Image, size for mode and resolution)
    loop every slot and line (retry ≤ LINE_RETRIES on timeout / error)
        Note over M,U: slot s = the commanded slot (mode SD, ZOOM) or 0, 1, 2, 3 (mode HD), line = 0..479 (FULL) or 0..47 (PREVIEW)
        M->>U: drvSendOut "@D s 0 line"
        U-->>M: drvReceiveIn (several buffers) / run ticks
        M->>M: assemble, check ACK/mode/line
        M->>M: first reply → serializeRecord_ImageHeader (imageMode = the mode argument) + DownloadStarted
        M->>M: serializeRecord_ImageLine, return buffers
    end
    M->>D: productSendOut(Image)
    M-->>G: DownloadComplete, cmdResponse OK (DownloadAborted / DownloadFailed on an early end)
```

The `CAPTURE` operation:

```mermaid
sequenceDiagram
    participant G as Ground
    participant M as KissCamV2Mgr
    participant C as Camera
    G->>M: CAPTURE(slot, mode, exposure, testPattern)
    Note over M: refuse if busy, exposure out of 2..960, or HD with slot ≠ SLOT_0
    alt expected mode ≠ mode, or unknown
        M->>C: Set Mode(mode)
        C-->>M: ACK (ModeSet)
    end
    M->>C: Set Exposure(exposure)
    C-->>M: ACK, mode byte checked
    M->>C: Capture(slot, testPattern)
    C-->>M: ACK
    Note over M: record the exposure for the slot (the four slots for HD)
    M-->>G: CaptureComplete, cmdResponse OK
```

## 7. Idiosyncrasies

### 7.1. Camera

Where the camera unit differs from Datasheet Rev 1.3; the component follows the unit.

| Item | Documented (Rev 1.3) | Observed | Design |
|---|---|---|---|
| Preview image | 80 × 60, 60 lines (§7.4.6) | 64 × 48: line = 2-byte echo + 64 pixels (LEN 0x0042), 48 lines; a line ≥ 48 returns the next region | PREVIEW = 64 × 48 throughout |
| Memory slot index | Capture 0–3, Download 1–4 (§7.4.5, §7.4.6) | 0–3 in both frames; index 4 writes a fifth view that aliases slot 1 | `Slot` = SLOT_0..SLOT_3 |
| Capture in Sleep | needs SD, Zoom or HD (§7.4.2) | a live Capture in Sleep can hang the camera until a power cycle | `CAPTURE` takes no Sleep mode and sends Capture only after a reply reporting its mode (REQ-036) |
| Parameter validation | error types 2 and 3 (§7.4.9) | out-of-range slot, line, exposure and address are answered with normal frames; a read past an image runs into the next slot | the exposure range check is the component's (REQ-031); register addresses and values are not checked |
| Power-on line | undocumented | 21 unframed bytes "MVP Camera V2 RS422\r\n" at power-on, camera then in Sleep | discarded (REQ-020); expected mode Sleep; `CameraRestarted` during an operation, `CameraPoweredOn` when idle (REQ-034) |
| Memory Status `S` | listed (§7.3), "not implemented" (§7.4.3) | answers error type 1 | not commanded; the operator tracks captures and gives `DOWNLOAD` the capture mode |
| Set Mode to the current mode | resets the image sensor registers (§6.2, on a mode transition) | also resets them: a register written with `WRITE_REGISTER` reads its default after a Set Mode to the same mode | `CAPTURE` sends no Set Mode when the expected mode is the requested one; `RegisterWritesLost` on any acknowledged Set Mode after a write |
| Register access in Sleep | not stated; the sensor is held in reset (§6.2) | Read Register is acknowledged and returns a meaningless value; the sensor Ping answers error type 3 | not refused (REQ-043): the operator sets a mode before `READ_REGISTER` or `WRITE_REGISTER` |
| Capture after Sleep | not stated | the first Capture after Set Mode out of Sleep returns a valid image with no delay or Ping in between | `CAPTURE` sends Set Mode, Set Exposure and Capture back to back |
| Set Mode error reply | mode byte = current mode (§7.2) | not yet observed | either the previous or the requested mode is accepted (§3.3) |

Durations observed on the bench unit (dispatch to completion, `run` at 10 Hz), for sequence timing:

| Operation | Duration |
|---|---|
| `PING`, `READ_REGISTER`, `WRITE_REGISTER` | about 6 ms |
| `SET_MODE` | about 0.36 s |
| `CAPTURE` in the current mode | 0.2 to 0.45 s |
| `CAPTURE` with a mode change | 0.65 to 0.8 s |
| `DOWNLOAD` FULL, SD or Zoom | 29 to 30 s (about 16 lines per second); HD is four times that |
| `DOWNLOAD_ABORT` | within one line, under 20 ms |

### 7.2. Out of scope

| Failure | Owner |
|---|---|
| Camera power off / power cycling | the power-control component; the next `CAPTURE` sets mode and exposure again |
| Camera health while idle | operator PING (REQ-002: no autonomous frames); a power-cycle is detected by the power-on line (REQ-034) |
| Serial device missing, wrong baud, driver read errors | Drv.PosixUartDriver and the deployment |
| Data-product storage, cataloguing and downlink | Svc.DpManager / DpWriter / DpCatalog |

## 8. Tests

System tests run on the `SunCamRef` deployment (fprime-devices-reference) on the Raspberry Pi 5 bench against the KissCAM V2
bench unit; the plan (`SunCamRef/test/int/plan.json`) is the source of this table. The camera-side fault paths the bench
cannot force (timeouts, send/allocation failure, queue full, stray bytes, camera error replies, mode mismatch, camera restart) are unit tests.
L8-1 needs the human to power-cycle the camera: it runs in the run-for-record only and is deferred in rehearsal and dry runs.
The table below is generated from that plan, which still describes the set-up and parameter interface: L2-1, L2-6, L2-7,
L2-9, L3-1, L5-3, L6-1 and L8-1 are to be rewritten or removed, and the table cites the removed requirements 003 to 008,
010 to 012 and 027, until the plan is updated and the table regenerated.

### 8.1. System Tests

<!-- fth:tests:begin -->
_Generated by `fth render-sdd-tests` from the plan — do not edit by hand; the package renderer fails when this table and the plan disagree._

| Test | Purpose | Requirements |
|---|---|---|
| L0-1 | Image identity and boot state | REQ-KissCamV2Mgr-002, REQ-KissCamV2Mgr-030 |
| L0-2 | Marker round-trip | REQ-KissCamV2Mgr-030 |
| L2-1 | Set-up from NOT_SETUP and re-entrant from READY | REQ-KissCamV2Mgr-001, REQ-KissCamV2Mgr-003, REQ-KissCamV2Mgr-005, REQ-KissCamV2Mgr-012, REQ-KissCamV2Mgr-022, REQ-KissCamV2Mgr-023 |
| L2-2 | Ping MCU and MCU+sensor | REQ-KissCamV2Mgr-006, REQ-KissCamV2Mgr-022, REQ-KissCamV2Mgr-025 |
| L2-3 | Capture test pattern and live frame | REQ-KissCamV2Mgr-001, REQ-KissCamV2Mgr-013, REQ-KissCamV2Mgr-022, REQ-KissCamV2Mgr-025, REQ-KissCamV2Mgr-033 |
| L2-4 | Preview download → Image data product (decoded) | REQ-KissCamV2Mgr-001, REQ-KissCamV2Mgr-014, REQ-KissCamV2Mgr-015, REQ-KissCamV2Mgr-037 |
| L2-5 | Full download → Image data product (decoded) | REQ-KissCamV2Mgr-014 |
| L2-6 | EXPOSURE parameter push and readback | REQ-KissCamV2Mgr-010, REQ-KissCamV2Mgr-012, REQ-KissCamV2Mgr-023 |
| L2-7 | Sleep from READY and from NOT_SETUP; READY-only command rejected | REQ-KissCamV2Mgr-006, REQ-KissCamV2Mgr-007, REQ-KissCamV2Mgr-008 |
| L2-8 | Register read of the exposure register | REQ-KissCamV2Mgr-012, REQ-KissCamV2Mgr-025 |
| L2-9 | CAMERA_MODE push re-pushes exposure | REQ-KissCamV2Mgr-010, REQ-KissCamV2Mgr-012, REQ-KissCamV2Mgr-023, REQ-KissCamV2Mgr-027 |
| L2-10 | HD capture and preview download → four-quadrant 128×96 product tagged HD | REQ-KissCamV2Mgr-013, REQ-KissCamV2Mgr-014, REQ-KissCamV2Mgr-015, REQ-KissCamV2Mgr-033 |
| L2-11 | Preview download with commanded priority → Image product priority 7 | REQ-KissCamV2Mgr-037 |
| L3-1 | EXPOSURE persists across a restart | REQ-KissCamV2Mgr-003, REQ-KissCamV2Mgr-005, REQ-KissCamV2Mgr-010, REQ-KissCamV2Mgr-027 |
| L5-1 | Busy rejection and commanded download abort | REQ-KissCamV2Mgr-009, REQ-KissCamV2Mgr-017 |
| L5-3 | Out-of-range exposure refused locally; set-up fails before Set Exposure | REQ-KissCamV2Mgr-002, REQ-KissCamV2Mgr-004, REQ-KissCamV2Mgr-031 |
| L6-1 | Negative control: READY-only commands refused while NOT_SETUP | REQ-KissCamV2Mgr-002, REQ-KissCamV2Mgr-007, REQ-KissCamV2Mgr-008, REQ-KissCamV2Mgr-026, REQ-KissCamV2Mgr-036 |
| L6-2 | Negative control: DOWNLOAD_ABORT with no download | REQ-KissCamV2Mgr-026 |
| L7-1 | Final state: test-pattern capture, preview product on disk | REQ-KissCamV2Mgr-001, REQ-KissCamV2Mgr-013, REQ-KissCamV2Mgr-015 |
| L8-1 | Camera power-on (human step; run-for-record only, DEFERRED in rehearsal and dry runs) → set-up *(human step; run-for-record only)* | REQ-KissCamV2Mgr-003, REQ-KissCamV2Mgr-020, REQ-KissCamV2Mgr-034, REQ-KissCamV2Mgr-036 |
<!-- fth:tests:end -->

### 8.2. Unit Tests

| Test | Description | Requirements |
|---|---|---|
| testSetMode | SET_MODE to every mode, Sleep included: one Set Mode, ModeSet, CameraMode; ACK in another mode, error reply and timeout fail the command; after a timeout the next reply is not checked | REQ-KissCamV2Mgr-001, REQ-KissCamV2Mgr-018, REQ-KissCamV2Mgr-019, REQ-KissCamV2Mgr-022, REQ-KissCamV2Mgr-023, REQ-KissCamV2Mgr-038 |
| testNoFramesUntilCommanded | No UART frame, event or response from ticks and drvConnected alone | REQ-KissCamV2Mgr-002 |
| testCommandsInAnyMode | PING, READ_REGISTER, WRITE_REGISTER and DOWNLOAD run with the camera mode unknown, in Sleep and in SD: no CommandRejected, no ModeMismatch | REQ-KissCamV2Mgr-043 |
| testBusyRejection | Every command during an operation, each exchange of a CAPTURE included, answers BUSY except DOWNLOAD_ABORT | REQ-KissCamV2Mgr-009 |
| testCaptureSequence | Mode unknown or different: Set Mode, Set Exposure, Capture; mode already expected: no Set Mode; an earlier SET_MODE is overridden; CaptureComplete(slot, testPattern, commanded exposure, mode), ImagesCaptured +1; an ACK with a 2-byte payload → FrameDiscarded(MALFORMED), ReplyTimeout(CAPTURE), no CaptureComplete | REQ-KissCamV2Mgr-013, REQ-KissCamV2Mgr-033 |
| testCaptureFailsEachStep | Timeout or 0xFF at Set Mode, Set Exposure and Capture → EXECUTION_ERROR, no further frame, no CaptureComplete | REQ-KissCamV2Mgr-013, REQ-KissCamV2Mgr-018, REQ-KissCamV2Mgr-019 |
| testNoCaptureInSleep | Set Exposure or Set Mode acknowledged in Sleep → ModeMismatch, EXECUTION_ERROR, no Capture frame, no retry; the same CAPTURE again, and a CAPTURE after the power-on line, start with Set Mode | REQ-KissCamV2Mgr-036, REQ-KissCamV2Mgr-021 |
| testExposureRangeCheck | CAPTURE exposure 1 and 961 → ExposureRejected, EXECUTION_ERROR, no frame; 2 and 960 sent | REQ-KissCamV2Mgr-031 |
| testCommandFrameBytes | Every Table 2 command leaves as the 7-byte §7.4.x frame, byte for byte | REQ-KissCamV2Mgr-001 |
| testChannelsFromReplies | Each Table 3 channel equals its named reply field (uptime, RXV/RXF, RegisterValue, RegisterWritten, LastCameraError, counters) | REQ-KissCamV2Mgr-022 |
| testOutcomeEventPerCommand | Every Table 2 command's OK and rejected outcome has its event with the named arguments | REQ-KissCamV2Mgr-023 |
| testDownloadFullAndPreview | 480 / 48 ordered line requests of the commanded slot; DownloadStarted and the product header on the first reply (imageMode = the mode argument, also when the camera is in another mode; exposure = the slot's record or EXPOSURE_UNKNOWN; 640×480 / 64×48) + one record per line; ProductsSent | REQ-KissCamV2Mgr-014, REQ-KissCamV2Mgr-015, REQ-KissCamV2Mgr-042 |
| testDownloadHdFourSlots | DOWNLOAD(SLOT_0, HD, FULL / PREVIEW) with the camera in SD → 4 × 480 / 4 × 48 line requests, slots 0, 1, 2, 3 in order, one product with header imageMode = HD, 1280×960 / 128×96, linesExpected 1920 / 192, slot-tagged records; CAPTURE / DOWNLOAD with mode HD and SLOT_1..3 → CommandRejected(HD_SLOT), no frame; DOWNLOAD(SLOT_2, SD) of the HD image → that quadrant | REQ-KissCamV2Mgr-014, REQ-KissCamV2Mgr-015, REQ-KissCamV2Mgr-035, REQ-KissCamV2Mgr-042 |
| testSlotExposureRecord | Header exposure per slot = its last acknowledged Capture; EXPOSURE_UNKNOWN when none; a capture refused by an error reply (in another mode too) or one that failed before the Capture frame records nothing; a Capture frame with no reply or an acknowledgement in another mode records EXPOSURE_UNKNOWN; kept across a mode change and the power-on line; an HD capture records the four slots | REQ-KissCamV2Mgr-041 |
| testDownloadPriority | DOWNLOAD(SLOT_1, SD, PREVIEW, 7 / 1 / 0xFFFFFFFF) → product header priority as commanded; priority 0 → IMAGE_DP_PRIORITY (default 10, then the parameter value, loaded and set with PRM_SET) | REQ-KissCamV2Mgr-037 |
| testDownloadLineRetryAndFail | Line timeout retried LINE_RETRIES times then DownloadFailed LINE_FAILED (WARNING_HI), partial product sent | REQ-KissCamV2Mgr-016, REQ-KissCamV2Mgr-017 |
| testDownloadFailedSendAndProductFull | Download frame refused → DownloadFailed SEND_FAILED; container full → PRODUCT_FULL | REQ-KissCamV2Mgr-017, REQ-KissCamV2Mgr-024 |
| testDownloadAbortCommanded | DOWNLOAD_ABORT during download → DownloadAborted (ACTIVITY_HI), partial product sent; rejected NO_DOWNLOAD when idle | REQ-KissCamV2Mgr-017, REQ-KissCamV2Mgr-026 |
| testReplyTimeoutTicks | Exchange fails after exactly REPLY_TIMEOUT_TICKS run ticks (default, parameter value loaded and set with PRM_SET, 0 = default); Timeouts channel | REQ-KissCamV2Mgr-018 |
| testCameraErrorReply | 0xFF reply → CameraError(operation, cmdByte, errorType, count), LastCameraError, CameraErrors | REQ-KissCamV2Mgr-019 |
| testMalformedAndStrayFrames | Bad length, wrong command byte, late reply, non-OK buffer → FrameDiscarded, DiscardedBytes, resync on 0x40; SET_MODE clears the throttle | REQ-KissCamV2Mgr-020 |
| testPowerOnBanner | POWER_ON_LINE in one buffer and split across two: idle → FrameDiscarded(MALFORMED, 21, head "MVP Came"), DiscardedBytes += 21, CameraPoweredOn (throttled, SET_MODE clears the throttle), expected mode Sleep; mid-DOWNLOAD → DownloadFailed(slot, n, CAMERA_RESTART), partial product sent, CameraRestarted(DOWNLOAD); mid-CAPTURE and mid-PING → CameraRestarted, EXECUTION_ERROR, no further frame; the following framed reply still parsed | REQ-KissCamV2Mgr-020, REQ-KissCamV2Mgr-034 |
| testSplitAndCrPayloadReply | Reply split across buffers and containing 0x0D parsed by length | REQ-KissCamV2Mgr-001, REQ-KissCamV2Mgr-020 |
| testModeMismatch | First reply sets the expected mode unchecked; then a reply in another mode, acknowledgement or error, → ModeMismatch, the operation fails, the reported mode becomes expected; a Write Register acknowledged in another mode is recorded (RegisterWritten, then RegisterWritesLost at the next Set Mode) except in Sleep; a download ends without a line retry; a refused Set Mode reporting the previous or the requested mode is no mismatch | REQ-KissCamV2Mgr-021, REQ-KissCamV2Mgr-040 |
| testReadRegister | READ_REGISTER → RegisterRead, RegisterValue, address echo checked | REQ-KissCamV2Mgr-025 |
| testWriteRegister | WRITE_REGISTER → frame with address and value, RegisterWritten event and channel, Exposure channel untouched; CAPTURE in the same mode: no Set Mode, no warning; CAPTURE in another mode or SET_MODE → RegisterWritesLost once; at a ModeMismatch too, and at a Set Mode that timed out or was refused reporting the requested mode (not again afterwards); none after a failed write or the power-on line | REQ-KissCamV2Mgr-025, REQ-KissCamV2Mgr-039, REQ-KissCamV2Mgr-040 |
| testSendAndAllocationFailure | drvSendOut failure on the first frame of every command and on a later frame of a CAPTURE → SendFailed, operation fails; product allocation failure → ProductAllocationFailed | REQ-KissCamV2Mgr-024 |
| testQueueFullHooks | Overflowing every async input: BUSY response, buffer returned, QueueOverflow per source, QueueOverflows sum | REQ-KissCamV2Mgr-029 |
| testPeriodicChannelWrite | State and counter channels written on change and again after TLM_PERIOD_TICKS idle run ticks | REQ-KissCamV2Mgr-030 |
| testRunPortSingleQueuedTick | run invoked N times before dispatch → one runInternal message; hook clears the atomic | REQ-KissCamV2Mgr-029 |
| testHealthPingAndDrvConnected | pingIn answered on pingOut; drvConnected ignored, idle and during an operation | — (interface) |

Component Development Checklist: [checklist.md](checklist.md)
