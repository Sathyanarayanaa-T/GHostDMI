#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#else
#include <sys/types.h>
#include <unistd.h>
#endif

#include <rtc/rtc.hpp>

#include "codec/encoder_config.hpp"
#include "codec/ffmpeg_video_encoder.hpp"
#include "codec/opus_audio_encoder.hpp"
#include "core/bitrate_controller.hpp"
#include "core/clock.hpp"
#include "core/network_config.hpp"
#include "core/pipeline_coordinator.hpp"
#include "core/telemetry.hpp"
#include "net/control_protocol.hpp"
#include "net/control_server.hpp"
#include "net/sdp_profile.hpp"
#include "net/signaling_server.hpp"

#if GHOSTDMI_ENABLE_SYNTHETIC_MODE
#include "fakes/synthetic_audio_capture.hpp"
#include "fakes/synthetic_video_capture.hpp"
#endif

#if defined(__linux__) && GHOSTDMI_HAS_LINUX_CAPTURE
#include "platform/linux/dmabuf_fallback.hpp"
#include "platform/linux/firewall_manager.hpp"
#include "platform/linux/pipewire_audio_capture.hpp"
#include "platform/linux/pipewire_video_capture.hpp"
#include "platform/linux/portal_token_store.hpp"
#include "platform/linux/xdg_portal_session.hpp"
#endif

#if defined(_WIN32) && GHOSTDMI_HAS_WINDOWS_CAPTURE
#include "platform/windows/dxgi_video_capture.hpp"
#include "platform/windows/wasapi_audio_capture.hpp"
#endif

namespace {

std::atomic<bool> g_stop_requested{false};

void OnSignal(int) {
    g_stop_requested.store(true, std::memory_order_release);
}

std::filesystem::path ResolveDefaultWebDir(const char* argv0) {
    std::error_code ec;
    const std::filesystem::path cwd_web = std::filesystem::path("web");
    if (std::filesystem::is_directory(cwd_web, ec)) {
        return cwd_web;
    }
    if (argv0 != nullptr && argv0[0] != '\0') {
        const auto exe_path = std::filesystem::weakly_canonical(std::filesystem::path(argv0), ec);
        if (!ec && exe_path.has_parent_path()) {
            const auto exe_dir = exe_path.parent_path();
            const std::filesystem::path candidates[] = {
                exe_dir / "web",
                exe_dir / ".." / "share" / "ghostdmi" / "web",
                exe_dir / ".." / ".." / "web",
            };
            for (const auto& candidate : candidates) {
                ec.clear();
                if (std::filesystem::is_directory(candidate, ec)) {
                    return std::filesystem::weakly_canonical(candidate, ec);
                }
            }
        }
    }
    return std::filesystem::path(GHOSTDMI_DEFAULT_WEB_DIR);
}

struct DaemonOptions {
    bool ui_mode = false;
    bool open_browser = true;
    bool auto_start = false;
    uint16_t ui_port = 18080;
    bool synthetic = false;
    bool enable_http = true;
    bool enable_tls = true;
    bool lan_only = true;
    bool require_auth = true;
    bool allow_takeover = false;
    std::string auth_token;
    bool force_shm = false;
    bool no_audio = false;
    std::string bind_address = "0.0.0.0";
    std::filesystem::path web_dir;
    std::filesystem::path portal_token_path;
    std::string audio_target;
    std::string display_id;
    ghostdmi::core::NetworkConfig network{};
    std::string profile = "auto";
    std::string encoder = "auto";
    uint32_t width = 1920;
    uint32_t height = 1080;
    uint32_t fps = 60;
    uint32_t bitrate_kbps = 18000;
    uint32_t duration_sec = 0;
};

bool ParseUint32(std::string_view text, uint32_t& out) {
    if (text.empty()) {
        return false;
    }
    uint64_t val = 0;
    for (char ch : text) {
        if (ch < '0' || ch > '9') {
            return false;
        }
        val = val * 10ULL + static_cast<uint64_t>(ch - '0');
        if (val > 0xFFFFFFFFULL) {
            return false;
        }
    }
    out = static_cast<uint32_t>(val);
    return true;
}

bool ParsePort(std::string_view text, uint16_t& out) {
    uint32_t val = 0;
    if (!ParseUint32(text, val) || val > 65535U) {
        return false;
    }
    out = static_cast<uint16_t>(val);
    return true;
}

ghostdmi::codec::VideoEncoderBackend ParseEncoderBackend(std::string_view name) {
    if (name == "nvenc" || name == "h264_nvenc") return ghostdmi::codec::VideoEncoderBackend::kNvenc;
    if (name == "vaapi" || name == "h264_vaapi") return ghostdmi::codec::VideoEncoderBackend::kVaapi;
    if (name == "amf" || name == "h264_amf") return ghostdmi::codec::VideoEncoderBackend::kAmf;
    if (name == "qsv" || name == "h264_qsv") return ghostdmi::codec::VideoEncoderBackend::kQsv;
    if (name == "x264" || name == "libx264") return ghostdmi::codec::VideoEncoderBackend::kLibx264;
    return ghostdmi::codec::VideoEncoderBackend::kAuto;
}

void PrintUsage(const char* argv0) {
    std::cout
        << "Usage: " << argv0 << " [options]\n"
        << "  --ui                        Launch local Host Control UI (127.0.0.1 only)\n"
        << "  --ui-port <port>            Control UI port (default: 18080, 0 = ephemeral)\n"
        << "  --no-open-browser           Do not auto-open the Control UI in a browser\n"
        << "  --auto-start                Start streaming immediately when --ui opens\n"
        << "  --synthetic                 Stream synthetic 1080p60 NV12 + 440 Hz stereo audio\n"
        << "  --force-shm                 Force MemFd/SHM capture path (skip DMA-BUF negotiation)\n"
        << "  --portal-token-path <path>  Override XDG ScreenCast restore_token path\n"
        << "  --display <id>              Target display output ID/name (Windows DXGI)\n"
        << "  --audio-target <node>       Override PipeWire node or WASAPI render device\n"
        << "  --no-audio                  Disable desktop audio capture (video-only)\n"
        << "  --web-dir <path>            Static web client directory (default: " GHOSTDMI_DEFAULT_WEB_DIR ")\n"
        << "  --bind <ip>                 Bind address (default: 0.0.0.0)\n"
        << "  --http-port <port>          HTTP/WS port (default: 8080, 0 = ephemeral)\n"
        << "  --https-port <port>         HTTPS/WSS port (default: 8443, 0 = ephemeral)\n"
        << "  --rtc-port-begin <port>     WebRTC UDP port range start (default: 50000)\n"
        << "  --rtc-port-end <port>       WebRTC UDP port range end (default: 50031)\n"
        << "  --profile <id>              auto | 64002a | 4d002a | 42e02a | 42e028 (default: auto)\n"
        << "  --encoder <name>            auto | nvenc | vaapi | amf | qsv | libx264 (default: auto)\n"
        << "  --width <px>                Video width (default: 1920)\n"
        << "  --height <px>               Video height (default: 1080)\n"
        << "  --fps <fps>                 Target frame rate (default: 60)\n"
        << "  --bitrate-kbps <kbps>       Target CBR video bitrate (default: 18000)\n"
        << "  --no-tls                    Disable HTTPS/WSS listener\n"
        << "  --no-http                   Disable plain HTTP/WS listener\n"
        << "  --lan-only                  Restrict peers to RFC1918 + loopback (default: on)\n"
        << "  --allow-non-lan             Disable LAN-only peer IP filter\n"
        << "  --auth-token <token>        Set fixed viewer pairing token (default: random per run)\n"
        << "  --no-auth                   Disable viewer pairing token requirement (not recommended)\n"
        << "  --allow-takeover            Allow a new viewer to disconnect an active viewer\n"
        << "  --duration-sec <sec>        Optional auto-exit duration (0 = run until signal)\n"
        << "  --help                      Show this help message\n";
}

bool ParseArgs(int argc, char* argv[], DaemonOptions& opts) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        auto next_value = [&]() -> std::string_view {
            if (i + 1 >= argc) {
                return {};
            }
            return argv[++i];
        };

        if (arg == "--help" || arg == "-h") {
            PrintUsage(argv[0]);
            std::exit(0);
        } else if (arg == "--ui") {
            opts.ui_mode = true;
        } else if (arg == "--ui-port") {
            if (!ParsePort(next_value(), opts.ui_port)) return false;
        } else if (arg == "--no-open-browser") {
            opts.open_browser = false;
        } else if (arg == "--auto-start") {
            opts.auto_start = true;
        } else if (arg == "--synthetic") {
            opts.synthetic = true;
        } else if (arg == "--force-shm") {
            opts.force_shm = true;
        } else if (arg == "--no-audio") {
            opts.no_audio = true;
        } else if (arg == "--no-tls") {
            opts.enable_tls = false;
        } else if (arg == "--no-http") {
            opts.enable_http = false;
        } else if (arg == "--lan-only") {
            opts.lan_only = true;
        } else if (arg == "--allow-non-lan") {
            opts.lan_only = false;
        } else if (arg == "--auth-token") {
            const auto v = next_value();
            if (v.empty()) return false;
            opts.auth_token = std::string(v);
            opts.require_auth = true;
        } else if (arg == "--no-auth") {
            opts.require_auth = false;
            opts.auth_token.clear();
        } else if (arg == "--allow-takeover") {
            opts.allow_takeover = true;
        } else if (arg == "--portal-token-path") {
            const auto v = next_value();
            if (v.empty()) return false;
            opts.portal_token_path = std::filesystem::path(v);
        } else if (arg == "--display") {
            const auto v = next_value();
            if (v.empty()) return false;
            opts.display_id = std::string(v);
        } else if (arg == "--audio-target") {
            const auto v = next_value();
            if (v.empty()) return false;
            opts.audio_target = std::string(v);
        } else if (arg == "--web-dir") {
            const auto v = next_value();
            if (v.empty()) return false;
            opts.web_dir = std::filesystem::path(v);
        } else if (arg == "--bind") {
            const auto v = next_value();
            if (v.empty()) return false;
            opts.bind_address = std::string(v);
        } else if (arg == "--http-port") {
            if (!ParsePort(next_value(), opts.network.http_port)) return false;
        } else if (arg == "--https-port") {
            if (!ParsePort(next_value(), opts.network.https_port)) return false;
        } else if (arg == "--rtc-port-begin") {
            if (!ParsePort(next_value(), opts.network.rtc_port_range_begin)) return false;
        } else if (arg == "--rtc-port-end") {
            if (!ParsePort(next_value(), opts.network.rtc_port_range_end)) return false;
        } else if (arg == "--profile") {
            const auto norm = ghostdmi::net::NormalizeProfileOption(next_value());
            if (!norm) {
                std::cerr << "[ghostdmi] invalid --profile value\n";
                return false;
            }
            opts.profile = *norm;
        } else if (arg == "--encoder") {
            const auto v = next_value();
            if (v.empty()) return false;
            opts.encoder = std::string(v);
        } else if (arg == "--width") {
            if (!ParseUint32(next_value(), opts.width) || opts.width == 0) return false;
        } else if (arg == "--height") {
            if (!ParseUint32(next_value(), opts.height) || opts.height == 0) return false;
        } else if (arg == "--fps") {
            if (!ParseUint32(next_value(), opts.fps) || opts.fps == 0) return false;
        } else if (arg == "--bitrate-kbps") {
            if (!ParseUint32(next_value(), opts.bitrate_kbps) || opts.bitrate_kbps == 0) return false;
        } else if (arg == "--duration-sec") {
            if (!ParseUint32(next_value(), opts.duration_sec)) return false;
        } else {
            std::cerr << "[ghostdmi] unknown option: " << arg << '\n';
            return false;
        }
    }
    opts.network.lan_only = opts.lan_only;
    return true;
}

class ConfiguredVideoEncoder final : public ghostdmi::core::IVideoEncoder {
public:
    using DmaBufRejectedCallback = std::function<void(uint64_t modifier, std::string_view reason)>;
    using D3D11RejectedCallback = std::function<void(std::string_view reason)>;

    ConfiguredVideoEncoder(ghostdmi::codec::H264Profile profile,
                           ghostdmi::codec::VideoEncoderBackend preferred_backend,
                           DmaBufRejectedCallback on_dmabuf_rejected = {},
                           D3D11RejectedCallback on_d3d11_rejected = {})
        : profile_(profile),
          preferred_backend_(preferred_backend),
          on_dmabuf_rejected_(std::move(on_dmabuf_rejected)),
          on_d3d11_rejected_(std::move(on_d3d11_rejected)) {}

    void SetProfile(ghostdmi::codec::H264Profile profile) noexcept { profile_ = profile; }

    bool Initialize(uint32_t width, uint32_t height, uint32_t fps, uint32_t bitrate_kbps) override {
        ghostdmi::codec::VideoEncoderConfig cfg;
        cfg.width = width;
        cfg.height = height;
        cfg.fps = fps;
        cfg.bitrate_kbps = bitrate_kbps;
        cfg.profile = profile_;
        cfg.level_idc = 42;
        cfg.preferred_backend = preferred_backend_;
        cfg.strict_profile_check = true;
        const bool ok = inner_.Initialize(cfg);
        if (ok) {
            std::cout << "[ghostdmi] video encoder active: " << inner_.active_codec_name()
                      << " profile-level-id=" << inner_.expected_profile_level_id() << '\n';
        } else {
            std::cerr << "[ghostdmi] video encoder init failed: " << inner_.last_error() << '\n';
        }
        return ok;
    }

    bool Encode(const ghostdmi::core::GpuFrame& frame, ghostdmi::core::EncodedPacket& out_pkt) override {
        const bool ok = inner_.Encode(frame, out_pkt);
        if (!ok && inner_.last_dmabuf_rejected() && on_dmabuf_rejected_) {
            uint64_t mod = 0x00ffffffffffffffULL;
            if (frame.format == ghostdmi::core::PixelFormat::kDmaBuf && frame.native_handle != nullptr) {
                mod = static_cast<const ghostdmi::codec::DmaBufFrameInfo*>(frame.native_handle)->modifier;
            }
            on_dmabuf_rejected_(mod, inner_.last_error());
            inner_.ClearDmaBufRejected();
        }
        if (!ok && inner_.last_d3d11_rejected() && on_d3d11_rejected_) {
            on_d3d11_rejected_(inner_.last_error());
            inner_.ClearD3D11Rejected();
        }
        return ok;
    }

    void RequestKeyframe() override { inner_.RequestKeyframe(); }
    bool SetBitrate(uint32_t bitrate_kbps) override { return inner_.SetBitrate(bitrate_kbps); }
    [[nodiscard]] bool IsRecoverableError() const noexcept override {
        return inner_.IsRecoverableError();
    }
    [[nodiscard]] std::string_view active_codec_name() const noexcept {
        return inner_.active_codec_name();
    }
    [[nodiscard]] std::string_view expected_profile_level_id() const noexcept {
        return inner_.expected_profile_level_id();
    }

private:
    ghostdmi::codec::H264Profile profile_;
    ghostdmi::codec::VideoEncoderBackend preferred_backend_;
    DmaBufRejectedCallback on_dmabuf_rejected_;
    D3D11RejectedCallback on_d3d11_rejected_;
    ghostdmi::codec::FFmpegVideoEncoder inner_;
};

struct ServerLoopHooks {
    std::atomic<bool>* external_stop = nullptr;
    std::function<void(const std::vector<std::string>& http_urls,
                       const std::vector<std::string>& https_urls,
                       const std::string& metrics_url,
                       uint16_t http_port,
                       uint16_t https_port,
                       const std::string& active_auth_token)> on_listening;
    std::function<void(bool streaming)> on_stream_state;
    std::function<void(std::function<void()> keyframe_fn)> on_register_keyframe;
};

int RunServerLoop(const DaemonOptions& opts,
                  const char* mode_label,
                  ghostdmi::core::IVideoCapture& video_capture,
                  ghostdmi::core::IAudioCapture* audio_capture,
                  ConfiguredVideoEncoder& video_encoder,
                  ghostdmi::codec::OpusAudioEncoder& audio_encoder,
                  uint32_t stream_width,
                  uint32_t stream_height,
                  ghostdmi::core::TelemetryRegistry& telemetry,
                  std::function<void()> on_before_start = {},
                  std::function<void()> on_after_stop = {},
                  const ServerLoopHooks* hooks = nullptr) {
    const uint32_t min_bitrate_kbps = (opts.bitrate_kbps >= 4000U)
                                          ? 4000U
                                          : std::max<uint32_t>(500U, opts.bitrate_kbps / 2U);
    ghostdmi::core::BitrateControllerConfig br_cfg;
    br_cfg.initial_bitrate_kbps = opts.bitrate_kbps;
    br_cfg.min_bitrate_kbps = min_bitrate_kbps;
    br_cfg.max_bitrate_kbps = opts.bitrate_kbps;
    std::mutex bitrate_mutex;
    ghostdmi::core::BitrateController bitrate_ctrl(br_cfg);

    // Never pre-claim zero-copy from the requested mode label: PipelineCoordinator
    // updates zero_copy_active solely from actual encoded frame metadata.
    telemetry.SetCaptureMode(mode_label);
    telemetry.SetBitrateBounds(opts.bitrate_kbps, min_bitrate_kbps, opts.bitrate_kbps);
    telemetry.SetCurrentBitrateKbps(opts.bitrate_kbps);
    telemetry.SetZeroCopyActive(false);

    ghostdmi::net::SignalingServer* server_ptr = nullptr;
    std::mutex pipeline_mutex;
    std::unique_ptr<ghostdmi::core::PipelineCoordinator> pipeline;

    auto stop_pipeline = [&]() {
        std::lock_guard<std::mutex> lock(pipeline_mutex);
        if (pipeline) {
            const auto pstats = pipeline->Stats();
            pipeline->Stop();
            pipeline.reset();
            {
                std::lock_guard<std::mutex> block(bitrate_mutex);
                bitrate_ctrl.Reset();
            }
            telemetry.ResetRtcpStats();
            telemetry.SetCurrentBitrateKbps(opts.bitrate_kbps);
            std::cout << "[ghostdmi] pipeline stats: video_cap=" << pstats.video_frames_captured
                      << " video_enc=" << pstats.video_packets_encoded
                      << " video_drop=" << (pstats.video_frames_dropped + pstats.video_packets_dropped)
                      << " audio_cap=" << pstats.audio_frames_captured
                      << " audio_enc=" << pstats.audio_packets_encoded
                      << " audio_drop=" << pstats.audio_packets_dropped
                      << " enc_reinit=" << pstats.encoder_reinit_count << '\n';
            if (on_after_stop) {
                on_after_stop();
            }
            if (hooks != nullptr && hooks->on_stream_state) {
                hooks->on_stream_state(false);
            }
            std::cout << "[ghostdmi] streaming pipeline stopped\n";
        }
    };

    auto start_pipeline_for_profile = [&](const std::string& profile_level_id, int payload_type) {
        std::lock_guard<std::mutex> lock(pipeline_mutex);
        if (pipeline) {
            pipeline->Stop();
            pipeline.reset();
        }
        {
            std::lock_guard<std::mutex> block(bitrate_mutex);
            bitrate_ctrl.Reset();
        }
        telemetry.ResetRtcpStats();
        telemetry.SetCurrentBitrateKbps(opts.bitrate_kbps);
        // Do NOT reset zero_copy_active to true on reconnect; let real encoded frames set it.

        if (on_before_start) {
            on_before_start();
        }
        const auto h264_profile = ghostdmi::net::H264ProfileFromLevelId(profile_level_id)
                                      .value_or(ghostdmi::codec::H264Profile::kConstrainedBaseline);
        video_encoder.SetProfile(h264_profile);

        ghostdmi::core::PipelineConfig pcfg;
        pcfg.display.id = mode_label;
        pcfg.display.width = stream_width;
        pcfg.display.height = stream_height;
        pcfg.display.fps = opts.fps;
        pcfg.audio.sample_rate = 48000;
        pcfg.audio.channels = 2;
        pcfg.audio.frame_samples = 480;
        pcfg.video_bitrate_kbps = opts.bitrate_kbps;
        pcfg.audio_bitrate_kbps = 128;

        ghostdmi::core::PipelineDependencies deps;
        deps.video_capture = &video_capture;
        deps.video_encoder = &video_encoder;
        deps.telemetry = &telemetry;
        if (audio_capture != nullptr) {
            deps.audio_capture = audio_capture;
            deps.audio_encoder = &audio_encoder;
        }
        deps.on_video_packet = [server_ptr](ghostdmi::core::EncodedPacket&& pkt) {
            if (server_ptr != nullptr) {
                (void)server_ptr->SendVideoPacket(pkt);
            }
        };
        deps.on_audio_packet = [server_ptr](ghostdmi::core::EncodedAudioPacket&& pkt) {
            if (server_ptr != nullptr) {
                (void)server_ptr->SendAudioPacket(pkt);
            }
        };

        pipeline = std::make_unique<ghostdmi::core::PipelineCoordinator>(pcfg, std::move(deps));
        if (!pipeline->Start()) {
            std::cerr << "[ghostdmi] failed to start PipelineCoordinator\n";
            pipeline.reset();
            return;
        }
        telemetry.SetActiveEncoder(video_encoder.active_codec_name());
        telemetry.SetProfileLevelId(video_encoder.expected_profile_level_id());
        pipeline->RequestKeyframe();
        if (hooks != nullptr && hooks->on_stream_state) {
            hooks->on_stream_state(true);
        }
        std::cout << "[ghostdmi] peer connected (H.264 PT=" << payload_type
                  << " profile-level-id=" << profile_level_id << "), streaming "
                  << stream_width << 'x' << stream_height << '@' << opts.fps
                  << " audio=" << (audio_capture != nullptr ? "on" : "off") << '\n';
    };

    ghostdmi::net::SignalingServerConfig srv_cfg;
    srv_cfg.network = opts.network;
    srv_cfg.web_dir = opts.web_dir;
    srv_cfg.bind_address = opts.bind_address;
    srv_cfg.default_profile = opts.profile;
    srv_cfg.video_bitrate_kbps = opts.bitrate_kbps;
    srv_cfg.enable_http = opts.enable_http;
    srv_cfg.enable_tls = opts.enable_tls;
    srv_cfg.allow_port_fallback = true;
    srv_cfg.require_auth = opts.require_auth;
    srv_cfg.auth_token = opts.auth_token;
    srv_cfg.allow_takeover = opts.allow_takeover;
    srv_cfg.telemetry = &telemetry;

    ghostdmi::net::SignalingServerCallbacks srv_cbs;
    srv_cbs.on_session_connected = start_pipeline_for_profile;
    srv_cbs.on_session_disconnected = stop_pipeline;
    srv_cbs.on_keyframe_requested = [&]() {
        std::lock_guard<std::mutex> lock(pipeline_mutex);
        if (pipeline) {
            pipeline->RequestKeyframe();
        }
    };
    srv_cbs.on_rtcp_stats = [&](double rtt_ms, double loss_pct) {
        std::optional<uint32_t> next_kbps;
        {
            std::lock_guard<std::mutex> lock(bitrate_mutex);
            next_kbps = bitrate_ctrl.Update(rtt_ms, loss_pct, ghostdmi::core::NowUs());
        }
        if (next_kbps.has_value()) {
            std::lock_guard<std::mutex> lock(pipeline_mutex);
            if (pipeline) {
                pipeline->SetTargetBitrate(*next_kbps);
            }
        }
    };

    ghostdmi::net::SignalingServer server(srv_cfg, std::move(srv_cbs));
    server_ptr = &server;
    if (!server.Start()) {
        std::cerr << "[ghostdmi] failed to start signaling server: " << server.last_error() << '\n';
        return 1;
    }

    if (hooks != nullptr && hooks->on_register_keyframe) {
        hooks->on_register_keyframe([&]() {
            std::lock_guard<std::mutex> lock(pipeline_mutex);
            if (pipeline) {
                pipeline->RequestKeyframe();
            }
        });
    }

    const uint16_t http_port = server.bound_http_port();
    const uint16_t https_port = server.bound_https_port();

    std::cout << "[ghostdmi] daemon listening (" << mode_label << ")\n";
    if (opts.enable_http && opts.network.http_port != 0U && http_port != opts.network.http_port) {
        std::cout << "  Note: HTTP port " << opts.network.http_port
                  << " was busy; bound to port " << http_port << " instead.\n";
    }
    if (opts.enable_tls && opts.network.https_port != 0U && https_port != opts.network.https_port) {
        std::cout << "  Note: HTTPS port " << opts.network.https_port
                  << " was busy; bound to port " << https_port << " instead.\n";
    }

    std::vector<std::string> display_hosts;
    if (opts.bind_address.empty() || opts.bind_address == "0.0.0.0") {
        display_hosts = server.lan_ips();
        if (display_hosts.empty()) {
            display_hosts.push_back("127.0.0.1");
        }
    } else {
        display_hosts.push_back(opts.bind_address);
    }

    std::vector<std::string> http_urls;
    std::vector<std::string> https_urls;
    const std::string token_qs = server.auth_required() && !server.auth_token().empty()
                                     ? ("?token=" + server.auth_token())
                                     : std::string();
    std::cout << "  Open on your TV / browser:\n";
    for (const auto& host : display_hosts) {
        if (opts.enable_tls) {
            std::string u = "https://" + host + ':' + std::to_string(https_port) + "/" + token_qs;
            std::cout << "    HTTPS: " << u << '\n';
            https_urls.push_back(std::move(u));
        }
        if (opts.enable_http) {
            std::string u = "http://" + host + ':' + std::to_string(http_port) + "/" + token_qs;
            std::cout << "    HTTP:  " << u << '\n';
            http_urls.push_back(std::move(u));
        }
    }
    if (server.auth_required() && !server.auth_token().empty()) {
        std::cout << "  Pairing token: " << server.auth_token() << '\n';
    }
    std::string metrics_url;
    if (opts.enable_http) {
        metrics_url = "http://" +
                      ((opts.bind_address.empty() || opts.bind_address == "0.0.0.0")
                           ? std::string("127.0.0.1")
                           : opts.bind_address) +
                      ':' + std::to_string(http_port) + "/metrics";
        std::cout << "  Metrics: " << metrics_url << '\n';
    } else if (opts.enable_tls) {
        metrics_url = "https://" +
                      ((opts.bind_address.empty() || opts.bind_address == "0.0.0.0")
                           ? std::string("127.0.0.1")
                           : opts.bind_address) +
                      ':' + std::to_string(https_port) + "/metrics";
        std::cout << "  Metrics: " << metrics_url << '\n';
    }
    if (hooks != nullptr && hooks->on_listening) {
        hooks->on_listening(http_urls, https_urls, metrics_url, http_port, https_port,
                            server.auth_required() ? server.auth_token() : std::string());
    }
    std::cout << "  RTC UDP range: " << opts.network.rtc_port_range_begin << '-'
              << opts.network.rtc_port_range_end << " (lan_only="
              << (opts.network.lan_only ? "true" : "false") << ")\n"
              << "  Profile mode: " << opts.profile << '\n'
              << "  Web dir: " << opts.web_dir.string() << '\n';
    std::cout.flush();

    const auto start_tp = std::chrono::steady_clock::now();
    while (!g_stop_requested.load(std::memory_order_acquire) &&
           (hooks == nullptr || hooks->external_stop == nullptr ||
            !hooks->external_stop->load(std::memory_order_acquire))) {
        if (opts.duration_sec > 0) {
            const auto elapsed = std::chrono::steady_clock::now() - start_tp;
            if (elapsed >= std::chrono::seconds(opts.duration_sec)) {
                break;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    if (hooks != nullptr && hooks->on_register_keyframe) {
        hooks->on_register_keyframe({});
    }
    std::cout << "[ghostdmi] shutting down...\n";
    server.Stop();
    stop_pipeline();
    return 0;
}

ghostdmi::net::ControlStreamConfig ToControlConfig(const DaemonOptions& opts) {
    ghostdmi::net::ControlStreamConfig cfg;
    cfg.synthetic = opts.synthetic;
    cfg.enable_http = opts.enable_http;
    cfg.enable_tls = opts.enable_tls;
    cfg.lan_only = opts.lan_only;
    cfg.require_auth = opts.require_auth;
    cfg.allow_takeover = opts.allow_takeover;
    cfg.auth_token = opts.auth_token;
    cfg.force_shm = opts.force_shm;
    cfg.no_audio = opts.no_audio;
    cfg.bind_address = opts.bind_address;
    cfg.web_dir = opts.web_dir.string();
    cfg.portal_token_path = opts.portal_token_path.string();
    cfg.audio_target = opts.audio_target;
    cfg.display_id = opts.display_id;
    cfg.http_port = opts.network.http_port;
    cfg.https_port = opts.network.https_port;
    cfg.rtc_port_begin = opts.network.rtc_port_range_begin;
    cfg.rtc_port_end = opts.network.rtc_port_range_end;
    cfg.profile = opts.profile;
    cfg.encoder = opts.encoder;
    cfg.width = opts.width;
    cfg.height = opts.height;
    cfg.fps = opts.fps;
    cfg.bitrate_kbps = opts.bitrate_kbps;
    cfg.duration_sec = opts.duration_sec;
    return cfg;
}

DaemonOptions FromControlConfig(const DaemonOptions& base,
                                const ghostdmi::net::ControlStreamConfig& cfg) {
    DaemonOptions opts = base;
    opts.synthetic = cfg.synthetic;
    opts.enable_http = cfg.enable_http;
    opts.enable_tls = cfg.enable_tls;
    opts.lan_only = cfg.lan_only;
    opts.require_auth = cfg.require_auth;
    opts.allow_takeover = cfg.allow_takeover;
    opts.auth_token = cfg.auth_token;
    opts.force_shm = cfg.force_shm;
    opts.no_audio = cfg.no_audio;
    opts.bind_address = cfg.bind_address;
    opts.web_dir = std::filesystem::path(cfg.web_dir);
    opts.portal_token_path = std::filesystem::path(cfg.portal_token_path);
    opts.audio_target = cfg.audio_target;
    opts.display_id = cfg.display_id;
    opts.network.http_port = cfg.http_port;
    opts.network.https_port = cfg.https_port;
    opts.network.rtc_port_range_begin = cfg.rtc_port_begin;
    opts.network.rtc_port_range_end = cfg.rtc_port_end;
    opts.network.lan_only = cfg.lan_only;
    opts.profile = cfg.profile;
    opts.encoder = cfg.encoder;
    opts.width = cfg.width;
    opts.height = cfg.height;
    opts.fps = cfg.fps;
    opts.bitrate_kbps = cfg.bitrate_kbps;
    opts.duration_sec = cfg.duration_sec;
    return opts;
}

void OpenUrlInDefaultBrowser(const std::string& url) {
#ifdef _WIN32
    ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
    const pid_t pid = ::fork();
    if (pid == 0) {
        char* const args[] = {const_cast<char*>("xdg-open"),
                              const_cast<char*>(url.c_str()),
                              nullptr};
        ::execvp("xdg-open", args);
        _exit(127);
    }
#endif
}

int RunOneStreamSession(const DaemonOptions& opts,
                        ghostdmi::core::TelemetryRegistry& telemetry,
                        const ServerLoopHooks* hooks,
                        std::string& error_out,
                        std::string& mode_out) {
    error_out.clear();
    if (opts.synthetic) {
#if !GHOSTDMI_ENABLE_SYNTHETIC_MODE
        error_out = "This binary was built with synthetic mode disabled.";
        return 1;
#else
        mode_out = "synthetic";
        ghostdmi::fakes::SyntheticVideoCapture video_capture(/*realtime_pacing=*/true);
        ghostdmi::fakes::SyntheticAudioCapture audio_capture(/*realtime_pacing=*/true);
        ConfiguredVideoEncoder video_encoder(ghostdmi::codec::H264Profile::kHigh,
                                             ParseEncoderBackend(opts.encoder));
        ghostdmi::codec::OpusAudioEncoder audio_encoder;
        const int rc = RunServerLoop(opts,
                                     "synthetic",
                                     video_capture,
                                     opts.no_audio ? nullptr : &audio_capture,
                                     video_encoder,
                                     audio_encoder,
                                     opts.width,
                                     opts.height,
                                     telemetry,
                                     {},
                                     {},
                                     hooks);
        if (rc != 0 && error_out.empty()) {
            error_out = "Could not start viewer server (check if HTTP/HTTPS or UDP ports are free).";
        }
        return rc;
#endif
    }

#if defined(__linux__) && GHOSTDMI_HAS_LINUX_CAPTURE
    using namespace ghostdmi::platform::linux_cap;

    PortalSessionOptions portal_opts;
    portal_opts.target.width = opts.width;
    portal_opts.target.height = opts.height;
    portal_opts.target.fps = opts.fps;
    portal_opts.include_cursor = true;
    portal_opts.token_path = opts.portal_token_path;

    XdgPortalSession portal;
    PortalStreamInfo stream_info;
    std::cout << "[ghostdmi] requesting XDG ScreenCast portal session...\n";
    if (!portal.Open(portal_opts, stream_info)) {
        error_out = "ScreenCast portal failed: " + portal.last_error() +
                    ". Approve the Wayland screen-share dialog or switch to Synthetic Test Pattern.";
        std::cerr << "[ghostdmi] portal session failed: " << portal.last_error() << '\n';
        return 1;
    }

    const uint32_t stream_w = (stream_info.width >= 16U && (stream_info.width % 2U == 0U))
                                  ? stream_info.width
                                  : opts.width;
    const uint32_t stream_h = (stream_info.height >= 16U && (stream_info.height % 2U == 0U))
                                  ? stream_info.height
                                  : opts.height;
    mode_out = opts.force_shm ? "linux-pipewire-shm" : "linux-pipewire-dmabuf";

    PipeWireVideoCaptureOptions pw_video_opts;
    pw_video_opts.node_id = stream_info.node_id;
    pw_video_opts.force_shm = opts.force_shm;
    PipeWireVideoCapture video_capture(pw_video_opts);

    PipeWireAudioCaptureOptions pw_audio_opts;
    pw_audio_opts.target_node = opts.audio_target;
    PipeWireAudioCapture audio_capture(pw_audio_opts);

    ConfiguredVideoEncoder video_encoder(
        ghostdmi::codec::H264Profile::kHigh,
        ParseEncoderBackend(opts.encoder),
        [&video_capture, &telemetry](uint64_t mod, std::string_view reason) {
            std::cerr << "[ghostdmi] encoder rejected DMA-BUF (mod=0x" << std::hex << mod << std::dec
                      << "): " << reason << " -> falling back to SHM/NV12\n";
            telemetry.SetZeroCopyActive(false);
            telemetry.SetCaptureMode("linux-pipewire-shm");
            (void)video_capture.NotifyDmaBufEncoderFailure(mod, reason);
        });
    ghostdmi::codec::OpusAudioEncoder audio_encoder;

    const int rc = RunServerLoop(
        opts,
        mode_out.c_str(),
        video_capture,
        opts.no_audio ? nullptr : &audio_capture,
        video_encoder,
        audio_encoder,
        stream_w,
        stream_h,
        telemetry,
        [&]() {
            if (stream_info.pipewire_fd.valid()) {
                video_capture.SetRemoteFd(stream_info.pipewire_fd.Dup());
            }
            video_capture.SetTargetNodeId(stream_info.node_id);
        },
        [&]() {
            const auto vstats = video_capture.Stats();
            std::cout << "[ghostdmi] capture stats: mode="
                      << CaptureMemoryModeName(vstats.active_mode)
                      << " reason=" << FallbackReasonName(vstats.fallback_reason)
                      << " zero_copy_frames=" << vstats.zero_copy_frames
                      << " shm_fallback_frames=" << vstats.shm_fallback_frames
                      << " dropped=" << vstats.dropped_frames << '\n';
        },
        hooks);

    portal.Stop();
    if (rc != 0 && error_out.empty()) {
        error_out = "Could not start viewer server (check HTTP/HTTPS and UDP port settings).";
    }
    return rc;
#elif defined(_WIN32) && GHOSTDMI_HAS_WINDOWS_CAPTURE
    using namespace ghostdmi::platform::win_cap;

    DxgiVideoCaptureOptions dxgi_opts;
    dxgi_opts.display_id = opts.display_id;
    dxgi_opts.force_shm = opts.force_shm;
    DxgiVideoCapture video_capture(dxgi_opts);

    WasapiAudioCaptureOptions wasapi_opts;
    wasapi_opts.target_device = opts.audio_target;
    WasapiAudioCapture audio_capture(wasapi_opts);

    std::atomic<bool> d3d11_fallback_done{false};
    ConfiguredVideoEncoder video_encoder(
        ghostdmi::codec::H264Profile::kHigh,
        ParseEncoderBackend(opts.encoder),
        {},
        [&video_capture, &telemetry, &d3d11_fallback_done](std::string_view reason) {
            if (!d3d11_fallback_done.exchange(true, std::memory_order_acq_rel)) {
                std::cerr << "[ghostdmi] encoder rejected D3D11 zero-copy frame: " << reason
                          << " -> falling back to CPU NV12 staging\n";
            }
            telemetry.SetZeroCopyActive(false);
            telemetry.SetCaptureMode("windows-dxgi-cpu");
            video_capture.SetCpuFallback(true);
        });
    ghostdmi::codec::OpusAudioEncoder audio_encoder;

    mode_out = opts.force_shm ? "windows-dxgi-cpu" : "windows-dxgi-d3d11";
    const int rc = RunServerLoop(
        opts,
        mode_out.c_str(),
        video_capture,
        opts.no_audio ? nullptr : &audio_capture,
        video_encoder,
        audio_encoder,
        opts.width,
        opts.height,
        telemetry,
        {},
        [&]() {
            const auto vstats = video_capture.Stats();
            std::cout << "[ghostdmi] capture stats: display=" << vstats.active_display_id
                      << " mode=" << (vstats.cpu_fallback_active ? "cpu-staging" : "d3d11-zero-copy")
                      << " zero_copy_frames=" << vstats.zero_copy_frames
                      << " cpu_fallback_frames=" << vstats.cpu_fallback_frames
                      << " access_lost=" << vstats.access_lost_count
                      << " device_removed=" << vstats.device_removed_count
                      << " device_reset=" << vstats.device_reset_count
                      << " reinits=" << vstats.reinit_count << '\n';
        },
        hooks);
    if (rc != 0 && error_out.empty()) {
        error_out = "Could not start viewer server (check HTTP/HTTPS and UDP port settings).";
    }
    return rc;
#else
    error_out = "Live desktop capture is not enabled in this build. Enable Synthetic Test Pattern to stream.";
    return 1;
#endif
}

#ifdef _WIN32
bool RunWindowsFirewallAction(bool open,
                              uint16_t http_p,
                              uint16_t https_p,
                              uint16_t udp_b,
                              uint16_t udp_e,
                              std::string& message_out);
#endif

int RunControlUiMode(const DaemonOptions& initial_opts, const char* argv0) {
    struct UiState {
        std::mutex mu;
        DaemonOptions base_opts;
        ghostdmi::net::ControlStreamConfig config{};
        std::string state = "stopped";
        std::string last_error;
        std::string mode_label;
        std::string active_auth_token;
        std::vector<std::string> http_urls;
        std::vector<std::string> https_urls;
        std::string metrics_url;
        uint16_t bound_http_port = 0;
        uint16_t bound_https_port = 0;
        bool firewall_managed_active = false;
        std::string firewall_last_error;
        std::filesystem::path firewall_script_path;
        ghostdmi::core::TelemetryRegistry telemetry;
        std::atomic<bool> session_stop{false};
        std::thread session_thread;
        std::mutex kf_mu;
        std::function<void()> keyframe_fn;
    };

    UiState ui;
    ui.base_opts = initial_opts;
    ui.config = ToControlConfig(initial_opts);
#if defined(__linux__) && GHOSTDMI_HAS_LINUX_CAPTURE
    ui.firewall_script_path = ghostdmi::platform::linux_cap::ResolveFirewallScriptPath(argv0);
#else
    (void)argv0;
#endif
#if !GHOSTDMI_HAS_LINUX_CAPTURE && !GHOSTDMI_HAS_WINDOWS_CAPTURE
    ui.config.synthetic = true;
#endif

    auto close_firewall_if_managed = [&]() {
#if defined(__linux__) && GHOSTDMI_HAS_LINUX_CAPTURE
        std::filesystem::path script_path;
        {
            std::lock_guard<std::mutex> lock(ui.mu);
            if (!ui.firewall_managed_active) {
                return;
            }
            script_path = ui.firewall_script_path;
        }
        const auto res = ghostdmi::platform::linux_cap::RunFirewallHelper(
            script_path, "down", 0, 0, 0, 0, false);
        std::lock_guard<std::mutex> lock(ui.mu);
        if (res.ok) {
            ui.firewall_managed_active = false;
            ui.firewall_last_error.clear();
        } else {
            ui.firewall_last_error = res.message;
        }
#elif defined(_WIN32) && GHOSTDMI_HAS_WINDOWS_CAPTURE
        {
            std::lock_guard<std::mutex> lock(ui.mu);
            if (!ui.firewall_managed_active) {
                return;
            }
        }
        std::string msg;
        const bool ok = RunWindowsFirewallAction(false, 0, 0, 0, 0, msg);
        std::lock_guard<std::mutex> lock(ui.mu);
        if (ok) {
            ui.firewall_managed_active = false;
            ui.firewall_last_error.clear();
        } else {
            ui.firewall_last_error = msg;
        }
#endif
    };

    auto open_firewall_helper = [&](bool allow_non_rfc1918,
                                    uint16_t http_p,
                                    uint16_t https_p,
                                    uint16_t udp_b,
                                    uint16_t udp_e) -> ghostdmi::net::ControlActionResult {
#if defined(__linux__) && GHOSTDMI_HAS_LINUX_CAPTURE
        std::filesystem::path script_path;
        {
            std::lock_guard<std::mutex> lock(ui.mu);
            script_path = ui.firewall_script_path;
        }
        const auto res = ghostdmi::platform::linux_cap::RunFirewallHelper(
            script_path, "up", http_p, https_p, udp_b, udp_e, allow_non_rfc1918);
        std::lock_guard<std::mutex> lock(ui.mu);
        if (res.ok) {
            ui.firewall_managed_active = true;
            ui.firewall_last_error.clear();
            return {true, 200, "", res.message};
        }
        ui.firewall_last_error = res.message;
        return {false, res.cancelled ? 403 : 400, "firewall", res.message};
#elif defined(_WIN32) && GHOSTDMI_HAS_WINDOWS_CAPTURE
        (void)allow_non_rfc1918;
        std::string msg;
        const bool ok = RunWindowsFirewallAction(true, http_p, https_p, udp_b, udp_e, msg);
        std::lock_guard<std::mutex> lock(ui.mu);
        if (ok) {
            ui.firewall_managed_active = true;
            ui.firewall_last_error.clear();
            return {true, 200, "", msg};
        }
        ui.firewall_last_error = msg;
        return {false, 403, "firewall", msg};
#else
        (void)allow_non_rfc1918;
        (void)http_p;
        (void)https_p;
        (void)udp_b;
        (void)udp_e;
        return {false, 404, "firewall",
                "Automatic firewall rules are only supported on Linux (ufw via pkexec) and Windows (UAC)."};
#endif
    };

    auto join_finished_session = [&]() {
        std::thread to_join;
        {
            std::lock_guard<std::mutex> lock(ui.mu);
            if (ui.session_thread.joinable() &&
                (ui.state == "stopped" || ui.state == "error")) {
                to_join = std::move(ui.session_thread);
            }
        }
        if (to_join.joinable()) {
            to_join.join();
        }
    };

    auto start_session = [&](const ghostdmi::net::ControlStreamConfig& cfg) -> ghostdmi::net::ControlActionResult {
        join_finished_session();
        std::lock_guard<std::mutex> lock(ui.mu);
        if (ui.session_thread.joinable() ||
            ui.state == "starting" ||
            ui.state == "waiting_for_viewer" ||
            ui.state == "streaming" ||
            ui.state == "stopping") {
            return {false, 409, "", "Streaming is already active. Stop the current stream first."};
        }
        ui.config = cfg;
        ui.state = "starting";
        ui.last_error.clear();
        ui.active_auth_token.clear();
        ui.http_urls.clear();
        ui.https_urls.clear();
        ui.metrics_url.clear();
        ui.bound_http_port = 0;
        ui.bound_https_port = 0;
        ui.session_stop.store(false, std::memory_order_release);

        const DaemonOptions run_opts = FromControlConfig(ui.base_opts, cfg);
        ui.session_thread = std::thread([&ui, &open_firewall_helper, run_opts]() {
            ServerLoopHooks hooks;
            hooks.external_stop = &ui.session_stop;
            hooks.on_listening = [&](const std::vector<std::string>& hu,
                                     const std::vector<std::string>& hsu,
                                     const std::string& mu,
                                     uint16_t hp,
                                     uint16_t hsp,
                                     const std::string& auth_tok) {
                bool auto_fw = false;
                bool allow_non_lan = false;
                uint16_t udp_b = 50000;
                uint16_t udp_e = 50031;
                {
                    std::lock_guard<std::mutex> lock(ui.mu);
                    ui.http_urls = hu;
                    ui.https_urls = hsu;
                    ui.metrics_url = mu;
                    ui.bound_http_port = hp;
                    ui.bound_https_port = hsp;
                    ui.active_auth_token = auth_tok;
                    ui.state = "waiting_for_viewer";
                    auto_fw = ui.config.manage_firewall;
                    allow_non_lan = !ui.config.lan_only;
                    udp_b = ui.config.rtc_port_begin;
                    udp_e = ui.config.rtc_port_end;
                }
                if (auto_fw) {
                    (void)open_firewall_helper(allow_non_lan, hp, hsp, udp_b, udp_e);
                }
            };
            hooks.on_stream_state = [&](bool streaming) {
                std::lock_guard<std::mutex> lock(ui.mu);
                if (ui.session_stop.load(std::memory_order_acquire)) {
                    return;
                }
                ui.state = streaming ? "streaming" : "waiting_for_viewer";
            };
            hooks.on_register_keyframe = [&](std::function<void()> fn) {
                std::lock_guard<std::mutex> lock(ui.kf_mu);
                ui.keyframe_fn = std::move(fn);
            };

            std::string err;
            std::string mode;
            const int rc = RunOneStreamSession(run_opts, ui.telemetry, &hooks, err, mode);

            std::lock_guard<std::mutex> lock(ui.mu);
            ui.mode_label = mode;
            ui.active_auth_token.clear();
            ui.http_urls.clear();
            ui.https_urls.clear();
            ui.metrics_url.clear();
            ui.bound_http_port = 0;
            ui.bound_https_port = 0;
            if (rc != 0 && !ui.session_stop.load(std::memory_order_acquire)) {
                ui.state = "error";
                ui.last_error = err.empty() ? "Streaming exited unexpectedly." : err;
            } else {
                ui.state = "stopped";
                ui.last_error.clear();
            }
        });
        return {true, 202, "", "Starting stream."};
    };

    auto stop_session = [&]() -> ghostdmi::net::ControlActionResult {
        std::thread to_join;
        {
            std::lock_guard<std::mutex> lock(ui.mu);
            if (!ui.session_thread.joinable()) {
                ui.state = "stopped";
                return {true, 200, "", "Streaming is already stopped."};
            }
            ui.state = "stopping";
            ui.session_stop.store(true, std::memory_order_release);
            to_join = std::move(ui.session_thread);
        }
        if (to_join.joinable()) {
            to_join.join();
        }
        close_firewall_if_managed();
        {
            std::lock_guard<std::mutex> lock(ui.mu);
            ui.state = "stopped";
        }
        return {true, 200, "", "Streaming stopped."};
    };

    ghostdmi::net::ControlServerConfig ctrl_cfg;
    ctrl_cfg.port = initial_opts.ui_port;
    ctrl_cfg.allow_port_fallback = true;
    ctrl_cfg.web_dir = initial_opts.web_dir;

    ghostdmi::net::ControlServerCallbacks ctrl_cbs;
    ctrl_cbs.get_status = [&]() -> ghostdmi::net::ControlStatusSnapshot {
        std::lock_guard<std::mutex> lock(ui.mu);
        ghostdmi::net::ControlStatusSnapshot snap;
        snap.state = ui.state;
        snap.last_error = ui.last_error;
        snap.mode_label = ui.mode_label;
        snap.active_auth_token = ui.active_auth_token;
        snap.http_urls = ui.http_urls;
        snap.https_urls = ui.https_urls;
        snap.metrics_url = ui.metrics_url;
        snap.bound_http_port = ui.bound_http_port;
        snap.bound_https_port = ui.bound_https_port;
        snap.config = ui.config;
        snap.features.synthetic_mode = (GHOSTDMI_ENABLE_SYNTHETIC_MODE != 0);
        snap.features.linux_capture = (GHOSTDMI_HAS_LINUX_CAPTURE != 0);
        snap.features.windows_capture = (GHOSTDMI_HAS_WINDOWS_CAPTURE != 0);
#if defined(__linux__) && GHOSTDMI_HAS_LINUX_CAPTURE
        snap.platform = "linux";
        const std::filesystem::path tp = ui.config.portal_token_path.empty()
                                             ? ghostdmi::platform::linux_cap::ResolveDefaultPortalTokenPath()
                                             : std::filesystem::path(ui.config.portal_token_path);
        snap.portal_token_path = tp.string();
        std::error_code ec;
        snap.portal_token_exists = !tp.empty() && std::filesystem::is_regular_file(tp, ec) && !ec;
#elif defined(_WIN32) && GHOSTDMI_HAS_WINDOWS_CAPTURE
        snap.platform = "windows";
#else
        snap.platform = "other";
#endif
        snap.telemetry_json = ghostdmi::core::SerializeTelemetryJson(ui.telemetry.Snapshot());
        return snap;
    };

    ctrl_cbs.get_displays = [&]() -> ghostdmi::net::ControlDisplaysResponse {
        ghostdmi::net::ControlDisplaysResponse resp;
#if defined(_WIN32) && GHOSTDMI_HAS_WINDOWS_CAPTURE
        resp.platform = "windows";
        resp.mode = "dxgi";
        const auto list = ghostdmi::platform::win_cap::EnumerateDxgiDisplays();
        for (const auto& d : list) {
            resp.displays.push_back(ghostdmi::net::ControlDisplayItem{
                .id = d.id,
                .friendly_name = d.friendly_name,
                .width = d.width,
                .height = d.height,
                .desktop_left = d.desktop_left,
                .desktop_top = d.desktop_top,
                .is_primary = d.is_primary,
                .is_attached = d.is_attached,
            });
        }
        if (resp.displays.empty()) {
            resp.note = "No active DXGI monitors detected.";
        }
#elif defined(__linux__) && GHOSTDMI_HAS_LINUX_CAPTURE
        resp.platform = "linux";
        resp.mode = "portal";
        std::string override_path;
        {
            std::lock_guard<std::mutex> lock(ui.mu);
            override_path = ui.config.portal_token_path;
        }
        const std::filesystem::path tp = override_path.empty()
                                             ? ghostdmi::platform::linux_cap::ResolveDefaultPortalTokenPath()
                                             : std::filesystem::path(override_path);
        resp.portal_token_path = tp.string();
        std::error_code ec;
        resp.portal_token_exists = !tp.empty() && std::filesystem::is_regular_file(tp, ec) && !ec;
#else
        resp.platform = "other";
        resp.mode = "synthetic";
        resp.note = "Live desktop capture is not enabled in this build.";
#endif
        return resp;
    };

    ctrl_cbs.on_start = start_session;
    ctrl_cbs.on_stop = stop_session;
    ctrl_cbs.on_save_config = [&](const ghostdmi::net::ControlStreamConfig& cfg) {
        std::lock_guard<std::mutex> lock(ui.mu);
        ui.config = cfg;
        return ghostdmi::net::ControlActionResult{true, 200, "", "Settings saved."};
    };
    ctrl_cbs.on_keyframe = [&]() -> ghostdmi::net::ControlActionResult {
        std::function<void()> fn;
        {
            std::lock_guard<std::mutex> lock(ui.kf_mu);
            fn = ui.keyframe_fn;
        }
        if (!fn) {
            return {false, 409, "", "No active viewer stream to send a keyframe to."};
        }
        fn();
        return {true, 200, "", "Keyframe requested."};
    };
    ctrl_cbs.on_reset_portal_token = [&](const std::string& override_path) -> ghostdmi::net::ControlActionResult {
#if defined(__linux__) && GHOSTDMI_HAS_LINUX_CAPTURE
        std::string cfg_path;
        {
            std::lock_guard<std::mutex> lock(ui.mu);
            cfg_path = ui.config.portal_token_path;
        }
        const std::filesystem::path tp = !override_path.empty()
                                             ? std::filesystem::path(override_path)
                                             : (!cfg_path.empty()
                                                    ? std::filesystem::path(cfg_path)
                                                    : ghostdmi::platform::linux_cap::ResolveDefaultPortalTokenPath());
        if (tp.empty()) {
            return {false, 400, "", "Could not resolve portal token path (HOME/XDG_STATE_HOME unset)."};
        }
        std::error_code ec;
        std::filesystem::remove(tp, ec);
        if (ec) {
            return {false, 500, "", "Failed to remove portal token file: " + ec.message()};
        }
        return {true, 200, "", "Saved Wayland screen permission cleared."};
#else
        (void)override_path;
        return {false, 404, "", "Portal token reset is only applicable on Linux Wayland."};
#endif
    };

    ctrl_cbs.get_firewall = [&]() -> ghostdmi::net::ControlFirewallStatus {
        ghostdmi::net::ControlFirewallStatus fw;
        ghostdmi::net::ControlStreamConfig cfg_copy;
        uint16_t hp = 0;
        uint16_t hsp = 0;
        std::filesystem::path sp;
        {
            std::lock_guard<std::mutex> lock(ui.mu);
            cfg_copy = ui.config;
            hp = ui.bound_http_port > 0 ? ui.bound_http_port : ui.config.http_port;
            hsp = ui.bound_https_port > 0 ? ui.bound_https_port : ui.config.https_port;
            fw.managed_active = ui.firewall_managed_active;
            fw.last_error = ui.firewall_last_error;
            sp = ui.firewall_script_path;
        }
#if defined(__linux__) && GHOSTDMI_HAS_LINUX_CAPTURE
        fw.platform = "linux";
        fw.backend = ghostdmi::platform::linux_cap::IsUfwAvailable() ? "ufw" : "none";
        fw.pkexec_available = ghostdmi::platform::linux_cap::CanRunPrivilegedFirewallHelper();
        fw.available = (fw.backend == "ufw") && !sp.empty();
        const auto subnets = ghostdmi::platform::linux_cap::DetectLocalIpv4Subnets();
        for (const auto& s : subnets) {
            if (!s.is_rfc1918 && s.allowed_with_opt_in) {
                fw.needs_allow_non_lan = true;
            }
            fw.subnets.push_back(ghostdmi::net::ControlFirewallSubnet{
                .cidr = s.cidr,
                .iface = s.iface,
                .is_rfc1918 = s.is_rfc1918,
                .allowed_with_opt_in = s.allowed_with_opt_in,
            });
        }
        fw.manual_open_cmd = ghostdmi::platform::linux_cap::BuildManualFirewallCommand(
            sp, "up", hp, hsp, cfg_copy.rtc_port_begin, cfg_copy.rtc_port_end, !cfg_copy.lan_only);
        fw.manual_close_cmd = ghostdmi::platform::linux_cap::BuildManualFirewallCommand(
            sp, "down", 0, 0, 0, 0, false);
#elif defined(_WIN32) && GHOSTDMI_HAS_WINDOWS_CAPTURE
        fw.platform = "windows";
        fw.backend = "windows-uac";
        fw.available = true;
        fw.pkexec_available = true;
        fw.manual_open_cmd =
            "New-NetFirewallRule -DisplayName \"GHostDMI Signaling (TCP LAN)\" -Direction Inbound -Action Allow -Protocol TCP -LocalPort " +
            std::to_string(hp) + "," + std::to_string(hsp) +
            " -RemoteAddress LocalSubnet -Profile Private; "
            "New-NetFirewallRule -DisplayName \"GHostDMI WebRTC Media (UDP LAN)\" -Direction Inbound -Action Allow -Protocol UDP -LocalPort " +
            std::to_string(cfg_copy.rtc_port_begin) + "-" + std::to_string(cfg_copy.rtc_port_end) +
            " -RemoteAddress LocalSubnet -Profile Private";
        fw.manual_close_cmd =
            "Remove-NetFirewallRule -DisplayName \"GHostDMI Signaling (TCP LAN)\",\"GHostDMI WebRTC Media (UDP LAN)\"";
#else
        fw.platform = "other";
        fw.backend = "none";
#endif
        return fw;
    };

    ctrl_cbs.on_firewall_open = [&](bool allow_non_rfc1918) -> ghostdmi::net::ControlActionResult {
        uint16_t hp = 0;
        uint16_t hsp = 0;
        uint16_t udp_b = 50000;
        uint16_t udp_e = 50031;
        bool effective_allow = allow_non_rfc1918;
        {
            std::lock_guard<std::mutex> lock(ui.mu);
            hp = ui.bound_http_port > 0 ? ui.bound_http_port : ui.config.http_port;
            hsp = ui.bound_https_port > 0 ? ui.bound_https_port : ui.config.https_port;
            udp_b = ui.config.rtc_port_begin;
            udp_e = ui.config.rtc_port_end;
            if (!ui.config.lan_only) {
                effective_allow = true;
            }
        }
        return open_firewall_helper(effective_allow, hp, hsp, udp_b, udp_e);
    };

    ctrl_cbs.on_firewall_close = [&]() -> ghostdmi::net::ControlActionResult {
#if defined(__linux__) && GHOSTDMI_HAS_LINUX_CAPTURE
        std::filesystem::path sp;
        {
            std::lock_guard<std::mutex> lock(ui.mu);
            sp = ui.firewall_script_path;
        }
        const auto res = ghostdmi::platform::linux_cap::RunFirewallHelper(sp, "down", 0, 0, 0, 0, false);
        std::lock_guard<std::mutex> lock(ui.mu);
        if (res.ok) {
            ui.firewall_managed_active = false;
            ui.firewall_last_error.clear();
            return {true, 200, "", res.message};
        }
        ui.firewall_last_error = res.message;
        return {false, res.cancelled ? 403 : 400, "firewall", res.message};
#elif defined(_WIN32) && GHOSTDMI_HAS_WINDOWS_CAPTURE
        std::string msg;
        const bool ok = RunWindowsFirewallAction(false, 0, 0, 0, 0, msg);
        std::lock_guard<std::mutex> lock(ui.mu);
        if (ok) {
            ui.firewall_managed_active = false;
            ui.firewall_last_error.clear();
            return {true, 200, "", msg};
        }
        ui.firewall_last_error = msg;
        return {false, 403, "firewall", msg};
#else
        return {false, 404, "firewall", "Firewall helper is only supported on Linux (ufw) and Windows (UAC)."};
#endif
    };

    ghostdmi::net::ControlServer ctrl_server(ctrl_cfg, std::move(ctrl_cbs));
    if (!ctrl_server.Start()) {
        std::cerr << "[ghostdmi] failed to start Host Control UI: " << ctrl_server.last_error() << '\n';
        return 1;
    }

    const std::string ui_url = ctrl_server.url();
    std::cout << "[ghostdmi] Host Control UI listening (loopback only):\n"
              << "    " << ui_url << '\n'
              << "  Web dir: " << initial_opts.web_dir.string() << '\n';
    std::cout.flush();

    if (initial_opts.open_browser) {
        OpenUrlInDefaultBrowser(ui_url);
    }

    if (initial_opts.auto_start) {
        (void)start_session(ui.config);
    }

    while (!g_stop_requested.load(std::memory_order_acquire)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    std::cout << "[ghostdmi] shutting down Host Control UI...\n";
    (void)stop_session();
    ctrl_server.Stop();
    return 0;
}

#ifdef _WIN32
bool RunWindowsFirewallAction(bool open,
                              uint16_t http_p,
                              uint16_t https_p,
                              uint16_t udp_b,
                              uint16_t udp_e,
                              std::string& message_out) {
    // Only integer-formatted port values are interpolated (zero untrusted input).
    std::wstring script;
    if (open) {
        script = L"/C "
                 L"netsh advfirewall firewall delete rule name=\"GHostDMI Signaling (TCP LAN)\" >nul 2>&1 & "
                 L"netsh advfirewall firewall delete rule name=\"GHostDMI WebRTC Media (UDP LAN)\" >nul 2>&1 & "
                 L"netsh advfirewall firewall add rule name=\"GHostDMI Signaling (TCP LAN)\" dir=in action=allow protocol=TCP localport=" +
                 std::to_wstring(http_p) + L"," + std::to_wstring(https_p) +
                 L" remoteip=LocalSubnet profile=private & "
                 L"netsh advfirewall firewall add rule name=\"GHostDMI WebRTC Media (UDP LAN)\" dir=in action=allow protocol=UDP localport=" +
                 std::to_wstring(udp_b) + L"-" + std::to_wstring(udp_e) +
                 L" remoteip=LocalSubnet profile=private";
    } else {
        script = L"/C "
                 L"netsh advfirewall firewall delete rule name=\"GHostDMI Signaling (TCP LAN)\" & "
                 L"netsh advfirewall firewall delete rule name=\"GHostDMI WebRTC Media (UDP LAN)\"";
    }
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    sei.lpFile = L"cmd.exe";
    sei.lpParameters = script.c_str();
    sei.nShow = SW_HIDE;
    if (!ShellExecuteExW(&sei)) {
        const DWORD err = GetLastError();
        message_out = (err == ERROR_CANCELLED)
                          ? "Windows UAC prompt was cancelled. Firewall rules were not changed."
                          : "Could not launch Windows Firewall helper (error " + std::to_string(err) + ").";
        return false;
    }
    DWORD exit_code = 1;
    if (sei.hProcess != nullptr) {
        WaitForSingleObject(sei.hProcess, 30000);
        GetExitCodeProcess(sei.hProcess, &exit_code);
        CloseHandle(sei.hProcess);
    }
    if (open && exit_code != 0) {
        message_out = "Windows Firewall command failed (code " + std::to_string(exit_code) + ").";
        return false;
    }
    message_out = open ? "Windows Firewall LAN rules opened." : "Windows Firewall GHostDMI rules removed.";
    return true;
}
#endif

} // namespace

int main(int argc, char* argv[]) {
    DaemonOptions opts;
    opts.web_dir = ResolveDefaultWebDir(argc > 0 ? argv[0] : nullptr);
    // Double-clicking ghostdmi.exe / launching from Start Menu with no arguments opens the Host Control UI.
    if (argc <= 1) {
        opts.ui_mode = true;
    }
    if (!ParseArgs(argc, argv, opts)) {
        PrintUsage(argv[0]);
        return 1;
    }

    std::signal(SIGINT, OnSignal);
    std::signal(SIGTERM, OnSignal);
#ifndef _WIN32
    std::signal(SIGPIPE, SIG_IGN);
#endif

    rtc::InitLogger(rtc::LogLevel::Warning);

    if (opts.ui_mode) {
        return RunControlUiMode(opts, argc > 0 ? argv[0] : nullptr);
    }

    if (opts.synthetic) {
#if !GHOSTDMI_ENABLE_SYNTHETIC_MODE
        std::cerr << "[ghostdmi] binary built with GHOSTDMI_ENABLE_SYNTHETIC_MODE=OFF\n";
        return 1;
#else
        ghostdmi::core::TelemetryRegistry telemetry;
        ghostdmi::fakes::SyntheticVideoCapture video_capture(/*realtime_pacing=*/true);
        ghostdmi::fakes::SyntheticAudioCapture audio_capture(/*realtime_pacing=*/true);
        ConfiguredVideoEncoder video_encoder(ghostdmi::codec::H264Profile::kHigh,
                                             ParseEncoderBackend(opts.encoder));
        ghostdmi::codec::OpusAudioEncoder audio_encoder;
        return RunServerLoop(opts,
                             "synthetic",
                             video_capture,
                             opts.no_audio ? nullptr : &audio_capture,
                             video_encoder,
                             audio_encoder,
                             opts.width,
                             opts.height,
                             telemetry);
#endif
    }

#if defined(__linux__) && GHOSTDMI_HAS_LINUX_CAPTURE
    using namespace ghostdmi::platform::linux_cap;

    PortalSessionOptions portal_opts;
    portal_opts.target.width = opts.width;
    portal_opts.target.height = opts.height;
    portal_opts.target.fps = opts.fps;
    portal_opts.include_cursor = true;
    portal_opts.token_path = opts.portal_token_path;

    XdgPortalSession portal;
    PortalStreamInfo stream_info;
    std::cout << "[ghostdmi] requesting XDG ScreenCast portal session...\n";
    if (!portal.Open(portal_opts, stream_info)) {
        std::cerr << "[ghostdmi] portal session failed: " << portal.last_error() << '\n';
        return 1;
    }

    const uint32_t stream_w = (stream_info.width >= 16U && (stream_info.width % 2U == 0U))
                                  ? stream_info.width
                                  : opts.width;
    const uint32_t stream_h = (stream_info.height >= 16U && (stream_info.height % 2U == 0U))
                                  ? stream_info.height
                                  : opts.height;

    std::cout << "[ghostdmi] portal ready: node_id=" << stream_info.node_id
              << " size=" << stream_w << 'x' << stream_h
              << " restored=" << (stream_info.restored_from_token ? "yes" : "no")
              << " mode=" << (opts.force_shm ? "SHM fallback (forced)" : "DMA-BUF zero-copy (preferred)")
              << '\n';

    PipeWireVideoCaptureOptions pw_video_opts;
    pw_video_opts.node_id = stream_info.node_id;
    pw_video_opts.force_shm = opts.force_shm;
    PipeWireVideoCapture video_capture(pw_video_opts);

    PipeWireAudioCaptureOptions pw_audio_opts;
    pw_audio_opts.target_node = opts.audio_target;
    PipeWireAudioCapture audio_capture(pw_audio_opts);

    ghostdmi::core::TelemetryRegistry telemetry;
    ConfiguredVideoEncoder video_encoder(
        ghostdmi::codec::H264Profile::kHigh,
        ParseEncoderBackend(opts.encoder),
        [&video_capture, &telemetry](uint64_t mod, std::string_view reason) {
            std::cerr << "[ghostdmi] encoder rejected DMA-BUF (mod=0x" << std::hex << mod << std::dec
                      << "): " << reason << " -> falling back to SHM/NV12\n";
            telemetry.SetZeroCopyActive(false);
            telemetry.SetCaptureMode("linux-pipewire-shm");
            (void)video_capture.NotifyDmaBufEncoderFailure(mod, reason);
        });
    ghostdmi::codec::OpusAudioEncoder audio_encoder;

    const int rc = RunServerLoop(
        opts,
        opts.force_shm ? "linux-pipewire-shm" : "linux-pipewire-dmabuf",
        video_capture,
        opts.no_audio ? nullptr : &audio_capture,
        video_encoder,
        audio_encoder,
        stream_w,
        stream_h,
        telemetry,
        [&]() {
            if (stream_info.pipewire_fd.valid()) {
                video_capture.SetRemoteFd(stream_info.pipewire_fd.Dup());
            }
            video_capture.SetTargetNodeId(stream_info.node_id);
        },
        [&]() {
            const auto vstats = video_capture.Stats();
            std::cout << "[ghostdmi] capture stats: mode="
                      << CaptureMemoryModeName(vstats.active_mode)
                      << " reason=" << FallbackReasonName(vstats.fallback_reason)
                      << " zero_copy_frames=" << vstats.zero_copy_frames
                      << " shm_fallback_frames=" << vstats.shm_fallback_frames
                      << " dropped=" << vstats.dropped_frames << '\n';
        });

    portal.Stop();
    return rc;
#elif defined(_WIN32) && GHOSTDMI_HAS_WINDOWS_CAPTURE
    using namespace ghostdmi::platform::win_cap;

    DxgiVideoCaptureOptions dxgi_opts;
    dxgi_opts.display_id = opts.display_id;
    dxgi_opts.force_shm = opts.force_shm;
    DxgiVideoCapture video_capture(dxgi_opts);

    WasapiAudioCaptureOptions wasapi_opts;
    wasapi_opts.target_device = opts.audio_target;
    WasapiAudioCapture audio_capture(wasapi_opts);

    ghostdmi::core::TelemetryRegistry telemetry;
    std::atomic<bool> d3d11_fallback_done{false};
    ConfiguredVideoEncoder video_encoder(
        ghostdmi::codec::H264Profile::kHigh,
        ParseEncoderBackend(opts.encoder),
        {},
        [&video_capture, &telemetry, &d3d11_fallback_done](std::string_view reason) {
            if (!d3d11_fallback_done.exchange(true, std::memory_order_acq_rel)) {
                std::cerr << "[ghostdmi] encoder rejected D3D11 zero-copy frame: " << reason
                          << " -> falling back to CPU NV12 staging\n";
            }
            telemetry.SetZeroCopyActive(false);
            telemetry.SetCaptureMode("windows-dxgi-cpu");
            video_capture.SetCpuFallback(true);
        });
    ghostdmi::codec::OpusAudioEncoder audio_encoder;

    const char* mode_label = opts.force_shm ? "windows-dxgi-cpu" : "windows-dxgi-d3d11";
    return RunServerLoop(
        opts,
        mode_label,
        video_capture,
        opts.no_audio ? nullptr : &audio_capture,
        video_encoder,
        audio_encoder,
        opts.width,
        opts.height,
        telemetry,
        {},
        [&]() {
            const auto vstats = video_capture.Stats();
            std::cout << "[ghostdmi] capture stats: display=" << vstats.active_display_id
                      << " mode=" << (vstats.cpu_fallback_active ? "cpu-staging" : "d3d11-zero-copy")
                      << " zero_copy_frames=" << vstats.zero_copy_frames
                      << " cpu_fallback_frames=" << vstats.cpu_fallback_frames
                      << " access_lost=" << vstats.access_lost_count
                      << " device_removed=" << vstats.device_removed_count
                      << " device_reset=" << vstats.device_reset_count
                      << " reinits=" << vstats.reinit_count << '\n';
        });
#else
    std::cerr << "[ghostdmi] live capture is not enabled on this platform build; "
                 "run with --synthetic for end-to-end WebRTC streaming.\n";
    return 1;
#endif
}
