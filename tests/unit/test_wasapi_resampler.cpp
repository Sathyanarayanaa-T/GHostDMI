#include <gtest/gtest.h>

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

#include "platform/windows/wasapi_resampler.hpp"

namespace ghostdmi::platform::win_cap {
namespace {

constexpr double kPi = 3.14159265358979323846;

double MeasureMagnitudeAtHz(const std::vector<int16_t>& stereo_pcm,
                          uint32_t sample_rate,
                          double freq_hz,
                          std::size_t channel) {
    const std::size_t num_frames = stereo_pcm.size() / 2U;
    double re = 0.0;
    double im = 0.0;
    for (std::size_t i = 0; i < num_frames; ++i) {
        const double x = static_cast<double>(stereo_pcm[i * 2U + channel]) / 32767.0;
        const double angle = 2.0 * kPi * freq_hz * static_cast<double>(i) /
                             static_cast<double>(sample_rate);
        re += x * std::cos(angle);
        im -= x * std::sin(angle);
    }
    return 2.0 * std::hypot(re, im) / static_cast<double>(num_frames);
}

std::vector<int16_t> FlattenFrames(const std::vector<core::AudioFrame>& frames) {
    std::vector<int16_t> out;
    for (const auto& f : frames) {
        out.insert(out.end(), f.pcm_s16.begin(), f.pcm_s16.end());
    }
    return out;
}

std::vector<uint8_t> MakeSineFloat32Stereo(uint32_t sample_rate,
                                           std::size_t num_frames,
                                           double freq_hz,
                                           float amplitude = 0.5f) {
    std::vector<uint8_t> bytes(num_frames * 2U * sizeof(float));
    for (std::size_t i = 0; i < num_frames; ++i) {
        const float s = amplitude *
                        static_cast<float>(std::sin(2.0 * kPi * freq_hz * static_cast<double>(i) /
                                                    static_cast<double>(sample_rate)));
        std::memcpy(bytes.data() + (i * 2U + 0U) * sizeof(float), &s, sizeof(float));
        std::memcpy(bytes.data() + (i * 2U + 1U) * sizeof(float), &s, sizeof(float));
    }
    return bytes;
}

TEST(WasapiResamplerTest, RejectsInvalidConfiguration) {
    WasapiResampler r;
    WasapiResamplerConfig cfg{};
    cfg.input.sample_rate = 0;
    EXPECT_FALSE(r.Configure(cfg));

    cfg = {};
    cfg.output_channels = 1;
    EXPECT_FALSE(r.Configure(cfg));

    cfg = {};
    cfg.input.channels = 0;
    EXPECT_FALSE(r.Configure(cfg));
}

TEST(WasapiResamplerTest, Native48kInt16PassthroughIsBitExactAndSampleAccurate) {
    WasapiResampler r;
    WasapiResamplerConfig cfg{};
    cfg.input.sample_rate = 48000;
    cfg.input.channels = 2;
    cfg.input.sample_format = WasapiSampleFormat::kInt16;
    ASSERT_TRUE(r.Configure(cfg));
    EXPECT_TRUE(r.is_passthrough());

    std::vector<int16_t> input(960 * 2);
    for (std::size_t i = 0; i < input.size(); ++i) {
        input[i] = static_cast<int16_t>((static_cast<int>(i) * 37) % 30000 - 15000);
    }

    std::vector<core::AudioFrame> out;
    const std::size_t emitted = r.PushInterleaved(reinterpret_cast<const uint8_t*>(input.data()),
                                                  960,
                                                  false,
                                                  1000000ULL,
                                                  out);
    EXPECT_EQ(emitted, 2U);
    ASSERT_EQ(out.size(), 2U);
    EXPECT_EQ(out[0].num_samples, 480U);
    EXPECT_EQ(out[1].num_samples, 480U);
    EXPECT_EQ(out[0].sample_rate, 48000U);
    EXPECT_EQ(out[0].channels, 2U);
    EXPECT_EQ(out[0].pts_us, 1000000ULL);
    EXPECT_EQ(out[1].pts_us, 1010000ULL);
    EXPECT_EQ(FlattenFrames(out), input);
}

TEST(WasapiResamplerTest, Resamples44100To48000Preserving440HzAndZeroDrift) {
    WasapiResampler r;
    WasapiResamplerConfig cfg{};
    cfg.input.sample_rate = 44100;
    cfg.input.channels = 2;
    cfg.input.sample_format = WasapiSampleFormat::kFloat32;
    ASSERT_TRUE(r.Configure(cfg));
    EXPECT_FALSE(r.is_passthrough());

    // Push 1.0 second of 440 Hz sine wave in uneven chunks (e.g., 441 frames each).
    const std::size_t total_in = 44100;
    const auto bytes = MakeSineFloat32Stereo(44100, total_in, 440.0, 0.5f);
    std::vector<core::AudioFrame> out;
    const std::size_t frame_bytes = r.BytesPerInputFrame();
    for (std::size_t offset = 0; offset < total_in; offset += 441) {
        const std::size_t chunk = std::min<std::size_t>(441, total_in - offset);
        r.PushInterleaved(bytes.data() + offset * frame_bytes,
                          chunk,
                          false,
                          500000ULL + (offset * 1000000ULL) / 44100ULL,
                          out);
    }

    // 1.0 second at 48 kHz = 100 blocks of 480 samples (allow +-1 pending block at stream end).
    EXPECT_GE(out.size(), 99U);
    EXPECT_LE(out.size(), 100U);
    for (std::size_t i = 0; i < out.size(); ++i) {
        EXPECT_EQ(out[i].num_samples, 480U);
        EXPECT_EQ(out[i].pts_us, 500000ULL + static_cast<uint64_t>(i) * 10000ULL);
    }

    const auto pcm = FlattenFrames(out);
    const double mag_440 = MeasureMagnitudeAtHz(pcm, 48000, 440.0, 0);
    const double mag_300 = MeasureMagnitudeAtHz(pcm, 48000, 300.0, 0);
    const double mag_600 = MeasureMagnitudeAtHz(pcm, 48000, 600.0, 0);
    EXPECT_NEAR(mag_440, 0.5, 0.02);
    EXPECT_LT(mag_300, 0.01);
    EXPECT_LT(mag_600, 0.01);
}

TEST(WasapiResamplerTest, Resamples96000To48000Preserving440HzAndTiming) {
    WasapiResampler r;
    WasapiResamplerConfig cfg{};
    cfg.input.sample_rate = 96000;
    cfg.input.channels = 2;
    cfg.input.sample_format = WasapiSampleFormat::kFloat32;
    ASSERT_TRUE(r.Configure(cfg));

    const std::size_t total_in = 96000;
    const auto bytes = MakeSineFloat32Stereo(96000, total_in, 440.0, 0.6f);
    std::vector<core::AudioFrame> out;
    const std::size_t frame_bytes = r.BytesPerInputFrame();
    for (std::size_t offset = 0; offset < total_in; offset += 960) {
        r.PushInterleaved(bytes.data() + offset * frame_bytes,
                          960,
                          false,
                          200000ULL + (offset * 1000000ULL) / 96000ULL,
                          out);
    }

    EXPECT_EQ(out.size(), 100U);
    EXPECT_EQ(out.front().pts_us, 200000ULL);
    EXPECT_EQ(out.back().pts_us, 200000ULL + 99ULL * 10000ULL);

    const auto pcm = FlattenFrames(out);
    const double mag_440 = MeasureMagnitudeAtHz(pcm, 48000, 440.0, 1);
    const double mag_880 = MeasureMagnitudeAtHz(pcm, 48000, 880.0, 1);
    EXPECT_NEAR(mag_440, 0.6, 0.02);
    EXPECT_LT(mag_880, 0.01);
}

TEST(WasapiResamplerTest, ClampsFloatAndConvertsInt32WithoutOverflow) {
    WasapiResampler r;
    WasapiResamplerConfig cfg{};
    cfg.input.sample_rate = 48000;
    cfg.input.channels = 2;
    cfg.input.sample_format = WasapiSampleFormat::kFloat32;
    ASSERT_TRUE(r.Configure(cfg));

    std::vector<float> f32(480 * 2, 0.0f);
    f32[0] = 2.5f;   // Clip high
    f32[1] = -3.0f;  // Clip low
    f32[2] = std::nanf("");
    f32[3] = std::numeric_limits<float>::infinity();

    std::vector<core::AudioFrame> out;
    ASSERT_EQ(r.PushInterleaved(reinterpret_cast<const uint8_t*>(f32.data()), 480, false, 0, out), 1U);
    EXPECT_EQ(out[0].pcm_s16[0], 32767);
    EXPECT_EQ(out[0].pcm_s16[1], -32767);
    EXPECT_EQ(out[0].pcm_s16[2], 0);
    EXPECT_EQ(out[0].pcm_s16[3], 0);

    // Int32 conversion check.
    cfg.input.sample_format = WasapiSampleFormat::kInt32;
    ASSERT_TRUE(r.Configure(cfg));
    std::vector<int32_t> i32(480 * 2, 0);
    i32[0] = INT32_MAX;
    i32[1] = INT32_MIN;
    out.clear();
    ASSERT_EQ(r.PushInterleaved(reinterpret_cast<const uint8_t*>(i32.data()), 480, false, 0, out), 1U);
    EXPECT_GE(out[0].pcm_s16[0], 32766);
    EXPECT_LE(out[0].pcm_s16[1], -32766);
}

TEST(WasapiResamplerTest, DownmixesMonoAndSurroundToStereo) {
    // Mono -> stereo duplicates cleanly.
    WasapiResampler r;
    WasapiResamplerConfig cfg{};
    cfg.input.sample_rate = 48000;
    cfg.input.channels = 1;
    cfg.input.sample_format = WasapiSampleFormat::kFloat32;
    ASSERT_TRUE(r.Configure(cfg));

    std::vector<float> mono(480, 0.25f);
    std::vector<core::AudioFrame> out;
    ASSERT_EQ(r.PushInterleaved(reinterpret_cast<const uint8_t*>(mono.data()), 480, false, 0, out), 1U);
    EXPECT_EQ(out[0].pcm_s16[0], out[0].pcm_s16[1]);
    EXPECT_GT(out[0].pcm_s16[0], 8000);

    // 5.1 surround -> stereo mixes FC into both L and R while skipping LFE.
    cfg.input.channels = 6;
    ASSERT_TRUE(r.Configure(cfg));
    std::vector<float> surr(480 * 6, 0.0f);
    for (std::size_t i = 0; i < 480; ++i) {
        surr[i * 6 + 2] = 0.5f; // FC
        surr[i * 6 + 3] = 1.0f; // LFE (must be excluded)
    }
    out.clear();
    ASSERT_EQ(r.PushInterleaved(reinterpret_cast<const uint8_t*>(surr.data()), 480, false, 0, out), 1U);
    // 0.5 * 0.7071 * 32767 ~= 11585
    EXPECT_NEAR(out[0].pcm_s16[0], 11585, 50);
    EXPECT_NEAR(out[0].pcm_s16[1], 11585, 50);
}

TEST(WasapiResamplerTest, SilentFlagAllowsNullPointerAndEmitsZeros) {
    WasapiResampler r;
    WasapiResamplerConfig cfg{};
    cfg.input.sample_rate = 44100;
    cfg.input.channels = 2;
    cfg.input.sample_format = WasapiSampleFormat::kFloat32;
    ASSERT_TRUE(r.Configure(cfg));

    std::vector<core::AudioFrame> out;
    const std::size_t count = r.PushInterleaved(nullptr, 882, true, 123456ULL, out);
    ASSERT_GE(count, 1U);
    EXPECT_EQ(out[0].pts_us, 123456ULL);
    for (int16_t s : out[0].pcm_s16) {
        EXPECT_EQ(s, 0);
    }
}

} // namespace
} // namespace ghostdmi::platform::win_cap
