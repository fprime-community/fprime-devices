// ======================================================================
// \title  Apio16MgrTestMain.cpp
// \brief  cpp file for Apio16Mgr component test main function
// ======================================================================

#include "Apio16MgrTester.hpp"

TEST(Nominal, testConfigurePin) {
    Apio16::Apio16MgrTester tester;
    tester.testConfigurePin();
}
TEST(Nominal, testConfigurePinSpi) {
    Apio16::Apio16MgrTester tester;
    tester.testConfigurePinSpi();
}
TEST(Nominal, testConfigurePinI2cFailure) {
    Apio16::Apio16MgrTester tester;
    tester.testConfigurePinI2cFailure();
}
TEST(Nominal, testReadPinDir) {
    Apio16::Apio16MgrTester tester;
    tester.testReadPinDir();
}
TEST(Nominal, testReadPinDirSpi) {
    Apio16::Apio16MgrTester tester;
    tester.testReadPinDirSpi();
}
TEST(Nominal, testReadPinDirI2cFailure) {
    Apio16::Apio16MgrTester tester;
    tester.testReadPinDirI2cFailure();
}
TEST(Nominal, testIn) {
    Apio16::Apio16MgrTester tester;
    tester.testIn();
}
TEST(Nominal, testInSpi) {
    Apio16::Apio16MgrTester tester;
    tester.testInSpi();
}
TEST(Nominal, testInI2cFailure) {
    Apio16::Apio16MgrTester tester;
    tester.testInI2cFailure();
}
TEST(Nominal, testInAll) {
    Apio16::Apio16MgrTester tester;
    tester.testInAll();
}
TEST(Nominal, testInAllSpi) {
    Apio16::Apio16MgrTester tester;
    tester.testInAllSpi();
}
TEST(Nominal, testInAllI2cFailure) {
    Apio16::Apio16MgrTester tester;
    tester.testInAllI2cFailure();
}
TEST(Nominal, testOut) {
    Apio16::Apio16MgrTester tester;
    tester.testOut();
}
TEST(Nominal, testOutSpi) {
    Apio16::Apio16MgrTester tester;
    tester.testOutSpi();
}
TEST(Nominal, testOutI2cFailure) {
    Apio16::Apio16MgrTester tester;
    tester.testOutI2cFailure();
}
TEST(Nominal, testOutAll) {
    Apio16::Apio16MgrTester tester;
    tester.testOutAll();
}
TEST(Nominal, testOutAllSpi) {
    Apio16::Apio16MgrTester tester;
    tester.testOutAllSpi();
}
TEST(Nominal, testOutAllI2cFailure) {
    Apio16::Apio16MgrTester tester;
    tester.testOutAllI2cFailure();
}
TEST(Nominal, testConfigureI2cFailure) {
    Apio16::Apio16MgrTester tester;
    tester.testConfigureI2cFailure();
}

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
