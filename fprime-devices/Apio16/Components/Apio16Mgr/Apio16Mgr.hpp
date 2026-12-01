// ======================================================================
// \title  Apio16Mgr.hpp
// \brief  hpp file for Apio16Mgr component implementation class
// ======================================================================

#ifndef Apio16_Apio16Mgr_HPP
#define Apio16_Apio16Mgr_HPP

#include "fprime-devices/Apio16/Components/Apio16Mgr/Apio16MgrComponentAc.hpp"
#include "Fw/Types/DirectionEnumAc.hpp"
#include "Fw/Types/LogicEnumAc.hpp"

namespace Apio16 {

// Apio16 Register Types and Port values
// This enumeration is derived from the Apio16 datasheet
enum Apio16Reg {
    INPUT_R0 = 0,
    INPUT_R1,
    OUTPUT_R2,
    OUTPUT_R3,
    INPUT_INV_R4,
    INPUT_INV_R5,
    OUTPUT_EN_R6,
    OUTPUT_EN_R7,

    NUM_APIO16_REGISTERS
};

// Apio16 bus configuration
enum Apio16BusConfig {
    I2C = 0,
    SPI,
};

class Apio16Mgr final : public Apio16MgrComponentBase {
  public:
    // ----------------------------------------------------------------------
    // Component construction and destruction
    // ----------------------------------------------------------------------

    //! Construct Apio16Mgr object
    Apio16Mgr(const char* const compName);  //!< The component name

    //! Destroy Apio16Mgr object
    ~Apio16Mgr();

    //! Configure Apio16Mgr with I2C address and bus configuration
    void configure(U32 i2cDevAddr, Apio16BusConfig busConfig = I2C);

  private:
    // ----------------------------------------------------------------------
    // Handler implementations for typed input ports
    // ----------------------------------------------------------------------

    //! Handler implementation for configurePin
    //!
    //! Port instantiation to configure a pin as input or output
    void configurePin_handler(FwIndexType portNum,  //!< The port number
                              const Fw::Direction& dir) override;

    //! Handler implementation for readPinDir
    //!
    //! Port instantiation to read pin configuration
    Fw::Direction readPinDir_handler(FwIndexType portNum  //!< The port number
                                     ) override;

    //! Handler implementation for in
    //!
    //! Port instantiation to read input pin state
    Fw::Logic in_handler(FwIndexType portNum  //!< The port number
                         ) override;

    //! Handler implementation for inAll
    //!
    //! Port instantiation to read all input pins state
    Apio16::pinState inAll_handler(FwIndexType portNum) override;

    //! Handler implementation for out
    //!
    //! Port instantiation to set output pin state
    void out_handler(FwIndexType portNum,  //!< The port number
                     const Fw::Logic& pinState) override;

    //! Handler implementation for outAll
    //!
    //! Port instantiation to set all output pins state
    void outAll_handler(FwIndexType portNum, const Apio16::pinState& pinState) override;

    // Register States
    U8 reg_state[NUM_APIO16_REGISTERS];
    // APIO16 board-specific I2C device address
    U32 i2c_dev_addr;
    // Configuration status indicating I2C is functional
    // (the SPI port returns no status so this only applies to I2C)
    bool m_isFunctional;
    // Bus selected to communicate with the APIO16
    Apio16BusConfig m_busConfig;
};

}  // namespace Apio16

#endif
