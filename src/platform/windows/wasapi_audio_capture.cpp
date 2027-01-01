#include "platform/windows/wasapi_audio_capture.hpp"

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <avrt.h>
#include <functiondiscoverykeys_devpkey.h>
#include <objbase.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <utility>
#include <vector>

#include "core/clock.hpp"
#include "platform/windows/wasapi_resampler.hpp"

namespace ghostdmi::platform::win_cap {
namespace {

using Microsoft::WRL::ComPtr;

class UniqueHandle {
public:
    explicit UniqueHandle(HANDLE handle = nullptr) noexcept : handle_(handle) {}
    ~UniqueHandle() noexcept { Reset(); }

    UniqueHandle(const UniqueHandle&) = delete;
    UniqueHandle& operator=(const UniqueHandle&) = delete;

    UniqueHandle(UniqueHandle&& other) noexcept : handle_(std::exchange(other.handle_, nullptr)) {}
    UniqueHandle& operator=(UniqueHandle&& other) noexcept {
        if (this != &other) {
            Reset();
            handle_ = std::exchange(other.handle_, nullptr);
        }
        return *this;
    }

    [[nodiscard]] HANDLE get() const noexcept { return handle_; }
    [[nodiscard]] explicit operator bool() const noexcept {
        return handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE;
    }

    void Reset() noexcept {
        if (handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
        }
        handle_ = nullptr;
    }

private:
    HANDLE handle_ = nullptr;
};

class ComInitGuard {
public:
    explicit ComInitGuard(DWORD coinit_flags) noexcept : hr_(CoInitializeEx(nullptr, coinit_flags)) {}
    ~ComInitGuard() noexcept {
        if (SUCCEEDED(hr_)) {
            CoUninitialize();
        }
    }
    ComInitGuard(const ComInitGuard&) = delete;
    ComInitGuard& operator=(const ComInitGuard&) = delete;

    [[nodiscard]] bool ok() const noexcept {
        return SUCCEEDED(hr_) || hr_ == RPC_E_CHANGED_MODE;
    }
    [[nodiscard]] HRESULT hr() const noexcept { return hr_; }

private:
    HRESULT hr_ = E_FAIL;
};

struct CoTaskMemDeleter {
    void operator()(void* ptr) const noexcept {
        if (ptr != nullptr) {
            CoTaskMemFree(ptr);
        }
    }
};

using WaveFormatPtr = std::unique_ptr<WAVEFORMATEX, CoTaskMemDeleter>;

class PropVariantGuard {
public:
    PropVariantGuard() noexcept { PropVariantInit(&var_); }
    ~PropVariantGuard() noexcept { PropVariantClear(&var_); }
    PropVariantGuard(const PropVariantGuard&) = delete;
    PropVariantGuard& operator=(const PropVariantGuard&) = delete;
    PROPVARIANT* get() noexcept { return &var_; }
    const PROPVARIANT& value() const noexcept { return var_; }

private:
    PROPVARIANT var_{};
};

class CaptureBufferGuard {
public:
    CaptureBufferGuard(IAudioCaptureClient* client, UINT32 num_frames) noexcept
        : client_(client), num_frames_(num_frames) {}
    ~CaptureBufferGuard() noexcept {
        if (client_ != nullptr) {
            client_->ReleaseBuffer(num_frames_);
        }
    }
    CaptureBufferGuard(const CaptureBufferGuard&) = delete;
    CaptureBufferGuard& operator=(const CaptureBufferGuard&) = delete;

private:
    IAudioCaptureClient* client_ = nullptr;
    UINT32 num_frames_ = 0;
};

class MmThreadGuard {
public:
    explicit MmThreadGuard(const wchar_t* task_name) noexcept {
        DWORD task_index = 0;
        handle_ = AvSetMmThreadCharacteristicsW(task_name, &task_index);
    }
    ~MmThreadGuard() noexcept {
        if (handle_ != nullptr) {
            AvRevertMmThreadCharacteristics(handle_);
        }
    }
    MmThreadGuard(const MmThreadGuard&) = delete;
    MmThreadGuard& operator=(const MmThreadGuard&) = delete;

private:
    HANDLE handle_ = nullptr;
};

std::string WideToUtf8(const wchar_t* wide) {
    if (wide == nullptr || wide[0] == L'\0') {
        return {};
    }
    const int needed = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 1) {
        return {};
    }
    std::string out(static_cast<std::size_t>(needed - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, out.data(), needed, nullptr, nullptr);
    return out;
}

bool ContainsIgnoreCaseAscii(std::string_view haystack, std::string_view needle) noexcept {
    if (needle.empty()) {
        return true;
    }
    if (haystack.size() < needle.size()) {
        return false;
    }
    auto lower = [](char c) noexcept -> char {
        return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
    };
    for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool match = true;
        for (std::size_t j = 0; j < needle.size(); ++j) {
            if (lower(haystack[i + j]) != lower(needle[j])) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}

std::string QueryDeviceFriendlyName(IMMDevice* device) {
    if (device == nullptr) {
        return {};
    }
    ComPtr<IPropertyStore> store;
    if (FAILED(device->OpenPropertyStore(STGM_READ, &store)) || !store) {
        return {};
    }
    PropVariantGuard pv;
    if (FAILED(store->GetValue(PKEY_Device_FriendlyName, pv.get()))) {
        return {};
    }
    if (pv.value().vt == VT_LPWSTR && pv.value().pwszVal != nullptr) {
        return WideToUtf8(pv.value().pwszVal);
    }
    return {};
}

bool ParseWaveFormat(const WAVEFORMATEX* fmt, WasapiInputFormat& out_in) noexcept {
    if (fmt == nullptr || fmt->nSamplesPerSec == 0U || fmt->nChannels == 0U) {
        return false;
    }
    out_in.sample_rate = fmt->nSamplesPerSec;
    out_in.channels = fmt->nChannels;

    const WORD tag = fmt->wFormatTag;
    if (tag == WAVE_FORMAT_IEEE_FLOAT && fmt->wBitsPerSample == 32U) {
        out_in.sample_format = WasapiSampleFormat::kFloat32;
        return true;
    }
    if (tag == WAVE_FORMAT_PCM) {
        if (fmt->wBitsPerSample == 16U) {
            out_in.sample_format = WasapiSampleFormat::kInt16;
            return true;
        }
        if (fmt->wBitsPerSample == 32U) {
            out_in.sample_format = WasapiSampleFormat::kInt32;
            return true;
        }
        return false;
    }
    if (tag == WAVE_FORMAT_EXTENSIBLE && fmt->cbSize >= (sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX))) {
        const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(fmt);
        if (ext->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT && fmt->wBitsPerSample == 32U) {
            out_in.sample_format = WasapiSampleFormat::kFloat32;
            return true;
        }
        if (ext->SubFormat == KSDATAFORMAT_SUBTYPE_PCM) {
            if (fmt->wBitsPerSample == 16U) {
                out_in.sample_format = WasapiSampleFormat::kInt16;
                return true;
            }
            if (fmt->wBitsPerSample == 32U) {
                out_in.sample_format = WasapiSampleFormat::kInt32;
                return true;
            }
        }
    }
    return false;
}

std::string FormatHr(const char* op, HRESULT hr) {
    char buf[96]{};
    std::snprintf(buf, sizeof(buf), "%s failed (HRESULT=0x%08lx)", op, static_cast<unsigned long>(hr));
    return std::string(buf);
}

HRESULT SelectRenderEndpoint(IMMDeviceEnumerator* enumerator,
                             const std::string& target_device,
                             ComPtr<IMMDevice>& out_device,
                             std::string& out_name) {
    out_device.Reset();
    out_name.clear();
    if (target_device.empty()) {
        const HRESULT hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &out_device);
        if (SUCCEEDED(hr) && out_device) {
            out_name = QueryDeviceFriendlyName(out_device.Get());
        }
        return hr;
    }

    ComPtr<IMMDeviceCollection> collection;
    HRESULT hr = enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection);
    if (FAILED(hr) || !collection) {
        return hr;
    }
    UINT count = 0;
    hr = collection->GetCount(&count);
    if (FAILED(hr)) {
        return hr;
    }
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> dev;
        if (FAILED(collection->Item(i, &dev)) || !dev) {
            continue;
        }
        LPWSTR raw_id = nullptr;
        std::string id_str;
        if (SUCCEEDED(dev->GetId(&raw_id)) && raw_id != nullptr) {
            id_str = WideToUtf8(raw_id);
            CoTaskMemFree(raw_id);
        }
        const std::string friendly = QueryDeviceFriendlyName(dev.Get());
        if (ContainsIgnoreCaseAscii(id_str, target_device) ||
            ContainsIgnoreCaseAscii(friendly, target_device)) {
            out_device = std::move(dev);
            out_name = friendly.empty() ? id_str : friendly;
            return S_OK;
        }
    }
    return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
}

} // namespace

struct WasapiAudioCapture::Impl {
    UniqueHandle stop_event;
};

WasapiAudioCapture::WasapiAudioCapture(WasapiAudioCaptureOptions options)
    : impl_(std::make_unique<Impl>()), options_(std::move(options)) {}

WasapiAudioCapture::~WasapiAudioCapture() {
    Stop();
}

void WasapiAudioCapture::SetTargetDevice(std::string target_device) {
    std::lock_guard<std::mutex> lock(meta_mutex_);
    options_.target_device = std::move(target_device);
}

void WasapiAudioCapture::SetError(std::string message) {
    std::lock_guard<std::mutex> lock(error_mutex_);
    last_error_ = std::move(message);
}

bool WasapiAudioCapture::Initialize(const core::AudioFormat& format) {
    Stop();

    if (format.sample_rate == 0U || format.channels != 2U || format.frame_samples == 0U) {
        SetError("WasapiAudioCapture requires stereo output with non-zero sample_rate and frame_samples");
        return false;
    }

    format_ = format;
    frames_captured_.store(0, std::memory_order_release);
    frames_dropped_.store(0, std::memory_order_release);
    silent_packets_.store(0, std::memory_order_release);
    startup_done_.store(false, std::memory_order_release);
    startup_ok_.store(false, std::memory_order_release);

    {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        queue_.clear();
        stopping_ = false;
    }
    {
        std::lock_guard<std::mutex> lock(error_mutex_);
        last_error_.clear();
    }

    impl_->stop_event.Reset();
    impl_->stop_event = UniqueHandle(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!impl_->stop_event) {
        SetError("CreateEventW(stop_event) failed");
        return false;
    }

    capture_thread_ = std::jthread([this, format](std::stop_token st) {
        CaptureThreadMain(st, format);
    });

    std::unique_lock<std::mutex> lock(startup_mutex_);
    startup_cv_.wait(lock, [this]() { return startup_done_.load(std::memory_order_acquire); });
    if (!startup_ok_.load(std::memory_order_acquire)) {
        Stop();
        return false;
    }

    initialized_.store(true, std::memory_order_release);
    return true;
}

void WasapiAudioCapture::CaptureThreadMain(std::stop_token st, core::AudioFormat target_format) {
    auto signal_startup = [this](bool ok) {
        {
            std::lock_guard<std::mutex> lock(startup_mutex_);
            startup_ok_.store(ok, std::memory_order_release);
            startup_done_.store(true, std::memory_order_release);
        }
        startup_cv_.notify_all();
    };

    ComInitGuard com_guard(COINIT_MULTITHREADED);
    if (!com_guard.ok()) {
        SetError(FormatHr("CoInitializeEx", com_guard.hr()));
        signal_startup(false);
        return;
    }

    MmThreadGuard mm_guard(L"Pro Audio");

    ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator),
                                  nullptr,
                                  CLSCTX_ALL,
                                  IID_PPV_ARGS(&enumerator));
    if (FAILED(hr) || !enumerator) {
        SetError(FormatHr("CoCreateInstance(MMDeviceEnumerator)", hr));
        signal_startup(false);
        return;
    }

    std::string requested_device;
    {
        std::lock_guard<std::mutex> lock(meta_mutex_);
        requested_device = options_.target_device;
    }

    ComPtr<IMMDevice> device;
    std::string device_name;
    hr = SelectRenderEndpoint(enumerator.Get(), requested_device, device, device_name);
    if (FAILED(hr) || !device) {
        SetError(FormatHr("SelectRenderEndpoint", hr));
        signal_startup(false);
        return;
    }

    ComPtr<IAudioClient> audio_client;
    hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                          reinterpret_cast<void**>(audio_client.GetAddressOf()));
    if (FAILED(hr) || !audio_client) {
        SetError(FormatHr("IMMDevice::Activate(IAudioClient)", hr));
        signal_startup(false);
        return;
    }

    WAVEFORMATEX* raw_mix = nullptr;
    hr = audio_client->GetMixFormat(&raw_mix);
    WaveFormatPtr mix_fmt(raw_mix);
    if (FAILED(hr) || !mix_fmt) {
        SetError(FormatHr("IAudioClient::GetMixFormat", hr));
        signal_startup(false);
        return;
    }

    WasapiInputFormat in_fmt{};
    if (!ParseWaveFormat(mix_fmt.get(), in_fmt)) {
        SetError("Unsupported WASAPI device mix format");
        signal_startup(false);
        return;
    }

    WasapiResamplerConfig rcfg{};
    rcfg.input = in_fmt;
    rcfg.output_sample_rate = target_format.sample_rate;
    rcfg.output_channels = target_format.channels;
    rcfg.output_frame_samples = target_format.frame_samples;

    WasapiResampler resampler;
    if (!resampler.Configure(rcfg)) {
        SetError("Failed to configure WasapiResampler");
        signal_startup(false);
        return;
    }

    UniqueHandle audio_event(CreateEventW(nullptr, FALSE, FALSE, nullptr));
    if (!audio_event) {
        SetError("CreateEventW(audio_event) failed");
        signal_startup(false);
        return;
    }

    // Request a 20 ms shared loopback buffer (200,000 * 100 ns units).
    const REFERENCE_TIME buffer_duration_hns = 200000;
    const DWORD stream_flags = AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
    hr = audio_client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                  stream_flags,
                                  buffer_duration_hns,
                                  0,
                                  mix_fmt.get(),
                                  nullptr);
    if (FAILED(hr)) {
        SetError(FormatHr("IAudioClient::Initialize(LOOPBACK|EVENTCALLBACK)", hr));
        signal_startup(false);
        return;
    }

    hr = audio_client->SetEventHandle(audio_event.get());
    if (FAILED(hr)) {
        SetError(FormatHr("IAudioClient::SetEventHandle", hr));
        signal_startup(false);
        return;
    }

    ComPtr<IAudioCaptureClient> capture_client;
    hr = audio_client->GetService(IID_PPV_ARGS(&capture_client));
    if (FAILED(hr) || !capture_client) {
        SetError(FormatHr("IAudioClient::GetService(IAudioCaptureClient)", hr));
        signal_startup(false);
        return;
    }

    hr = audio_client->Start();
    if (FAILED(hr)) {
        SetError(FormatHr("IAudioClient::Start", hr));
        signal_startup(false);
        return;
    }

    {
        std::lock_guard<std::mutex> lock(meta_mutex_);
        active_device_name_ = device_name;
        device_sample_rate_ = in_fmt.sample_rate;
        device_channels_ = in_fmt.channels;
        resampler_active_ = !resampler.is_passthrough();
    }

    signal_startup(true);

    HANDLE wait_handles[2] = {impl_->stop_event.get(), audio_event.get()};
    std::vector<core::AudioFrame> produced;
    produced.reserve(8);

    while (!st.stop_requested()) {
        const DWORD wait_rc = WaitForMultipleObjects(2, wait_handles, FALSE, 50);
        if (wait_rc == WAIT_OBJECT_0 || st.stop_requested()) {
            break;
        }
        if (wait_rc == WAIT_FAILED) {
            SetError("WaitForMultipleObjects failed in WasapiAudioCapture");
            break;
        }

        UINT32 packet_frames = 0;
        while (!st.stop_requested() &&
               SUCCEEDED(capture_client->GetNextPacketSize(&packet_frames)) &&
               packet_frames > 0) {
            BYTE* data = nullptr;
            UINT32 num_frames = 0;
            DWORD flags = 0;
            const HRESULT get_hr =
                capture_client->GetBuffer(&data, &num_frames, &flags, nullptr, nullptr);
            if (FAILED(get_hr)) {
                break;
            }
            CaptureBufferGuard buf_guard(capture_client.Get(), num_frames);
            if (num_frames == 0) {
                continue;
            }

            const bool is_silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
            if (is_silent) {
                silent_packets_.fetch_add(1, std::memory_order_relaxed);
            }

            produced.clear();
            resampler.PushInterleaved(is_silent ? nullptr : static_cast<const uint8_t*>(data),
                                      num_frames,
                                      is_silent,
                                      core::NowUs(),
                                      produced);
            if (!produced.empty()) {
                std::lock_guard<std::mutex> lock(queue_mutex_);
                for (auto& frame : produced) {
                    if (queue_.size() >= kMaxPendingAudioFrames) {
                        queue_.pop_front();
                        frames_dropped_.fetch_add(1, std::memory_order_relaxed);
                    }
                    queue_.push_back(std::move(frame));
                    frames_captured_.fetch_add(1, std::memory_order_relaxed);
                }
                queue_cv_.notify_one();
            }
        }
    }

    audio_client->Stop();
}

bool WasapiAudioCapture::AcquireFrame(core::AudioFrame& out_frame, uint32_t timeout_ms) {
    std::unique_lock<std::mutex> lock(queue_mutex_);
    if (!queue_cv_.wait_for(lock,
                            std::chrono::milliseconds(timeout_ms),
                            [this]() { return !queue_.empty() || stopping_; })) {
        return false;
    }
    if (queue_.empty()) {
        return false;
    }
    out_frame = std::move(queue_.front());
    queue_.pop_front();
    return true;
}

void WasapiAudioCapture::Stop() noexcept {
    {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        stopping_ = true;
    }
    queue_cv_.notify_all();
    if (impl_ && impl_->stop_event) {
        SetEvent(impl_->stop_event.get());
    }
    if (capture_thread_.joinable()) {
        capture_thread_.request_stop();
        capture_thread_.join();
    }
    initialized_.store(false, std::memory_order_release);
}

WasapiAudioStats WasapiAudioCapture::Stats() const {
    std::lock_guard<std::mutex> lock(meta_mutex_);
    return WasapiAudioStats{
        .frames_captured = frames_captured_.load(std::memory_order_acquire),
        .frames_dropped = frames_dropped_.load(std::memory_order_acquire),
        .silent_packets = silent_packets_.load(std::memory_order_acquire),
        .device_sample_rate = device_sample_rate_,
        .device_channels = device_channels_,
        .resampler_active = resampler_active_,
        .active_device_name = active_device_name_,
    };
}

std::string WasapiAudioCapture::last_error() const {
    std::lock_guard<std::mutex> lock(error_mutex_);
    return last_error_;
}

} // namespace ghostdmi::platform::win_cap

#endif // _WIN32
