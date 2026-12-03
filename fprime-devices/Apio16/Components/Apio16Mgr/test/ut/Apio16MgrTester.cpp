// ======================================================================
// \title  Apio16MgrTester.cpp
// \brief  cpp file for Apio16Mgr component test harness implementation class
// ======================================================================

#include "Apio16MgrTester.hpp"
#include "fprime-devices/Apio16/Types/FppConstantsAc.hpp"

namespace Device {

// ----------------------------------------------------------------------
// Construction and destruction
// ----------------------------------------------------------------------

Apio16MgrTester ::Apio16MgrTester() : Apio16MgrGTestBase("Apio16MgrTester", Apio16MgrTester::MAX_HISTORY_SIZE), component("Apio16Mgr") {
    this->initComponents();
    this->connectPorts();
}

Apio16MgrTester ::~Apio16MgrTester() {}

// ----------------------------------------------------------------------
// Tests
// ----------------------------------------------------------------------

void Apio16MgrTester ::testConfigurePin() {
    this->component.configure(0x20);
    // U8 data_buffer[2] = {static_cast<U8>(Apio16Reg::OUTPUT_EN_R6), static_cast<U8>(0xEF)};
    // Fw::Buffer serBuffer(data_buffer, 2);

    this->invoke_to_configurePin(0, Fw::Direction::OUT);
    ASSERT_from_write_SIZE(1);
    ASSERT_from_writeRead_SIZE(4);
    // The port check on write fails because the serBuffer pointer is not static
    // so the check on the data pointer fails; unclear if there is a way to actual
    // verify the data on the output port
    // ASSERT_from_write(0, 0x20, serBuffer);
}

void Apio16MgrTester ::testConfigurePinSpi() {
    this->component.configure(0x20, Apio16BusConfig::SPI);

    this->invoke_to_configurePin(0, Fw::Direction::OUT);
    // 4 calls from configure (one per register pair) plus 1 from configurePin
    ASSERT_from_spiReadWrite_SIZE(5);
}

void Apio16MgrTester ::testConfigurePinI2cFailure() {
    this->component.configure(0x20);
    this->clearHistory();

    // Write fails; component transitions to non-functional
    this->m_writeStatus = Drv::I2cStatus::I2C_WRITE_ERR;
    this->invoke_to_configurePin(0, Fw::Direction::OUT);
    ASSERT_from_write_SIZE(1);

    // Non-functional: subsequent calls return early without touching the bus
    this->clearHistory();
    this->invoke_to_configurePin(0, Fw::Direction::OUT);
    ASSERT_from_write_SIZE(0);
}

void Apio16MgrTester ::testReadPinDir() {
    this->component.configure(0x20);

    Fw::Direction dir = this->invoke_to_readPinDir(0);
    EXPECT_EQ(dir, Fw::Direction::OUT);
    ASSERT_from_writeRead_SIZE(5);
}

void Apio16MgrTester ::testReadPinDirSpi() {
    this->component.configure(0x20, Apio16BusConfig::SPI);

    Fw::Direction dir = this->invoke_to_readPinDir(0);
    EXPECT_EQ(dir, Fw::Direction::OUT);
    ASSERT_from_spiReadWrite_SIZE(5);
}

void Apio16MgrTester ::testReadPinDirI2cFailure() {
    // Configure fails on the very first register pair, leaving the component non-functional
    this->m_writeReadStatus = Drv::I2cStatus::I2C_READ_ERR;
    this->component.configure(0x20);
    ASSERT_from_writeRead_SIZE(1);

    this->clearHistory();
    Fw::Direction dir = this->invoke_to_readPinDir(0);
    EXPECT_EQ(dir, Fw::Direction::IN);
    ASSERT_from_writeRead_SIZE(0);
}

void Apio16MgrTester ::testIn() {
    this->component.configure(0x20);

    Fw::Logic in_state = this->invoke_to_in(0);
    ASSERT_from_writeRead_SIZE(5);
    EXPECT_EQ(in_state, Fw::Logic::LOW);
    // The port check on writeRead fails because the writeBuffer and readBuffer pointers are not static
    // so the check on the data pointers fail; unclear if there is a way to actual
    // verify the data on the output port
    // ASSERT_from_writeRead(0, 0x20, writeBuffer, readBuffer);
}

void Apio16MgrTester ::testInSpi() {
    this->component.configure(0x20, Apio16BusConfig::SPI);

    Fw::Logic in_state = this->invoke_to_in(0);
    EXPECT_EQ(in_state, Fw::Logic::LOW);
    ASSERT_from_spiReadWrite_SIZE(5);
}

void Apio16MgrTester ::testInI2cFailure() {
    this->component.configure(0x20);
    this->clearHistory();

    // Read fails; component transitions to non-functional
    this->m_writeReadStatus = Drv::I2cStatus::I2C_READ_ERR;
    Fw::Logic in_state = this->invoke_to_in(0);
    EXPECT_EQ(in_state, Fw::Logic::LOW);
    ASSERT_from_writeRead_SIZE(1);

    // Non-functional: subsequent calls return early without touching the bus
    this->clearHistory();
    in_state = this->invoke_to_in(0);
    EXPECT_EQ(in_state, Fw::Logic::LOW);
    ASSERT_from_writeRead_SIZE(0);
}

void Apio16MgrTester ::testInAll() {
    this->component.configure(0x20);

    // Configure all pins as inputs (required by inAll assertion)
    for (U32 i = 0; i < APIO16_NUM_PINS; i++) {
        this->invoke_to_configurePin(i, Fw::Direction::IN);
        // Clear history inside loop to prevent port overflow
        this->clearHistory();
    }

    Device::pinState in_state = this->invoke_to_inAll(0);
    ASSERT_from_writeRead_SIZE(1);  // One read operation to get input state
    for (U32 i = 0; i < APIO16_NUM_PINS; i++) {
        EXPECT_EQ(in_state.get_pins()[i], Fw::Logic::LOW);
    }
    // The port check on writeRead fails because the writeBuffer and readBuffer pointers are not static
    // so the check on the data pointers fail; unclear if there is a way to actual
    // verify the data on the output port
    // ASSERT_from_writeRead(0, 0x20, writeBuffer, readBuffer);
}

void Apio16MgrTester ::testInAllSpi() {
    this->component.configure(0x20, Apio16BusConfig::SPI);

    for (U32 i = 0; i < APIO16_NUM_PINS; i++) {
        this->invoke_to_configurePin(i, Fw::Direction::IN);
        this->clearHistory();
    }

    Device::pinState in_state = this->invoke_to_inAll(0);
    ASSERT_from_spiReadWrite_SIZE(1);
    for (U32 i = 0; i < APIO16_NUM_PINS; i++) {
        EXPECT_EQ(in_state.get_pins()[i], Fw::Logic::LOW);
    }
}

void Apio16MgrTester ::testInAllI2cFailure() {
    this->component.configure(0x20);

    for (U32 i = 0; i < APIO16_NUM_PINS; i++) {
        this->invoke_to_configurePin(i, Fw::Direction::IN);
        this->clearHistory();
    }

    // Read fails; component transitions to non-functional
    this->m_writeReadStatus = Drv::I2cStatus::I2C_READ_ERR;
    (void)this->invoke_to_inAll(0);
    ASSERT_from_writeRead_SIZE(1);

    // Non-functional: the next call returns early, before the FW_ASSERT check on pin direction state
    this->clearHistory();
    Device::pinState in_state = this->invoke_to_inAll(0);
    ASSERT_from_writeRead_SIZE(0);
    for (U32 i = 0; i < APIO16_NUM_PINS; i++) {
        EXPECT_EQ(in_state.get_pins()[i], Fw::Logic::LOW);
    }
}

void Apio16MgrTester ::testOut() {
    this->component.configure(0x20);
    this->invoke_to_out(0, Fw::Logic::HIGH);
    ASSERT_from_write_SIZE(1);
    ASSERT_from_writeRead_SIZE(4);
    // The port check on write fails because the serBuffer pointer is not static
    // so the check on the data pointer fails; unclear if there is a way to actual
    // verify the data on the output port
    // ASSERT_from_write(0, 0x20, serBuffer);
}

void Apio16MgrTester ::testOutSpi() {
    this->component.configure(0x20, Apio16BusConfig::SPI);

    this->invoke_to_out(0, Fw::Logic::HIGH);
    ASSERT_from_spiReadWrite_SIZE(5);
}

void Apio16MgrTester ::testOutI2cFailure() {
    this->component.configure(0x20);
    this->clearHistory();

    // Write fails; component transitions to non-functional
    this->m_writeStatus = Drv::I2cStatus::I2C_WRITE_ERR;
    this->invoke_to_out(0, Fw::Logic::HIGH);
    ASSERT_from_write_SIZE(1);

    // Non-functional: subsequent calls return early without touching the bus
    this->clearHistory();
    this->invoke_to_out(0, Fw::Logic::HIGH);
    ASSERT_from_write_SIZE(0);
}

void Apio16MgrTester ::testOutAll() {
    this->component.configure(0x20);
    ASSERT_from_writeRead_SIZE(4);
    Device::pinState out_pins({Fw::Logic::LOW, Fw::Logic::HIGH, Fw::Logic::LOW, Fw::Logic::HIGH, Fw::Logic::LOW,
                               Fw::Logic::HIGH, Fw::Logic::LOW, Fw::Logic::HIGH, Fw::Logic::LOW, Fw::Logic::LOW,
                               Fw::Logic::LOW, Fw::Logic::LOW, Fw::Logic::LOW, Fw::Logic::LOW, Fw::Logic::LOW,
                               Fw::Logic::LOW});

    // Configure all pins as output pins
    for (U32 i = 0; i < APIO16_NUM_PINS; i++) {
        this->invoke_to_configurePin(i, Fw::Direction::OUT);
        // clear out port history to prevent port overflow
        this->clearHistory();
    }
    this->invoke_to_outAll(0, out_pins);
    ASSERT_from_write_SIZE(1);
    // The port check on write fails because the serBuffer pointer is not static
    // so the check on the data pointer fails; unclear if there is a way to actual
    // verify the data on the output port
    // ASSERT_from_write(0, 0x20, serBuffer);
}

void Apio16MgrTester ::testOutAllSpi() {
    this->component.configure(0x20, Apio16BusConfig::SPI);
    Device::pinState out_pins(Fw::Logic::HIGH);

    for (U32 i = 0; i < APIO16_NUM_PINS; i++) {
        this->invoke_to_configurePin(i, Fw::Direction::OUT);
        this->clearHistory();
    }
    this->invoke_to_outAll(0, out_pins);
    ASSERT_from_spiReadWrite_SIZE(1);
}

void Apio16MgrTester ::testOutAllI2cFailure() {
    this->component.configure(0x20);
    Device::pinState out_pins(Fw::Logic::HIGH);

    for (U32 i = 0; i < APIO16_NUM_PINS; i++) {
        this->invoke_to_configurePin(i, Fw::Direction::OUT);
        this->clearHistory();
    }

    // Write fails; component transitions to non-functional
    this->m_writeStatus = Drv::I2cStatus::I2C_WRITE_ERR;
    this->invoke_to_outAll(0, out_pins);
    ASSERT_from_write_SIZE(1);

    // Non-functional: subsequent calls return early without touching the bus
    this->clearHistory();
    this->invoke_to_outAll(0, out_pins);
    ASSERT_from_write_SIZE(0);
}

void Apio16MgrTester ::testConfigureI2cFailure() {
    // Fails on the first register pair and aborts without reading the rest
    this->m_writeReadStatus = Drv::I2cStatus::I2C_READ_ERR;
    this->component.configure(0x20);
    ASSERT_from_writeRead_SIZE(1);

    // Non-functional: handlers return early without touching the bus
    this->clearHistory();
    this->invoke_to_out(0, Fw::Logic::HIGH);
    ASSERT_from_write_SIZE(0);
}

// ----------------------------------------------------------------------
// Overrides for output port stubs
// ----------------------------------------------------------------------

Drv::I2cStatus Apio16MgrTester ::from_write_handler(FwIndexType portNum, U32 addr, Fw::Buffer& serBuffer) {
    this->pushFromPortEntry_write(addr, serBuffer);
    return this->m_writeStatus;
}

Drv::I2cStatus Apio16MgrTester ::from_writeRead_handler(FwIndexType portNum,
                                                      U32 addr,
                                                      Fw::Buffer& writeBuffer,
                                                      Fw::Buffer& readBuffer) {
    this->pushFromPortEntry_writeRead(addr, writeBuffer, readBuffer);
    return this->m_writeReadStatus;
}

}  // namespace Device
