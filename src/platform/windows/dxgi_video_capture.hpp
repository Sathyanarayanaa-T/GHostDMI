#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "core/video_types.hpp"
#include "platform/windows/dxgi_display_selector.hpp"
#include "platform/windows/dxgi_recovery_state.hpp"

namespace ghostdmi::platform::win_cap {

/// Enumerates attached/available DXGI outputs for display selection UI.
/// Returns an empty vector on non-Windows hosts or if DXGI initialization fails.
[[nodiscard]] std::vector<DisplayDescriptor> EnumerateDxgiDisplays();

struct DxgiVideoCaptureOptions {
    std::string display_id;          // Output name/ID (empty = primary display)
    bool force_shm = false;          // Skip zero-copy D3D11 output and use CPU NV12 staging
    DxgiRecoveryConfig recovery{};   // Exponential backoff tuning (100 ms base per HLD.tex)
};

struct DxgiVideoStats {
    uint64_t zero_copy_frames = 0;
    uint64_t cpu_fallback_frames = 0;
    uint64_t dropped_frames = 0;
    uint32_t access_lost_count = 0;
    uint32_t device_removed_count = 0;
    uint32_t device_reset_count = 0;
    uint32_t reinit_count = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    bool cpu_fallback_active = false;
    std::string active_display_id;
};

/// Windows DXGI Desktop Duplication capture adapter implementing `ghostdmi::core::IVideoCapture`.
///
/// Outputs zero-copy `PixelFormat::kD3D11` frames (`D3D11FrameInfo*` with noexcept COM Release
/// deleter) or CPU NV12 staging fallback (`PixelFormat::kNv12`). Automatically recovers from
/// `DXGI_ERROR_ACCESS_LOST`, `DXGI_ERROR_DEVICE_REMOVED`, and `DXGI_ERROR_DEVICE_RESET` using
/// `DxgiRecoveryStateMachine` bounded exponential backoff.
class DxgiVideoCapture final : public core::IVideoCapture {
public:
    explicit DxgiVideoCapture(DxgiVideoCaptureOptions options = {});
    ~DxgiVideoCapture() override;

    DxgiVideoCapture(const DxgiVideoCapture&) = delete;
    DxgiVideoCapture& operator=(const DxgiVideoCapture&) = delete;

    /// Switches to CPU staging NV12 fallback (e.g., when D3D11 zero-copy encode is unavailable
    /// or rejected by `libx264`). Thread-safe.
    void SetCpuFallback(bool enabled) noexcept;

    /// Updates target display ID before `Initialize()`.
    void SetDisplayId(std::string display_id);

    /// Updates `--force-shm` mode before `Initialize()`.
    void SetForceShm(bool force_shm) noexcept;

    bool Initialize(const core::DisplayTarget& target) override;
    bool AcquireFrame(core::GpuFrame& out_frame, uint32_t timeout_ms) override;
    void ReleaseFrame(const core::GpuFrame& frame) override;
    void Stop() noexcept override;

    /// Per-frame GPU copy / staging work duration in microseconds (excluding AcquireNextFrame wait).
    [[nodiscard]] uint64_t LastCaptureWorkUs() const noexcept override {
        return last_capture_work_us_.load(std::memory_order_acquire);
    }

    [[nodiscard]] bool is_initialized() const noexcept {
        return initialized_.load(std::memory_order_acquire);
    }
    [[nodiscard]] DxgiVideoStats Stats() const;
    [[nodiscard]] std::string last_error() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;

    DxgiVideoCaptureOptions options_;
    mutable std::mutex state_mutex_;
    DxgiRecoveryStateMachine recovery_;
    DisplayDescriptor active_display_{};

    mutable std::mutex wait_mutex_;
    std::condition_variable wait_cv_;
    std::condition_variable acquire_done_cv_;
    uint32_t active_acquires_ = 0;
    bool stopping_ = false;

    mutable std::mutex error_mutex_;
    std::string last_error_;

    std::atomic<bool> initialized_{false};
    std::atomic<bool> cpu_fallback_{false};
    std::atomic<uint64_t> frame_id_counter_{0};
    std::atomic<uint64_t> zero_copy_frames_{0};
    std::atomic<uint64_t> cpu_fallback_frames_{0};
    std::atomic<uint64_t> dropped_frames_{0};
    std::atomic<uint64_t> last_capture_work_us_{0};
};

} // namespace ghostdmi::platform::win_cap
