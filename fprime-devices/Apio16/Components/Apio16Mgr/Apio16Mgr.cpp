// ======================================================================
// \title  Apio16Mgr.cpp
// \brief  cpp file for Apio16Mgr component implementation class
// ======================================================================

#include "fprime-devices/Apio16/Components/Apio16Mgr/Apio16Mgr.hpp"
#include "fprime-devices/Apio16/Types/FppConstantsAc.hpp"

namespace Device {

constexpr U8 APIO16_PIN_PORT1 = 8;
constexpr U8 APIO16_PIN_MASK = 0x7;
constexpr U8 APIO16_WR_BUF_SIZE = 2;
constexpr U8 APIO16_2X_WR_BUF_SIZE = 3;
constexpr U8 APIO16_WR_RD_BUF_SIZE = 1;
constexpr U8 APIO16_2X_RD_BUF_SIZE = 2;
constexpr U8 APIO16_REG_READ_LOC = 1;
// SPI control byte: [C2:C0][R/W][reserved=0000], MSB first. R/W = 0 for read, 1 for write.
constexpr U8 APIO16_SPI_ADDR_SHIFT = 5;
constexpr U8 APIO16_SPI_WRITE_BIT = 1 << 4;
// SPI has no register auto-increment: each register needs its own address/control
// byte, so any 2-register transaction (read or write) is 4 bytes long.
constexpr U8 APIO16_SPI_2X_XFER_SIZE = 4;

// ----------------------------------------------------------------------
// Component construction and destruction
// ----------------------------------------------------------------------

Apio16Mgr ::Apio16Mgr(const char* const compName)
    : Apio16MgrComponentBase(compName), i2c_dev_addr(0), m_isFunctional(false), m_busConfig(I2C) {
    // Initialize register state to zero
    for (U32 i = 0; i < NUM_APIO16_REGISTERS; i++) {
        this->reg_state[i] = 0;
    }
}

Apio16Mgr ::~Apio16Mgr() {}

void Apio16Mgr ::configure(U32 i2cDevAddr, Apio16BusConfig busConfig) {
    // Set I2C device address
    this->i2c_dev_addr = i2cDevAddr;
    // Set bus configuration
    this->m_busConfig = busConfig;
    // Initialize functional status to true (assume I2c works)
    this->m_isFunctional = true;

    // I2C: write the pair's first register address, then an auto-incrementing
    // 2-byte read (writeRead_out) returns both registers directly.
    // SPI: full-duplex, and the device only returns a register's data one
    // byte after that register's address is clocked out. Reading a pair
    // therefore requires resending both addresses, each followed by a
    // reserved byte: [regA, reserved, regB, reserved] -> data at indices 1, 3.
    const U8 writeBufferSize = (this->m_busConfig == I2C) ? APIO16_WR_RD_BUF_SIZE : APIO16_SPI_2X_XFER_SIZE;
    const U8 readBufferSize = (this->m_busConfig == I2C) ? APIO16_2X_RD_BUF_SIZE : APIO16_SPI_2X_XFER_SIZE;

    U8 write_buffer[APIO16_SPI_2X_XFER_SIZE] = {0};
    U8 read_buffer[APIO16_SPI_2X_XFER_SIZE] = {0};
    Fw::Buffer writeBuffer(write_buffer, writeBufferSize);
    Fw::Buffer readBuffer(read_buffer, readBufferSize);

    // Register pairs to read (each pair ping-pongs between two registers)
    constexpr Apio16Reg reg_pairs[] = {
        Apio16Reg::INPUT_R0,      // R0-R1: Input
        Apio16Reg::OUTPUT_R2,     // R2-R3: Output
        Apio16Reg::INPUT_INV_R4,  // R4-R5: Input Inversion
        Apio16Reg::OUTPUT_EN_R6   // R6-R7: Output Enable
    };

    for (const auto reg : reg_pairs) {
        if (this->m_busConfig == I2C) {
            write_buffer[0] = static_cast<U8>(reg);
            Drv::I2cStatus status = this->writeRead_out(0, this->i2c_dev_addr, writeBuffer, readBuffer);
            if (status != Drv::I2cStatus::I2C_OK) {
                this->m_isFunctional = false;
                return;
            }
            this->reg_state[reg] = read_buffer[0];
            this->reg_state[reg + 1] = read_buffer[1];
        } else {
            write_buffer[0] = static_cast<U8>(reg) << APIO16_SPI_ADDR_SHIFT;
            write_buffer[2] = static_cast<U8>(reg + 1) << APIO16_SPI_ADDR_SHIFT;
            this->spiReadWrite_out(0, writeBuffer, readBuffer);
            this->reg_state[reg] = read_buffer[APIO16_REG_READ_LOC];
            this->reg_state[reg + 1] = read_buffer[APIO16_REG_READ_LOC + 2];
        }
    }
}

// ----------------------------------------------------------------------
// Handler implementations for typed input ports
// ----------------------------------------------------------------------

void Apio16Mgr ::configurePin_handler(FwIndexType portNum, const Fw::Direction& dir) {
    FW_ASSERT(portNum < APIO16_NUM_PINS, portNum);

    // Exit if I2c is broken
    if (!this->m_isFunctional) {
        return;
    }

    // Apio16 only support IN and OUT pin configurations
    FW_ASSERT(dir == Fw::Direction::IN || dir == Fw::Direction::OUT, dir);
    // Get register and pin locations from portNum
    U8 pin = portNum & APIO16_PIN_MASK;
    Apio16Reg reg = (portNum < APIO16_PIN_PORT1) ? Apio16Reg::OUTPUT_EN_R6 : Apio16Reg::OUTPUT_EN_R7;

    // Determine the Output Enable register value from previous state and requested direction
    U8 output_en_val = 1 << pin;
    this->reg_state[reg] = (dir == Fw::Direction::OUT) ? (this->reg_state[reg] & ~(output_en_val))
                                                       : (this->reg_state[reg] | output_en_val);

    // Build write buffer. I2C uses the raw register address; SPI packs the
    // address into bits 7:5 of a control byte with the write bit set.
    U8 data_buffer[APIO16_WR_BUF_SIZE] = {0, this->reg_state[reg]};
    data_buffer[0] = (this->m_busConfig == I2C)
                         ? static_cast<U8>(reg)
                         : (static_cast<U8>(reg) << APIO16_SPI_ADDR_SHIFT) | APIO16_SPI_WRITE_BIT;
    Fw::Buffer serBuffer(data_buffer, APIO16_WR_BUF_SIZE);

    // Write data to output port
    if (this->m_busConfig == I2C) {
        Drv::I2cStatus status = this->write_out(0, this->i2c_dev_addr, serBuffer);
        // FIXME - Long term we'll need to handle invalid I2C status with some sort
        // of fault protection/EVR
        this->m_isFunctional = (status != Drv::I2cStatus::I2C_OK) ? false : true;
    } else {
        // Establish read buffer but ignore the output as it is not needed for write operations
        U8 read_buffer[APIO16_WR_BUF_SIZE] = {0};
        Fw::Buffer readBuffer(read_buffer, APIO16_WR_BUF_SIZE);
        this->spiReadWrite_out(0, serBuffer, readBuffer);
    }
}

Fw::Direction Apio16Mgr ::readPinDir_handler(FwIndexType portNum) {
    FW_ASSERT(portNum < APIO16_NUM_PINS, portNum);

    // Exit if I2c is broken
    if (!this->m_isFunctional) {
        return Fw::Direction::IN;
    }

    // Get register and pin locations from portNum
    U8 pin = portNum & APIO16_PIN_MASK;
    Apio16Reg reg = (portNum < APIO16_PIN_PORT1) ? Apio16Reg::OUTPUT_EN_R6 : Apio16Reg::OUTPUT_EN_R7;

    /* I2C: a write transaction sends just the register address, then a
       separate read transaction returns the register value directly.
       SPI: full-duplex, and the device only returns data one byte after the
       address is clocked out, so the transfer is 2 bytes with the register
       value landing at index APIO16_REG_READ_LOC. */
    const U8 xferSize = (this->m_busConfig == I2C) ? APIO16_WR_RD_BUF_SIZE : APIO16_WR_BUF_SIZE;
    const U8 dataIdx = (this->m_busConfig == I2C) ? 0 : APIO16_REG_READ_LOC;

    U8 write_buffer[APIO16_WR_BUF_SIZE] = {0};
    U8 read_buffer[APIO16_WR_BUF_SIZE] = {0};
    write_buffer[0] =
        (this->m_busConfig == I2C) ? static_cast<U8>(reg) : (static_cast<U8>(reg) << APIO16_SPI_ADDR_SHIFT);
    Fw::Buffer writeBuffer(write_buffer, xferSize);
    Fw::Buffer readBuffer(read_buffer, xferSize);

    // Read data from output port
    if (this->m_busConfig == I2C) {
        Drv::I2cStatus status = this->writeRead_out(0, this->i2c_dev_addr, writeBuffer, readBuffer);
        // FIXME - Long term we'll need to handle invalid I2C status with some sort
        // of fault protection/EVR
        this->m_isFunctional = (status != Drv::I2cStatus::I2C_OK) ? false : true;
    } else {
        this->spiReadWrite_out(0, writeBuffer, readBuffer);
    }

    // Return pin value from read buffer
    return (((read_buffer[dataIdx] & (1 << pin)) != 0) ? Fw::Direction::IN : Fw::Direction::OUT);
}

Fw::Logic Apio16Mgr ::in_handler(FwIndexType portNum) {
    FW_ASSERT(portNum < APIO16_NUM_PINS, portNum);

    // Exit if I2c is broken
    if (!this->m_isFunctional) {
        return Fw::Logic::LOW;
    }

    // Get register and pin locations from portNum
    U8 pin = portNum & APIO16_PIN_MASK;
    Apio16Reg reg = (portNum < APIO16_PIN_PORT1) ? Apio16Reg::INPUT_R0 : Apio16Reg::INPUT_R1;

    /* I2C: a write transaction sends just the register address, then a
       separate read transaction returns the register value directly.
       SPI: full-duplex, and the device only returns data one byte after the
       address is clocked out, so the transfer is 2 bytes with the register
       value landing at index APIO16_REG_READ_LOC. */
    const U8 xferSize = (this->m_busConfig == I2C) ? APIO16_WR_RD_BUF_SIZE : APIO16_WR_BUF_SIZE;
    const U8 dataIdx = (this->m_busConfig == I2C) ? 0 : APIO16_REG_READ_LOC;

    U8 write_buffer[APIO16_WR_BUF_SIZE] = {0};
    U8 read_buffer[APIO16_WR_BUF_SIZE] = {0};
    write_buffer[0] =
        (this->m_busConfig == I2C) ? static_cast<U8>(reg) : (static_cast<U8>(reg) << APIO16_SPI_ADDR_SHIFT);
    Fw::Buffer writeBuffer(write_buffer, xferSize);
    Fw::Buffer readBuffer(read_buffer, xferSize);

    // Read data from output port
    if (this->m_busConfig == I2C) {
        Drv::I2cStatus status = this->writeRead_out(0, this->i2c_dev_addr, writeBuffer, readBuffer);
        // FIXME - Long term we'll need to handle invalid I2C status with some sort
        // of fault protection/EVR
        this->m_isFunctional = (status != Drv::I2cStatus::I2C_OK) ? false : true;
    } else {
        this->spiReadWrite_out(0, writeBuffer, readBuffer);
    }

    // Return pin value from read buffer
    return (((read_buffer[dataIdx] & (1 << pin)) != 0) ? Fw::Logic::HIGH : Fw::Logic::LOW);
}

Device::pinState Apio16Mgr ::inAll_handler(FwIndexType portNum) {
    Device::pinState pin_return;

    // Exit if I2c is broken
    if (!this->m_isFunctional) {
        return pin_return;
    }

    // Assert that output enable register states for all pins are all in the high state,
    // indicating that they are enabled for input
    FW_ASSERT((this->reg_state[Apio16Reg::OUTPUT_EN_R6] == 0xFF && this->reg_state[Apio16Reg::OUTPUT_EN_R7] == 0xFF),
              this->reg_state[Apio16Reg::OUTPUT_EN_R6], this->reg_state[Apio16Reg::OUTPUT_EN_R7]);

    // I2C: write the starting register address, then an auto-incrementing
    // 2-byte read (writeRead_out) returns both registers directly.
    // SPI has no auto-increment and the response to an address byte lands one
    // byte later, so reading both registers means resending each address:
    // [R0, reserved, R1, reserved] -> data at indices 1, 3.
    const U8 writeBufferSize = (this->m_busConfig == I2C) ? APIO16_WR_RD_BUF_SIZE : APIO16_SPI_2X_XFER_SIZE;
    const U8 readBufferSize = (this->m_busConfig == I2C) ? APIO16_2X_RD_BUF_SIZE : APIO16_SPI_2X_XFER_SIZE;
    const U8 dataIdx0 = (this->m_busConfig == I2C) ? 0 : APIO16_REG_READ_LOC;
    const U8 dataIdx1 = (this->m_busConfig == I2C) ? 1 : (APIO16_REG_READ_LOC + 2);

    U8 write_buffer[APIO16_SPI_2X_XFER_SIZE] = {0};
    U8 read_buffer[APIO16_SPI_2X_XFER_SIZE] = {0};
    Fw::Buffer writeBuffer(write_buffer, writeBufferSize);
    Fw::Buffer readBuffer(read_buffer, readBufferSize);

    // Read data from output port
    if (this->m_busConfig == I2C) {
        write_buffer[0] = static_cast<U8>(Apio16Reg::INPUT_R0);
        Drv::I2cStatus status = this->writeRead_out(0, this->i2c_dev_addr, writeBuffer, readBuffer);
        // FIXME - Long term we'll need to handle invalid I2C status with some sort
        // of fault protection/EVR
        this->m_isFunctional = (status != Drv::I2cStatus::I2C_OK) ? false : true;
    } else {
        write_buffer[0] = static_cast<U8>(Apio16Reg::INPUT_R0) << APIO16_SPI_ADDR_SHIFT;
        write_buffer[2] = static_cast<U8>(Apio16Reg::INPUT_R1) << APIO16_SPI_ADDR_SHIFT;
        this->spiReadWrite_out(0, writeBuffer, readBuffer);
    }

    // Build out pinState return array
    for (U8 i = 0, j = APIO16_PIN_PORT1; i < APIO16_PIN_PORT1; i++, j++) {
        pin_return.get_pins()[i] = ((read_buffer[dataIdx0] & (1 << i)) != 0) ? Fw::Logic::HIGH : Fw::Logic::LOW;
        pin_return.get_pins()[j] = ((read_buffer[dataIdx1] & (1 << i)) != 0) ? Fw::Logic::HIGH : Fw::Logic::LOW;
    }

    return pin_return;
}

void Apio16Mgr ::out_handler(FwIndexType portNum, const Fw::Logic& pinState) {
    FW_ASSERT(portNum < APIO16_NUM_PINS, portNum);

    // Exit if I2c is broken
    if (!this->m_isFunctional) {
        return;
    }

    // Get register and pin locations from portNum
    U8 pin = portNum & APIO16_PIN_MASK;
    Apio16Reg reg = (portNum < APIO16_PIN_PORT1) ? Apio16Reg::OUTPUT_R2 : Apio16Reg::OUTPUT_R3;

    // Determine new output state
    U8 output_val = 1 << pin;
    this->reg_state[reg] =
        (pinState == Fw::Logic::LOW) ? (this->reg_state[reg] & ~(output_val)) : (this->reg_state[reg] | output_val);

    // Build write buffer. I2C uses the raw register address; SPI packs the
    // address into bits 7:5 of a control byte with the write bit set.
    U8 data_buffer[APIO16_WR_BUF_SIZE] = {0, this->reg_state[reg]};
    data_buffer[0] = (this->m_busConfig == I2C)
                         ? static_cast<U8>(reg)
                         : (static_cast<U8>(reg) << APIO16_SPI_ADDR_SHIFT) | APIO16_SPI_WRITE_BIT;
    Fw::Buffer serBuffer(data_buffer, APIO16_WR_BUF_SIZE);

    // Write data to output port
    if (this->m_busConfig == I2C) {
        Drv::I2cStatus status = this->write_out(0, this->i2c_dev_addr, serBuffer);
        // FIXME - Long term we'll need to handle invalid I2C status with some sort
        // of fault protection/EVR
        this->m_isFunctional = (status != Drv::I2cStatus::I2C_OK) ? false : true;
    } else {
        // Establish read buffer but ignore the output as it is not needed for write operations
        U8 read_buffer[APIO16_WR_BUF_SIZE] = {0};
        Fw::Buffer readBuffer(read_buffer, APIO16_WR_BUF_SIZE);
        this->spiReadWrite_out(0, serBuffer, readBuffer);
    }
}

void Apio16Mgr ::outAll_handler(FwIndexType portNum, const Device::pinState& pinState) {
    // Exit if I2c is broken
    if (!this->m_isFunctional) {
        return;
    }

    // Build register write bytes
    // Since we're updating all pins, zero out the current output register states
    this->reg_state[Apio16Reg::OUTPUT_R2] = 0;
    this->reg_state[Apio16Reg::OUTPUT_R3] = 0;
    for (U32 i = 0, j = APIO16_PIN_PORT1; i < APIO16_PIN_PORT1; i++, j++) {
        this->reg_state[Apio16Reg::OUTPUT_R2] |= (static_cast<U8>(pinState.get_pins()[i]) << i);
        this->reg_state[Apio16Reg::OUTPUT_R3] |= (static_cast<U8>(pinState.get_pins()[j]) << i);
    }

    // I2C: a 3-byte transaction with a starting address followed by 2
    // auto-incrementing data bytes.
    // SPI has no auto-increment, so each register needs its own address/
    // control byte immediately before its data byte:
    // [R2|write, dataR2, R3|write, dataR3].
    U8 data_buffer[APIO16_SPI_2X_XFER_SIZE] = {0};
    U8 xferSize;
    if (this->m_busConfig == I2C) {
        data_buffer[0] = static_cast<U8>(Apio16Reg::OUTPUT_R2);
        data_buffer[1] = this->reg_state[Apio16Reg::OUTPUT_R2];
        data_buffer[2] = this->reg_state[Apio16Reg::OUTPUT_R3];
        xferSize = APIO16_2X_WR_BUF_SIZE;
    } else {
        data_buffer[0] = (static_cast<U8>(Apio16Reg::OUTPUT_R2) << APIO16_SPI_ADDR_SHIFT) | APIO16_SPI_WRITE_BIT;
        data_buffer[1] = this->reg_state[Apio16Reg::OUTPUT_R2];
        data_buffer[2] = (static_cast<U8>(Apio16Reg::OUTPUT_R3) << APIO16_SPI_ADDR_SHIFT) | APIO16_SPI_WRITE_BIT;
        data_buffer[3] = this->reg_state[Apio16Reg::OUTPUT_R3];
        xferSize = APIO16_SPI_2X_XFER_SIZE;
    }
    Fw::Buffer serBuffer(data_buffer, xferSize);

    // Write data to output port
    if (this->m_busConfig == I2C) {
        Drv::I2cStatus status = this->write_out(0, this->i2c_dev_addr, serBuffer);
        // FIXME - Long term we'll need to handle invalid I2C status with some sort
        // of fault protection/EVR
        this->m_isFunctional = (status != Drv::I2cStatus::I2C_OK) ? false : true;
    } else {
        // Establish read buffer but ignore the output as it is not needed for write operations
        U8 read_buffer[APIO16_SPI_2X_XFER_SIZE] = {0};
        Fw::Buffer readBuffer(read_buffer, xferSize);
        this->spiReadWrite_out(0, serBuffer, readBuffer);
    }
}
}  // namespace Device
