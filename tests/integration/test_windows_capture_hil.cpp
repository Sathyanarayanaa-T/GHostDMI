#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <iostream>
#include <vector>

#include "codec/ffmpeg_video_encoder.hpp"
#include "core/clock.hpp"
#include "platform/windows/dxgi_video_capture.hpp"
#include "platform/windows/wasapi_audio_capture.hpp"

namespace {

constexpr int kCTestSkipCode = 77;

DWORD CountProcessHandles() {
    DWORD count = 0;
    if (!GetProcessHandleCount(GetCurrentProcess(), &count)) {
        return 0;
    }
    return count;
}

} // namespace

int main() {
    using namespace ghostdmi::platform::win_cap;

    DxgiVideoCapture dxgi;
    ghostdmi::core::DisplayTarget target;
    target.width = 1920;
    target.height = 1080;
    target.fps = 60;

    if (!dxgi.Initialize(target)) {
        std::cout << "[SKIP] DXGI capture unavailable (headless/no display): "
                  << dxgi.last_error() << '\n';
        return kCTestSkipCode;
    }

    // 1. Live zero-copy DXGI capture + D3D11 hardware encode latency check (p95 <= 6.0 ms).
    ghostdmi::codec::FFmpegVideoEncoder encoder;
    ghostdmi::codec::VideoEncoderConfig enc_cfg;
    const auto init_stats = dxgi.Stats();
    enc_cfg.width = init_stats.width > 0 ? init_stats.width : 1920;
    enc_cfg.height = init_stats.height > 0 ? init_stats.height : 1080;
    enc_cfg.fps = 60;
    enc_cfg.bitrate_kbps = 18000;
    enc_cfg.profile = ghostdmi::codec::H264Profile::kHigh;
    enc_cfg.preferred_backend = ghostdmi::codec::VideoEncoderBackend::kAuto;

    if (!encoder.Initialize(enc_cfg)) {
        std::cout << "[SKIP] Video encoder unavailable: " << encoder.last_error() << '\n';
        dxgi.Stop();
        return kCTestSkipCode;
    }

    std::vector<double> encode_ms;
    encode_ms.reserve(60);
    int zero_copy_count = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(8);

    while (encode_ms.size() < 60 && std::chrono::steady_clock::now() < deadline) {
        ghostdmi::core::GpuFrame frame;
        if (!dxgi.AcquireFrame(frame, 200)) {
            continue;
        }
        if (frame.is_zero_copy && frame.format == ghostdmi::core::PixelFormat::kD3D11) {
            ++zero_copy_count;
        }
        ghostdmi::core::EncodedPacket pkt;
        const uint64_t t0 = ghostdmi::core::NowUs();
        const bool ok = encoder.Encode(frame, pkt);
        const double elapsed_ms = static_cast<double>(ghostdmi::core::NowUs() - t0) / 1000.0;
        if (!ok) {
            if (encoder.last_d3d11_rejected()) {
                std::cout << "[INFO] Encoder rejected D3D11 zero-copy (" << encoder.last_error()
                          << "); falling back to CPU NV12 staging.\n";
                dxgi.SetCpuFallback(true);
                encoder.ClearD3D11Rejected();
                continue;
            }
            std::cerr << "[FAIL] Encode failed: " << encoder.last_error() << '\n';
            dxgi.Stop();
            return 1;
        }
        encode_ms.push_back(elapsed_ms);
    }

    const auto cap_stats = dxgi.Stats();
    dxgi.Stop();

    if (cap_stats.zero_copy_frames == 0 || zero_copy_count == 0) {
        std::cerr << "[FAIL] Expected zero_copy_frames > 0 during live DXGI capture.\n";
        return 1;
    }
    if (encode_ms.size() < 10) {
        std::cout << "[SKIP] Insufficient live frames captured (" << encode_ms.size() << ").\n";
        return kCTestSkipCode;
    }

    // Drop cold first frame from p95 calculation.
    std::vector<double> steady(encode_ms.begin() + 1, encode_ms.end());
    std::sort(steady.begin(), steady.end());
    const double p50 = steady[steady.size() / 2];
    const double p95 = steady[(steady.size() * 95) / 100];
    std::cout << "[INFO] DXGI+D3D11 encode (" << encoder.active_codec_name() << "): samples="
              << steady.size() << " p50=" << p50 << "ms p95=" << p95
              << "ms zero_copy_frames=" << cap_stats.zero_copy_frames << '\n';
    if (ghostdmi::codec::IsHardwareBackend(encoder.active_backend()) && p95 > 6.0) {
        std::cerr << "[FAIL] D3D11 hardware encode p95 exceeded 6.0 ms SLA: " << p95 << " ms\n";
        return 1;
    }

    // 2. Handle leak check across repeated start/stop cycles.
    const DWORD baseline_handles = CountProcessHandles();
    for (int cycle = 1; cycle <= 5; ++cycle) {
        DxgiVideoCapture loop_cap;
        if (!loop_cap.Initialize(target)) {
            std::cerr << "[FAIL] DXGI cycle " << cycle << " Initialize failed: "
                      << loop_cap.last_error() << '\n';
            return 1;
        }
        ghostdmi::core::GpuFrame frame;
        (void)loop_cap.AcquireFrame(frame, 200);
        frame.Reset();
        loop_cap.Stop();
    }
    const DWORD after_handles = CountProcessHandles();
    std::cout << "[INFO] Process handles baseline=" << baseline_handles
              << " after_5_cycles=" << after_handles << '\n';
    if (baseline_handles > 0 && after_handles > baseline_handles + 8) {
        std::cerr << "[FAIL] Handle count grew significantly across start/stop cycles.\n";
        return 1;
    }

    // 3. WASAPI loopback 48 kHz stereo timing smoke.
    WasapiAudioCapture wasapi;
    ghostdmi::core::AudioFormat afmt{};
    afmt.sample_rate = 48000;
    afmt.channels = 2;
    afmt.frame_samples = 480;
    if (!wasapi.Initialize(afmt)) {
        std::cout << "[SKIP] WASAPI loopback unavailable: " << wasapi.last_error() << '\n';
        return kCTestSkipCode;
    }
    ghostdmi::core::AudioFrame a1, a2;
    const bool got1 = wasapi.AcquireFrame(a1, 500);
    const bool got2 = wasapi.AcquireFrame(a2, 500);
    const auto astats = wasapi.Stats();
    wasapi.Stop();

    if (!got1 || !got2) {
        std::cout << "[SKIP] No WASAPI loopback packets delivered within timeout.\n";
        return kCTestSkipCode;
    }
    if (a1.sample_rate != 48000U || a1.channels != 2U || a1.num_samples != 480U ||
        a2.pts_us <= a1.pts_us) {
        std::cerr << "[FAIL] WASAPI frame format/PTS monotonicity check failed.\n";
        return 1;
    }
    std::cout << "[INFO] WASAPI loopback OK: device_rate=" << astats.device_sample_rate
              << " ch=" << astats.device_channels
              << " resampler=" << (astats.resampler_active ? "on" : "passthrough")
              << " dt_us=" << (a2.pts_us - a1.pts_us) << '\n';

    std::cout << "[PASS] Phase 6 Windows capture HIL passed.\n";
    return 0;
}

#else
int main() { return 77; }
#endif
