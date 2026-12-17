// ======================================================================
// \title  KissCamV2MgrTestMain.cpp
// \author lestarch-autobot
// \brief  cpp file for KissCamV2Mgr component test main function
// ======================================================================

#include "KissCamV2MgrTester.hpp"

#define KISSCAMV2_TEST(name)                \
    TEST(KissCamV2Mgr, name) {              \
        KissCam::KissCamV2MgrTester tester; \
        tester.name();                      \
    }

KISSCAMV2_TEST(testSetupNominal)
KISSCAMV2_TEST(testSetupFailsEachStep)
KISSCAMV2_TEST(testSetupReentrant)
KISSCAMV2_TEST(testNoFramesBeforeSetup)
KISSCAMV2_TEST(testNoCaptureWhenNotSetup)
KISSCAMV2_TEST(testSleepAndPingNotSetup)
KISSCAMV2_TEST(testBusyRejection)
KISSCAMV2_TEST(testParameterPushIdleOnly)
KISSCAMV2_TEST(testParameterPushFailure)
KISSCAMV2_TEST(testExposureReadbackMismatch)
KISSCAMV2_TEST(testCaptureReportsExposure)
KISSCAMV2_TEST(testCommandFrameBytes)
KISSCAMV2_TEST(testChannelsFromReplies)
KISSCAMV2_TEST(testOutcomeEventPerCommand)
KISSCAMV2_TEST(testDownloadFullAndPreview)
KISSCAMV2_TEST(testDownloadHdFourSlots)
KISSCAMV2_TEST(testDownloadPriority)
KISSCAMV2_TEST(testDownloadLineRetryAndFail)
KISSCAMV2_TEST(testDownloadFailedSendAndProductFull)
KISSCAMV2_TEST(testDownloadAbortCommanded)
KISSCAMV2_TEST(testReplyTimeoutTicks)
KISSCAMV2_TEST(testCameraErrorReply)
KISSCAMV2_TEST(testMalformedAndStrayFrames)
KISSCAMV2_TEST(testPowerOnBanner)
KISSCAMV2_TEST(testSplitAndCrPayloadReply)
KISSCAMV2_TEST(testModeMismatch)
KISSCAMV2_TEST(testReadRegister)
KISSCAMV2_TEST(testModeChangeRepushesExposure)
KISSCAMV2_TEST(testSendAndAllocationFailure)
KISSCAMV2_TEST(testQueueFullHooks)
KISSCAMV2_TEST(testPeriodicChannelWrite)
KISSCAMV2_TEST(testExposureRangeCheck)
KISSCAMV2_TEST(testRunPortSingleQueuedTick)
KISSCAMV2_TEST(testHealthPingAndDrvConnected)

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
