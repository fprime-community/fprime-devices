module Device {

    @ Port to configure single pin direction
    port Apio16Config(dir : Fw.Direction)

    @ Port to read configuration of single pin
    port Apio16ConfigDir() -> Fw.Direction

    @ Port to set output single pin state
    port Apio16SetPinOut(pinState : Fw.Logic)

    @ Port to set all output pins state
    port Apio16SetAllPinsOut (pinState : pinState)

    @ Port to read input pin state
    port Apio16GetPinIn() -> Fw.Logic

    @ Port to read all input pins state
    port Apio16GetAllPinsIn() -> pinState

}
