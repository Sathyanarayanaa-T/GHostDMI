#include <gtest/gtest.h>

#include <vector>

#include "platform/windows/dxgi_recovery_state.hpp"

namespace ghostdmi::platform::win_cap {
namespace {

TEST(DxgiRecoveryStateTest, ClassifiesStandardDxgiHresults) {
    EXPECT_EQ(ClassifyDxgiHresult(kDxgiHrOk), DxgiAcquireOutcome::kFrameAcquired);
    EXPECT_EQ(ClassifyDxgiHresult(kDxgiHrWaitTimeout), DxgiAcquireOutcome::kWaitTimeout);
    EXPECT_EQ(ClassifyDxgiHresult(kDxgiHrAccessLost), DxgiAcquireOutcome::kAccessLost);
    EXPECT_EQ(ClassifyDxgiHresult(kDxgiHrDeviceRemoved), DxgiAcquireOutcome::kDeviceRemoved);
    EXPECT_EQ(ClassifyDxgiHresult(kDxgiHrDeviceReset), DxgiAcquireOutcome::kDeviceReset);
    EXPECT_EQ(ClassifyDxgiHresult(0x80004005U), DxgiAcquireOutcome::kOtherError);
}

TEST(DxgiRecoveryStateTest, WaitTimeoutIgnoredWithoutBackoff) {
    DxgiRecoveryStateMachine sm;
    for (int i = 0; i < 10; ++i) {
        const auto d = sm.OnAcquireOutcome(DxgiAcquireOutcome::kWaitTimeout,
                                           static_cast<uint64_t>(i) * 10000ULL);
        EXPECT_EQ(d.action, DxgiRecoveryAction::kNone);
        EXPECT_EQ(d.backoff_ms, 0U);
        EXPECT_FALSE(d.should_wait);
    }
    const auto snap = sm.Snapshot();
    EXPECT_EQ(snap.consecutive_failures, 0U);
    EXPECT_EQ(snap.total_reinit_attempts, 0U);
    EXPECT_EQ(snap.total_access_lost, 0U);
}

TEST(DxgiRecoveryStateTest, AccessLostExponentialBackoffAndCap) {
    DxgiRecoveryConfig cfg{};
    cfg.base_backoff_ms = 100;
    cfg.max_backoff_ms = 800;
    cfg.max_retries = 10;
    DxgiRecoveryStateMachine sm(cfg);

    const std::vector<uint64_t> expected_ms = {100, 200, 400, 800, 800, 800};
    uint64_t now_us = 1000000ULL;
    for (std::size_t i = 0; i < expected_ms.size(); ++i) {
        const auto d = sm.OnAcquireOutcome(DxgiAcquireOutcome::kAccessLost, now_us);
        EXPECT_EQ(d.action, DxgiRecoveryAction::kReinitDuplication);
        EXPECT_FALSE(d.should_wait);
        EXPECT_EQ(d.backoff_ms, expected_ms[i]);
        EXPECT_EQ(d.attempt, static_cast<uint32_t>(i + 1));
        EXPECT_EQ(d.next_retry_allowed_us, now_us + expected_ms[i] * 1000ULL);

        // Calling again inside the wait window must return should_wait=true without burning retries.
        const auto waiting = sm.OnAcquireOutcome(DxgiAcquireOutcome::kAccessLost, now_us + 1000ULL);
        EXPECT_TRUE(waiting.should_wait);
        EXPECT_EQ(waiting.attempt, d.attempt);
        EXPECT_EQ(waiting.next_retry_allowed_us, d.next_retry_allowed_us);

        now_us = d.next_retry_allowed_us;
    }

    const auto snap = sm.Snapshot();
    EXPECT_EQ(snap.consecutive_failures, expected_ms.size());
    EXPECT_EQ(snap.total_reinit_attempts, expected_ms.size());
    EXPECT_FALSE(snap.needs_device_rebuild);
    EXPECT_FALSE(snap.escalated);
}

TEST(DxgiRecoveryStateTest, DeviceRemovedAndResetTriggerFullDeviceRebuild) {
    DxgiRecoveryStateMachine sm;
    const auto d1 = sm.OnAcquireOutcome(DxgiAcquireOutcome::kDeviceRemoved, 1000ULL);
    EXPECT_EQ(d1.action, DxgiRecoveryAction::kRebuildDevice);
    EXPECT_TRUE(sm.Snapshot().needs_device_rebuild);

    // Subsequent ACCESS_LOST while device rebuild is unresolved stays escalated to rebuild.
    const auto d2 = sm.OnAcquireOutcome(DxgiAcquireOutcome::kAccessLost, d1.next_retry_allowed_us);
    EXPECT_EQ(d2.action, DxgiRecoveryAction::kRebuildDevice);
    EXPECT_EQ(sm.Snapshot().total_device_removed, 1U);
    EXPECT_EQ(sm.Snapshot().total_access_lost, 1U);

    // Successful frame clears rebuild state and backoff.
    sm.RecordFrameSuccess();
    const auto after_ok = sm.Snapshot();
    EXPECT_EQ(after_ok.consecutive_failures, 0U);
    EXPECT_EQ(after_ok.current_backoff_ms, 0U);
    EXPECT_FALSE(after_ok.needs_device_rebuild);

    const auto d3 = sm.OnAcquireOutcome(DxgiAcquireOutcome::kDeviceReset, 5000000ULL);
    EXPECT_EQ(d3.action, DxgiRecoveryAction::kRebuildDevice);
    EXPECT_EQ(d3.backoff_ms, 100U);
    EXPECT_EQ(sm.Snapshot().total_device_reset, 1U);
}

TEST(DxgiRecoveryStateTest, EscalatesFatalAfterMaxRetriesAndResetsOnSuccess) {
    DxgiRecoveryConfig cfg{};
    cfg.base_backoff_ms = 100;
    cfg.max_backoff_ms = 400;
    cfg.max_retries = 3;
    DxgiRecoveryStateMachine sm(cfg);

    uint64_t now_us = 0;
    for (uint32_t i = 0; i < 3; ++i) {
        const auto d = sm.OnAcquireOutcome(DxgiAcquireOutcome::kAccessLost, now_us);
        EXPECT_EQ(d.action, DxgiRecoveryAction::kReinitDuplication);
        EXPECT_EQ(d.attempt, i + 1);
        now_us = d.next_retry_allowed_us;
    }

    const auto fatal = sm.OnAcquireOutcome(DxgiAcquireOutcome::kAccessLost, now_us);
    EXPECT_EQ(fatal.action, DxgiRecoveryAction::kEscalateFatal);
    EXPECT_TRUE(sm.Snapshot().escalated);
    EXPECT_EQ(sm.PendingAction(), DxgiRecoveryAction::kEscalateFatal);

    // Calling again stays fatal until Reset() or RecordFrameSuccess().
    const auto fatal2 = sm.OnAcquireOutcome(DxgiAcquireOutcome::kDeviceRemoved, now_us + 1000000ULL);
    EXPECT_EQ(fatal2.action, DxgiRecoveryAction::kEscalateFatal);

    sm.RecordFrameSuccess();
    EXPECT_EQ(sm.PendingAction(), DxgiRecoveryAction::kNone);
    EXPECT_FALSE(sm.Snapshot().escalated);
    const auto recovered = sm.OnAcquireOutcome(DxgiAcquireOutcome::kAccessLost, now_us + 2000000ULL);
    EXPECT_EQ(recovered.action, DxgiRecoveryAction::kReinitDuplication);
    EXPECT_EQ(recovered.backoff_ms, 100U);
}

} // namespace
} // namespace ghostdmi::platform::win_cap
