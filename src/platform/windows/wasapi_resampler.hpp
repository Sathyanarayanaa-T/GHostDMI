#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/audio_types.hpp"

namespace ghostdmi::platform::win_cap {

enum class WasapiSampleFormat : uint8_t {
    kFloat32 = 0,
    kInt16 = 1,
    kInt32 = 2,
};

struct WasapiInputFormat {
    uint32_t sample_rate = 48000;
    uint16_t channels = 2;
    WasapiSampleFormat sample_format = WasapiSampleFormat::kFloat32;
};

struct WasapiResamplerConfig {
    WasapiInputFormat input{};
    uint32_t output_sample_rate = 48000;
    uint16_t output_channels = 2;
    uint32_t output_frame_samples = 480; // 10 ms @ 48 kHz
};

/// Pure, OS-header-free WASAPI audio converter, downmixer, resampler, and packetizer.
///
/// - Converts IEEE float32, signed int16, or signed int32 interleaved PCM to stereo int16.
/// - Downmixes mono, stereo, quad, 5.0/5.1, and 7.1+ layouts cleanly to stereo with clamping.
/// - Uses zero-drift double-precision linear resampling for arbitrary sample-rate conversion
///   (explicitly supporting 44.1 kHz -> 48 kHz and 96 kHz -> 48 kHz).
/// - Uses exact bit-preserving pass-through when input is native 48 kHz stereo int16.
/// - Buffers output into fixed-size `output_frame_samples` (480) `AudioFrame` blocks with
///   sample-accurate monotonic `pts_us`.
class WasapiResampler {
public:
    WasapiResampler() = default;

    [[nodiscard]] bool Configure(const WasapiResamplerConfig& config);
    void Reset() noexcept;

    /// Converts and resamples `num_frames` interleaved input frames and appends any newly
    /// completed `AudioFrame` blocks (exact `output_frame_samples` each) to `out_frames`.
    /// When `silent == true`, `data` may be null and zeros are synthesized cleanly.
    /// Returns the number of complete `AudioFrame` blocks appended to `out_frames`.
    std::size_t PushInterleaved(const uint8_t* data,
                                std::size_t num_frames,
                                bool silent,
                                uint64_t packet_pts_us,
                                std::vector<core::AudioFrame>& out_frames);

    [[nodiscard]] bool is_configured() const noexcept { return configured_; }
    [[nodiscard]] bool is_passthrough() const noexcept { return passthrough_; }
    [[nodiscard]] const WasapiResamplerConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::size_t BytesPerInputFrame() const noexcept;
    [[nodiscard]] uint64_t emitted_frames_count() const noexcept { return emitted_frames_; }
    [[nodiscard]] uint64_t emitted_samples_count() const noexcept { return emitted_samples_; }
    [[nodiscard]] std::size_t pending_output_samples() const noexcept {
        return pending_pcm_.size() / static_cast<std::size_t>(config_.output_channels > 0
                                                                  ? config_.output_channels
                                                                  : 1U);
    }

private:
    void AppendOutputSample(int16_t left, int16_t right, std::vector<core::AudioFrame>& out_frames);
    void AppendOutputFloat(float left, float right, std::vector<core::AudioFrame>& out_frames);
    void FlushFrameIfReady(std::vector<core::AudioFrame>& out_frames);

    WasapiResamplerConfig config_{};
    bool configured_ = false;
    bool passthrough_ = false;

    bool has_anchor_pts_ = false;
    uint64_t anchor_pts_us_ = 0;
    uint64_t emitted_frames_ = 0;
    uint64_t emitted_samples_ = 0;

    bool have_history_ = false;
    float prev_l_ = 0.0f;
    float prev_r_ = 0.0f;
    double step_ = 1.0;
    double frac_ = 0.0;

    std::vector<int16_t> pending_pcm_;
};

} // namespace ghostdmi::platform::win_cap
