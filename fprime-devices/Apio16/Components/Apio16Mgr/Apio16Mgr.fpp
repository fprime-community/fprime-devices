module Apio16 {

    @ Provides DISCI/DISCO interfaces on an APIO16 I/O Expander connected over I2C
    passive component Apio16Mgr {
        @Port instantiation to configure a pin as input or output
        sync input port configurePin: [APIO16_NUM_PINS] Apio16Config

        @Port instantiation to read configuration state of pin
        sync input port readPinDir: [APIO16_NUM_PINS] Apio16ConfigDir

        @Port instantiation to set output pin state
        sync input port out : [APIO16_NUM_PINS] Apio16SetPinOut

        @Port instantiation to set all output pins state
        sync input port outAll : Apio16SetAllPinsOut

        @Port instantiation to read input pin state
        sync input port in : [APIO16_NUM_PINS] Apio16GetPinIn

        @Port instantiation to read all input pins state
        sync input port inAll : Apio16GetAllPinsIn

        @Port instantiation to drive the I2C read behavior
        output port read : Drv.I2c

        @Port instantiation to drive the I2C write behavior
        output port write : Drv.I2c

        @Port instantiation to drive the I2C write behavior
        output port writeRead : Drv.I2cWriteRead

        @Port instantiation to drive the SPI read/write behavior
        output port spiReadWrite: Drv.SpiReadWrite
    }
}
