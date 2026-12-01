module Device {

    @ The APIO16 has 2 ports, each with 8 pins
    constant APIO16_NUM_PINS = 16

    @ Array type capturing all APIO16 pin states
    # FIXME: This should be a plain array, not a struct, but we have to use a struct until
    # https://github.com/nasa/fpp/issues/712 is fixed, which will including optimizing
    # toString(), eliminating the stack frame size error.
    struct pinState {
        pins: [APIO16_NUM_PINS] Fw.Logic
    }

}
