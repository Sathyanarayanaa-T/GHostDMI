#include "platform/windows/wasapi_resampler.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ghostdmi::platform::win_cap {
namespace {

constexpr float kInvSqrt2 = 0.7071067811865475244f;

std::size_t BytesPerSample(WasapiSampleFormat fmt) noexcept {
    switch (fmt) {
    case WasapiSampleFormat::kFloat32:
        return sizeof(float);
    case WasapiSampleFormat::kInt16:
        return sizeof(int16_t);
    case WasapiSampleFormat::kInt32:
        return sizeof(int32_t);
    }
    return 0;
}

float ReadNormalizedSample(const uint8_t* ptr, WasapiSampleFormat fmt) noexcept {
    switch (fmt) {
    case WasapiSampleFormat::kFloat32: {
        float v = 0.0f;
        std::memcpy(&v, ptr, sizeof(float));
        if (!std::isfinite(v)) {
            return 0.0f;
        }
        return std::clamp(v, -1.0f, 1.0f);
    }
    case WasapiSampleFormat::kInt16: {
        int16_t v = 0;
        std::memcpy(&v, ptr, sizeof(int16_t));
        return static_cast<float>(v) / 32768.0f;
    }
    case WasapiSampleFormat::kInt32: {
        int32_t v = 0;
        std::memcpy(&v, ptr, sizeof(int32_t));
        return static_cast<float>(static_cast<double>(v) / 2147483648.0);
    }
    }
    return 0.0f;
}

int16_t FloatToInt16(float sample) noexcept {
    if (!std::isfinite(sample)) {
        return 0;
    }
    const float clamped = std::clamp(sample, -1.0f, 1.0f);
    const long rounded = std::lround(static_cast<double>(clamped) * 32767.0);
    return static_cast<int16_t>(std::clamp(rounded, -32768L, 32767L));
}

void DownmixToStereo(const uint8_t* frame_ptr,
                     uint16_t channels,
                     WasapiSampleFormat fmt,
                     float& out_l,
                     float& out_r) noexcept {
    const std::size_t bps = BytesPerSample(fmt);
    auto ch = [&](uint16_t idx) noexcept -> float {
        return ReadNormalizedSample(frame_ptr + static_cast<std::size_t>(idx) * bps, fmt);
    };

    if (channels == 1U) {
        const float mono = ch(0);
        out_l = mono;
        out_r = mono;
        return;
    }
    if (channels == 2U) {
        out_l = ch(0);
        out_r = ch(1);
        return;
    }

    float l = ch(0);
    float r = ch(1);
    if (channels == 3U) {
        const float c = ch(2) * kInvSqrt2;
        l += c;
        r += c;
    } else if (channels == 4U) {
        // Quad: FL, FR, BL, BR
        l += ch(2) * kInvSqrt2;
        r += ch(3) * kInvSqrt2;
    } else if (channels == 5U) {
        // 5.0: FL, FR, FC, BL, BR
        const float c = ch(2) * kInvSqrt2;
        l += c + ch(3) * kInvSqrt2;
        r += c + ch(4) * kInvSqrt2;
    } else if (channels == 6U) {
        // 5.1: FL, FR, FC, LFE (skip), BL, BR
        const float c = ch(2) * kInvSqrt2;
        l += c + ch(4) * kInvSqrt2;
        r += c + ch(5) * kInvSqrt2;
    } else if (channels >= 8U) {
        // 7.1 (+ any extra): FL, FR, FC, LFE (skip), BL, BR, SL, SR
        const float c = ch(2) * kInvSqrt2;
        l += c + ch(4) * kInvSqrt2 + ch(6) * kInvSqrt2;
        r += c + ch(5) * kInvSqrt2 + ch(7) * kInvSqrt2;
        for (uint16_t i = 8U; i < channels; ++i) {
            const float extra = ch(i) * 0.5f;
            if ((i % 2U) == 0U) {
                l += extra;
            } else {
                r += extra;
            }
        }
    } else {
        // 7 channels: FL, FR, FC, LFE (skip), BL, BR, BC
        const float c = ch(2) * kInvSqrt2;
        const float bc = ch(6) * 0.5f;
        l += c + ch(4) * kInvSqrt2 + bc;
        r += c + ch(5) * kInvSqrt2 + bc;
    }

    out_l = std::clamp(l, -1.0f, 1.0f);
    out_r = std::clamp(r, -1.0f, 1.0f);
}

} // namespace

bool WasapiResampler::Configure(const WasapiResamplerConfig& config) {
    configured_ = false;
    Reset();

    if (config.input.sample_rate == 0U || config.input.channels == 0U ||
        config.output_sample_rate == 0U || config.output_channels != 2U ||
        config.output_frame_samples == 0U) {
        return false;
    }
    if (BytesPerSample(config.input.sample_format) == 0U) {
        return false;
    }

    config_ = config;
    passthrough_ = (config_.input.sample_rate == config_.output_sample_rate) &&
                   (config_.input.channels == config_.output_channels) &&
                   (config_.input.sample_format == WasapiSampleFormat::kInt16);
    step_ = static_cast<double>(config_.input.sample_rate) /
            static_cast<double>(config_.output_sample_rate);
    pending_pcm_.reserve(static_cast<std::size_t>(config_.output_frame_samples) *
                         static_cast<std::size_t>(config_.output_channels) * 2U);
    configured_ = true;
    return true;
}

void WasapiResampler::Reset() noexcept {
    has_anchor_pts_ = false;
    anchor_pts_us_ = 0;
    emitted_frames_ = 0;
    emitted_samples_ = 0;
    have_history_ = false;
    prev_l_ = 0.0f;
    prev_r_ = 0.0f;
    frac_ = 0.0;
    pending_pcm_.clear();
}

std::size_t WasapiResampler::BytesPerInputFrame() const noexcept {
    return BytesPerSample(config_.input.sample_format) *
           static_cast<std::size_t>(config_.input.channels);
}

void WasapiResampler::FlushFrameIfReady(std::vector<core::AudioFrame>& out_frames) {
    const std::size_t frame_ints =
        static_cast<std::size_t>(config_.output_frame_samples) *
        static_cast<std::size_t>(config_.output_channels);
    if (pending_pcm_.size() < frame_ints) {
        return;
    }

    core::AudioFrame frame;
    frame.sample_rate = config_.output_sample_rate;
    frame.channels = config_.output_channels;
    frame.num_samples = config_.output_frame_samples;
    frame.pts_us = anchor_pts_us_ +
                   (emitted_samples_ * 1000000ULL) /
                       static_cast<uint64_t>(config_.output_sample_rate);
    frame.pcm_s16.assign(pending_pcm_.begin(),
                         pending_pcm_.begin() + static_cast<std::ptrdiff_t>(frame_ints));
    pending_pcm_.erase(pending_pcm_.begin(),
                       pending_pcm_.begin() + static_cast<std::ptrdiff_t>(frame_ints));

    emitted_samples_ += config_.output_frame_samples;
    ++emitted_frames_;
    out_frames.push_back(std::move(frame));
}

void WasapiResampler::AppendOutputSample(int16_t left,
                                         int16_t right,
                                         std::vector<core::AudioFrame>& out_frames) {
    pending_pcm_.push_back(left);
    pending_pcm_.push_back(right);
    FlushFrameIfReady(out_frames);
}

void WasapiResampler::AppendOutputFloat(float left,
                                        float right,
                                        std::vector<core::AudioFrame>& out_frames) {
    AppendOutputSample(FloatToInt16(left), FloatToInt16(right), out_frames);
}

std::size_t WasapiResampler::PushInterleaved(const uint8_t* data,
                                             std::size_t num_frames,
                                             bool silent,
                                             uint64_t packet_pts_us,
                                             std::vector<core::AudioFrame>& out_frames) {
    if (!configured_ || num_frames == 0U) {
        return 0U;
    }
    if (!silent && data == nullptr) {
        return 0U;
    }
    if (!has_anchor_pts_) {
        anchor_pts_us_ = packet_pts_us;
        has_anchor_pts_ = true;
    }

    const std::size_t before_count = out_frames.size();
    const std::size_t frame_bytes = BytesPerInputFrame();
    const bool same_rate = (config_.input.sample_rate == config_.output_sample_rate);

    if (passthrough_) {
        if (silent) {
            for (std::size_t i = 0; i < num_frames; ++i) {
                AppendOutputSample(0, 0, out_frames);
            }
        } else {
            for (std::size_t i = 0; i < num_frames; ++i) {
                int16_t l = 0;
                int16_t r = 0;
                std::memcpy(&l, data + i * 4U, sizeof(int16_t));
                std::memcpy(&r, data + i * 4U + sizeof(int16_t), sizeof(int16_t));
                AppendOutputSample(l, r, out_frames);
            }
        }
        return out_frames.size() - before_count;
    }

    for (std::size_t i = 0; i < num_frames; ++i) {
        float cur_l = 0.0f;
        float cur_r = 0.0f;
        if (!silent) {
            DownmixToStereo(data + i * frame_bytes,
                            config_.input.channels,
                            config_.input.sample_format,
                            cur_l,
                            cur_r);
        }

        if (same_rate) {
            AppendOutputFloat(cur_l, cur_r, out_frames);
            continue;
        }

        if (!have_history_) {
            prev_l_ = cur_l;
            prev_r_ = cur_r;
            have_history_ = true;
            AppendOutputFloat(cur_l, cur_r, out_frames);
            frac_ = step_;
            continue;
        }

        while (frac_ < 1.0) {
            const float f = static_cast<float>(frac_);
            const float out_l = prev_l_ + (cur_l - prev_l_) * f;
            const float out_r = prev_r_ + (cur_r - prev_r_) * f;
            AppendOutputFloat(out_l, out_r, out_frames);
            frac_ += step_;
        }
        frac_ -= 1.0;
        prev_l_ = cur_l;
        prev_r_ = cur_r;
    }

    return out_frames.size() - before_count;
}

} // namespace ghostdmi::platform::win_cap
