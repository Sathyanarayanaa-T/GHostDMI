#pragma once

#include <cstdint>
#include <string_view>

namespace ghostdmi::platform::win_cap {

/// Standard DXGI HRESULT numeric constants (no Win32 headers required).
inline constexpr uint32_t kDxgiHrOk = 0x00000000U;
inline constexpr uint32_t kDxgiHrWaitTimeout = 0x887A0027U;
inline constexpr uint32_t kDxgiHrAccessLost = 0x887A0026U;
inline constexpr uint32_t kDxgiHrDeviceRemoved = 0x887A0005U;
inline constexpr uint32_t kDxgiHrDeviceReset = 0x887A0007U;

enum class DxgiAcquireOutcome : uint8_t {
    kFrameAcquired = 0,
    kWaitTimeout,
    kAccessLost,
    kDeviceRemoved,
    kDeviceReset,
    kOtherError,
};

enum class DxgiRecoveryAction : uint8_t {
    kNone = 0,
    kReinitDuplication,
    kRebuildDevice,
    kEscalateFatal,
};

[[nodiscard]] DxgiAcquireOutcome ClassifyDxgiHresult(uint32_t hr) noexcept;
[[nodiscard]] std::string_view DxgiAcquireOutcomeName(DxgiAcquireOutcome outcome) noexcept;
[[nodiscard]] std::string_view DxgiRecoveryActionName(DxgiRecoveryAction action) noexcept;

struct DxgiRecoveryConfig {
    uint32_t base_backoff_ms = 100; // HLD.tex: 100 ms base exponential backoff
    uint32_t max_backoff_ms = 3200; // Bounded cap (100 -> 200 -> 400 -> 800 -> 1600 -> 3200)
    uint32_t max_retries = 10;      // 0 = unlimited retries
};

struct DxgiRecoveryDecision {
    DxgiRecoveryAction action = DxgiRecoveryAction::kNone;
    uint64_t backoff_ms = 0;
    uint64_t next_retry_allowed_us = 0;
    uint32_t attempt = 0;
    bool should_wait = false;
};

struct DxgiRecoverySnapshot {
    uint32_t consecutive_failures = 0;
    uint32_t total_access_lost = 0;
    uint32_t total_device_removed = 0;
    uint32_t total_device_reset = 0;
    uint32_t total_reinit_attempts = 0;
    uint64_t current_backoff_ms = 0;
    uint64_t next_retry_allowed_us = 0;
    bool needs_device_rebuild = false;
    bool escalated = false;
};

/// Deterministic, OS-header-free recovery state machine for DXGI Desktop Duplication errors.
///
/// - `kWaitTimeout` is normal idle behavior and never triggers backoff or retry counts.
/// - `kAccessLost` schedules duplication re-initialization (`kReinitDuplication`).
/// - `kDeviceRemoved` / `kDeviceReset` escalates recovery to full D3D11 device rebuild
///   (`kRebuildDevice`) until a frame succeeds.
/// - Exponential backoff starts at `base_backoff_ms` (default 100 ms) and caps at
///   `max_backoff_ms`.
/// - Exceeding `max_retries` (when > 0) returns `kEscalateFatal`.
class DxgiRecoveryStateMachine {
public:
    explicit DxgiRecoveryStateMachine(DxgiRecoveryConfig config = {}) noexcept;

    void Reset() noexcept;
    void RecordFrameSuccess() noexcept;

    [[nodiscard]] DxgiRecoveryDecision OnAcquireOutcome(DxgiAcquireOutcome outcome,
                                                        uint64_t now_us) noexcept;

    [[nodiscard]] bool CanAttemptRecovery(uint64_t now_us) const noexcept {
        return now_us >= next_retry_allowed_us_;
    }

    [[nodiscard]] DxgiRecoveryAction PendingAction() const noexcept;
    [[nodiscard]] DxgiRecoverySnapshot Snapshot() const noexcept;
    [[nodiscard]] const DxgiRecoveryConfig& config() const noexcept { return config_; }

private:
    [[nodiscard]] uint64_t ComputeBackoffMs(uint32_t failure_index) const noexcept;

    DxgiRecoveryConfig config_{};
    uint32_t consecutive_failures_ = 0;
    uint32_t total_access_lost_ = 0;
    uint32_t total_device_removed_ = 0;
    uint32_t total_device_reset_ = 0;
    uint32_t total_reinit_attempts_ = 0;
    uint64_t current_backoff_ms_ = 0;
    uint64_t next_retry_allowed_us_ = 0;
    bool needs_device_rebuild_ = false;
    bool escalated_ = false;
};

} // namespace ghostdmi::platform::win_cap
