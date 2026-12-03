// ======================================================================
// \title  Apio16MgrTester.hpp
// \brief  hpp file for Apio16Mgr component test harness implementation class
// ======================================================================

#ifndef Device_Apio16MgrTester_HPP
#define Device_Apio16MgrTester_HPP

#include "fprime-devices/Apio16/Components/Apio16Mgr/Apio16Mgr.hpp"
#include "fprime-devices/Apio16/Components/Apio16Mgr/Apio16MgrGTestBase.hpp"

namespace Device {

class Apio16MgrTester final : public Apio16MgrGTestBase {
  public:
    // ----------------------------------------------------------------------
    // Constants
    // ----------------------------------------------------------------------

    // Maximum size of histories storing events, telemetry, and port outputs
    static const FwSizeType MAX_HISTORY_SIZE = 10;

    // Instance ID supplied to the component instance under test
    static const FwEnumStoreType TEST_INSTANCE_ID = 0;

  public:
    // ----------------------------------------------------------------------
    // Construction and destruction
    // ----------------------------------------------------------------------

    //! Construct object Apio16MgrTester
    Apio16MgrTester();

    //! Destroy object Apio16MgrTester
    ~Apio16MgrTester();

  public:
    // ----------------------------------------------------------------------
    // Tests
    // ----------------------------------------------------------------------

    //! Test for configurePin port
    void testConfigurePin();
    //! Test for configurePin port over SPI
    void testConfigurePinSpi();
    //! Test for configurePin port, I2C failure
    void testConfigurePinI2cFailure();
    //! Test for readPinDir port
    void testReadPinDir();
    //! Test for readPinDir port over SPI
    void testReadPinDirSpi();
    //! Test for readPinDir port when I2C is non-functional
    void testReadPinDirI2cFailure();
    //! Test for in port
    void testIn();
    //! Test for in port over SPI
    void testInSpi();
    //! Test for in port when I2C is non-functional
    void testInI2cFailure();
    //! Test for inAll port
    void testInAll();
    //! Test for inAll port over SPI
    void testInAllSpi();
    //! Test for inAll port when I2C is non-functional
    void testInAllI2cFailure();
    //! Test for out port
    void testOut();
    //! Test for out port over SPI
    void testOutSpi();
    //! Test for out port, I2C failure
    void testOutI2cFailure();
    //! Test for outAll port
    void testOutAll();
    //! Test for outAll port over SPI
    void testOutAllSpi();
    //! Test for outAll port, I2C failure
    void testOutAllI2cFailure();
    //! Test configure failing due to I2C failure
    void testConfigureI2cFailure();

  private:
    // ----------------------------------------------------------------------
    // Overrides for output port stubs
    //
    // Allow tests to simulate I2C failures: the default status is I2C_OK.
    // ----------------------------------------------------------------------

    //! Handler override for the write port
    Drv::I2cStatus from_write_handler(FwIndexType portNum, U32 addr, Fw::Buffer& serBuffer) final;

    //! Handler override for the writeRead port
    Drv::I2cStatus from_writeRead_handler(FwIndexType portNum,
                                          U32 addr,
                                          Fw::Buffer& writeBuffer,
                                          Fw::Buffer& readBuffer) final;

    // ----------------------------------------------------------------------
    // Helper functions
    // ----------------------------------------------------------------------

    //! Connect ports
    void connectPorts();

    //! Initialize components
    void initComponents();

  protected:
    // ----------------------------------------------------------------------
    // Member variables
    // ----------------------------------------------------------------------

    //! The component under test
    Apio16Mgr component;

    //! Status returned by the stubbed write port
    Drv::I2cStatus m_writeStatus = Drv::I2cStatus::I2C_OK;

    //! Status returned by the stubbed writeRead port
    Drv::I2cStatus m_writeReadStatus = Drv::I2cStatus::I2C_OK;
};

}  // namespace Device

#endif
