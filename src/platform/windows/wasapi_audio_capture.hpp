#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "core/audio_types.hpp"

namespace ghostdmi::platform::win_cap {

struct WasapiAudioCaptureOptions {
    std::string target_device; // Optional endpoint ID or friendly name (empty = default render)
};

struct WasapiAudioStats {
    uint64_t frames_captured = 0;
    uint64_t frames_dropped = 0;
    uint64_t silent_packets = 0;
    uint32_t device_sample_rate = 0;
    uint16_t device_channels = 0;
    bool resampler_active = false;
    std::string active_device_name;
};

/// Event-driven Windows WASAPI loopback audio capture adapter implementing `ghostdmi::core::IAudioCapture`.
///
/// Captures desktop render audio (`AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK`)
/// on a dedicated MTA COM thread, handles `AUDCLNT_BUFFERFLAGS_SILENT`, and feeds packets through
/// `WasapiResampler` to emit steady 48 kHz stereo 480-sample `AudioFrame` blocks with sample-accurate
/// monotonic `pts_us`.
class WasapiAudioCapture final : public core::IAudioCapture {
public:
    static constexpr std::size_t kMaxPendingAudioFrames = 16;

    explicit WasapiAudioCapture(WasapiAudioCaptureOptions options = {});
    ~WasapiAudioCapture() override;

    WasapiAudioCapture(const WasapiAudioCapture&) = delete;
    WasapiAudioCapture& operator=(const WasapiAudioCapture&) = delete;

    void SetTargetDevice(std::string target_device);

    bool Initialize(const core::AudioFormat& format) override;
    bool AcquireFrame(core::AudioFrame& out_frame, uint32_t timeout_ms) override;
    void Stop() noexcept override;

    [[nodiscard]] bool is_initialized() const noexcept {
        return initialized_.load(std::memory_order_acquire);
    }
    [[nodiscard]] WasapiAudioStats Stats() const;
    [[nodiscard]] std::string last_error() const;

private:
    void CaptureThreadMain(std::stop_token st, core::AudioFormat target_format);
    void SetError(std::string message);

    struct Impl;
    std::unique_ptr<Impl> impl_;

    WasapiAudioCaptureOptions options_;
    core::AudioFormat format_{};

    mutable std::mutex queue_mutex_;
    std::condition_variable queue_cv_;
    std::deque<core::AudioFrame> queue_;
    bool stopping_ = false;

    mutable std::mutex meta_mutex_;
    std::string active_device_name_;
    uint32_t device_sample_rate_ = 0;
    uint16_t device_channels_ = 0;
    bool resampler_active_ = false;

    mutable std::mutex error_mutex_;
    std::string last_error_;

    std::atomic<bool> initialized_{false};
    std::atomic<bool> startup_done_{false};
    std::atomic<bool> startup_ok_{false};
    std::atomic<uint64_t> frames_captured_{0};
    std::atomic<uint64_t> frames_dropped_{0};
    std::atomic<uint64_t> silent_packets_{0};

    std::mutex startup_mutex_;
    std::condition_variable startup_cv_;
    std::jthread capture_thread_;
};

} // namespace ghostdmi::platform::win_cap
