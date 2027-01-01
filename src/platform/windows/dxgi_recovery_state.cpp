#include "platform/windows/dxgi_recovery_state.hpp"

#include <algorithm>

namespace ghostdmi::platform::win_cap {

DxgiAcquireOutcome ClassifyDxgiHresult(uint32_t hr) noexcept {
    switch (hr) {
    case kDxgiHrOk:
        return DxgiAcquireOutcome::kFrameAcquired;
    case kDxgiHrWaitTimeout:
        return DxgiAcquireOutcome::kWaitTimeout;
    case kDxgiHrAccessLost:
        return DxgiAcquireOutcome::kAccessLost;
    case kDxgiHrDeviceRemoved:
        return DxgiAcquireOutcome::kDeviceRemoved;
    case kDxgiHrDeviceReset:
        return DxgiAcquireOutcome::kDeviceReset;
    default:
        return DxgiAcquireOutcome::kOtherError;
    }
}

std::string_view DxgiAcquireOutcomeName(DxgiAcquireOutcome outcome) noexcept {
    switch (outcome) {
    case DxgiAcquireOutcome::kFrameAcquired:
        return "frame_acquired";
    case DxgiAcquireOutcome::kWaitTimeout:
        return "wait_timeout";
    case DxgiAcquireOutcome::kAccessLost:
        return "access_lost";
    case DxgiAcquireOutcome::kDeviceRemoved:
        return "device_removed";
    case DxgiAcquireOutcome::kDeviceReset:
        return "device_reset";
    case DxgiAcquireOutcome::kOtherError:
        return "other_error";
    }
    return "unknown";
}

std::string_view DxgiRecoveryActionName(DxgiRecoveryAction action) noexcept {
    switch (action) {
    case DxgiRecoveryAction::kNone:
        return "none";
    case DxgiRecoveryAction::kReinitDuplication:
        return "reinit_duplication";
    case DxgiRecoveryAction::kRebuildDevice:
        return "rebuild_device";
    case DxgiRecoveryAction::kEscalateFatal:
        return "escalate_fatal";
    }
    return "unknown";
}

DxgiRecoveryStateMachine::DxgiRecoveryStateMachine(DxgiRecoveryConfig config) noexcept
    : config_(config) {
    if (config_.base_backoff_ms == 0U) {
        config_.base_backoff_ms = 1U;
    }
    if (config_.max_backoff_ms < config_.base_backoff_ms) {
        config_.max_backoff_ms = config_.base_backoff_ms;
    }
}

void DxgiRecoveryStateMachine::Reset() noexcept {
    consecutive_failures_ = 0;
    total_access_lost_ = 0;
    total_device_removed_ = 0;
    total_device_reset_ = 0;
    total_reinit_attempts_ = 0;
    current_backoff_ms_ = 0;
    next_retry_allowed_us_ = 0;
    needs_device_rebuild_ = false;
    escalated_ = false;
}

void DxgiRecoveryStateMachine::RecordFrameSuccess() noexcept {
    consecutive_failures_ = 0;
    current_backoff_ms_ = 0;
    next_retry_allowed_us_ = 0;
    needs_device_rebuild_ = false;
    escalated_ = false;
}

uint64_t DxgiRecoveryStateMachine::ComputeBackoffMs(uint32_t failure_index) const noexcept {
    uint64_t backoff = static_cast<uint64_t>(config_.base_backoff_ms);
    const uint64_t cap = static_cast<uint64_t>(config_.max_backoff_ms);
    for (uint32_t i = 0; i < failure_index && backoff < cap; ++i) {
        if (backoff > cap / 2ULL) {
            return cap;
        }
        backoff *= 2ULL;
    }
    return std::min<uint64_t>(backoff, cap);
}

DxgiRecoveryAction DxgiRecoveryStateMachine::PendingAction() const noexcept {
    if (escalated_) {
        return DxgiRecoveryAction::kEscalateFatal;
    }
    if (consecutive_failures_ == 0U && !needs_device_rebuild_) {
        return DxgiRecoveryAction::kNone;
    }
    return needs_device_rebuild_ ? DxgiRecoveryAction::kRebuildDevice
                                 : DxgiRecoveryAction::kReinitDuplication;
}

DxgiRecoveryDecision DxgiRecoveryStateMachine::OnAcquireOutcome(DxgiAcquireOutcome outcome,
                                                                uint64_t now_us) noexcept {
    DxgiRecoveryDecision decision{};
    if (outcome == DxgiAcquireOutcome::kFrameAcquired) {
        RecordFrameSuccess();
        return decision;
    }
    if (outcome == DxgiAcquireOutcome::kWaitTimeout) {
        return decision;
    }

    if (outcome == DxgiAcquireOutcome::kAccessLost) {
        ++total_access_lost_;
    } else if (outcome == DxgiAcquireOutcome::kDeviceRemoved) {
        ++total_device_removed_;
        needs_device_rebuild_ = true;
    } else if (outcome == DxgiAcquireOutcome::kDeviceReset) {
        ++total_device_reset_;
        needs_device_rebuild_ = true;
    }

    const DxgiRecoveryAction recovery_action =
        needs_device_rebuild_ ? DxgiRecoveryAction::kRebuildDevice
                              : DxgiRecoveryAction::kReinitDuplication;

    if (escalated_) {
        decision.action = DxgiRecoveryAction::kEscalateFatal;
        decision.backoff_ms = current_backoff_ms_;
        decision.next_retry_allowed_us = next_retry_allowed_us_;
        decision.attempt = consecutive_failures_;
        decision.should_wait = false;
        return decision;
    }

    if (now_us < next_retry_allowed_us_) {
        decision.action = recovery_action;
        decision.backoff_ms = current_backoff_ms_;
        decision.next_retry_allowed_us = next_retry_allowed_us_;
        decision.attempt = consecutive_failures_;
        decision.should_wait = true;
        return decision;
    }

    if (config_.max_retries > 0U && consecutive_failures_ >= config_.max_retries) {
        escalated_ = true;
        decision.action = DxgiRecoveryAction::kEscalateFatal;
        decision.backoff_ms = current_backoff_ms_;
        decision.next_retry_allowed_us = next_retry_allowed_us_;
        decision.attempt = consecutive_failures_;
        decision.should_wait = false;
        return decision;
    }

    const uint64_t backoff_ms = ComputeBackoffMs(consecutive_failures_);
    ++consecutive_failures_;
    ++total_reinit_attempts_;
    current_backoff_ms_ = backoff_ms;
    next_retry_allowed_us_ = now_us + backoff_ms * 1000ULL;

    decision.action = recovery_action;
    decision.backoff_ms = backoff_ms;
    decision.next_retry_allowed_us = next_retry_allowed_us_;
    decision.attempt = consecutive_failures_;
    decision.should_wait = false;
    return decision;
}

DxgiRecoverySnapshot DxgiRecoveryStateMachine::Snapshot() const noexcept {
    return DxgiRecoverySnapshot{
        .consecutive_failures = consecutive_failures_,
        .total_access_lost = total_access_lost_,
        .total_device_removed = total_device_removed_,
        .total_device_reset = total_device_reset_,
        .total_reinit_attempts = total_reinit_attempts_,
        .current_backoff_ms = current_backoff_ms_,
        .next_retry_allowed_us = next_retry_allowed_us_,
        .needs_device_rebuild = needs_device_rebuild_,
        .escalated = escalated_,
    };
}

} // namespace ghostdmi::platform::win_cap
