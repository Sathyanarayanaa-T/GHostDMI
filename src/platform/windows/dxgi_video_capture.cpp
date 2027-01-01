#include "platform/windows/dxgi_video_capture.hpp"

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d11.h>
#include <d3d11_4.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <vector>

#include "codec/ffmpeg_video_encoder.hpp"
#include "core/clock.hpp"
#include "platform/windows/dxgi_cursor_compositor.hpp"

namespace ghostdmi::platform::win_cap {
namespace {

using Microsoft::WRL::ComPtr;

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

void ReleaseD3D11FrameDeleter(void* native_handle, int64_t, void*) noexcept {
    auto* info = static_cast<codec::D3D11FrameInfo*>(native_handle);
    if (info == nullptr) {
        return;
    }
    if (info->texture != nullptr) {
        static_cast<ID3D11Texture2D*>(info->texture)->Release();
        info->texture = nullptr;
    }
    if (info->device_context != nullptr) {
        static_cast<ID3D11DeviceContext*>(info->device_context)->Release();
        info->device_context = nullptr;
    }
    if (info->device != nullptr) {
        static_cast<ID3D11Device*>(info->device)->Release();
        info->device = nullptr;
    }
    delete info;
}

void ReleaseCpuBufferDeleter(void* native_handle, int64_t, void*) noexcept {
    auto* buf = static_cast<uint8_t*>(native_handle);
    delete[] buf;
}

class DuplicationFrameGuard {
public:
    explicit DuplicationFrameGuard(IDXGIOutputDuplication* dup) noexcept : dup_(dup) {}
    ~DuplicationFrameGuard() noexcept {
        if (dup_ != nullptr) {
            dup_->ReleaseFrame();
        }
    }
    DuplicationFrameGuard(const DuplicationFrameGuard&) = delete;
    DuplicationFrameGuard& operator=(const DuplicationFrameGuard&) = delete;

private:
    IDXGIOutputDuplication* dup_ = nullptr;
};

class MappedSubresourceGuard {
public:
    MappedSubresourceGuard(ID3D11DeviceContext* ctx, ID3D11Resource* res, UINT sub) noexcept
        : ctx_(ctx), res_(res), sub_(sub) {}
    ~MappedSubresourceGuard() noexcept {
        if (ctx_ != nullptr && res_ != nullptr) {
            ctx_->Unmap(res_, sub_);
        }
    }
    MappedSubresourceGuard(const MappedSubresourceGuard&) = delete;
    MappedSubresourceGuard& operator=(const MappedSubresourceGuard&) = delete;

private:
    ID3D11DeviceContext* ctx_ = nullptr;
    ID3D11Resource* res_ = nullptr;
    UINT sub_ = 0;
};

/// BT.709 limited-range BGRA8 -> NV12 conversion for CPU staging fallback.
void ConvertBgraToNv12(const uint8_t* bgra,
                       uint32_t bgra_pitch,
                       uint32_t width,
                       uint32_t height,
                       uint8_t* nv12_dst) noexcept {
    uint8_t* y_plane = nv12_dst;
    uint8_t* uv_plane = nv12_dst + static_cast<std::size_t>(width) * static_cast<std::size_t>(height);

    for (uint32_t y = 0; y < height; ++y) {
        const uint8_t* row = bgra + static_cast<std::size_t>(y) * static_cast<std::size_t>(bgra_pitch);
        uint8_t* y_row = y_plane + static_cast<std::size_t>(y) * static_cast<std::size_t>(width);
        for (uint32_t x = 0; x < width; ++x) {
            const uint8_t* px = row + static_cast<std::size_t>(x) * 4U;
            const int b = px[0];
            const int g = px[1];
            const int r = px[2];
            const int luma = ((47 * r + 157 * g + 16 * b + 128) >> 8) + 16;
            y_row[x] = static_cast<uint8_t>(std::clamp(luma, 16, 235));
        }
    }

    const uint32_t uv_h = height / 2U;
    const uint32_t uv_w = width / 2U;
    for (uint32_t uy = 0; uy < uv_h; ++uy) {
        const uint8_t* row0 =
            bgra + static_cast<std::size_t>(uy * 2U) * static_cast<std::size_t>(bgra_pitch);
        const uint8_t* row1 =
            bgra + static_cast<std::size_t>(uy * 2U + 1U) * static_cast<std::size_t>(bgra_pitch);
        uint8_t* uv_row = uv_plane + static_cast<std::size_t>(uy) * static_cast<std::size_t>(width);
        for (uint32_t ux = 0; ux < uv_w; ++ux) {
            const std::size_t off0 = static_cast<std::size_t>(ux * 2U) * 4U;
            const std::size_t off1 = off0 + 4U;
            const int b = (row0[off0 + 0] + row0[off1 + 0] + row1[off0 + 0] + row1[off1 + 0] + 2) >> 2;
            const int g = (row0[off0 + 1] + row0[off1 + 1] + row1[off0 + 1] + row1[off1 + 1] + 2) >> 2;
            const int r = (row0[off0 + 2] + row0[off1 + 2] + row1[off0 + 2] + row1[off1 + 2] + 2) >> 2;
            const int u = ((-26 * r - 87 * g + 112 * b + 128) >> 8) + 128;
            const int v = ((112 * r - 102 * g - 10 * b + 128) >> 8) + 128;
            uv_row[ux * 2U + 0U] = static_cast<uint8_t>(std::clamp(u, 16, 240));
            uv_row[ux * 2U + 1U] = static_cast<uint8_t>(std::clamp(v, 16, 240));
        }
    }
}

std::string FormatHr(const char* op, HRESULT hr) {
    char buf[96]{};
    std::snprintf(buf, sizeof(buf), "%s failed (HRESULT=0x%08lx)", op, static_cast<unsigned long>(hr));
    return std::string(buf);
}

std::vector<DisplayDescriptor> EnumerateOutputsFromFactory(IDXGIFactory1* factory) {
    std::vector<DisplayDescriptor> descriptors;
    if (factory == nullptr) {
        return descriptors;
    }
    for (UINT ai = 0;; ++ai) {
        ComPtr<IDXGIAdapter1> cur_adapter;
        HRESULT hr = factory->EnumAdapters1(ai, &cur_adapter);
        if (hr == DXGI_ERROR_NOT_FOUND) {
            break;
        }
        if (FAILED(hr) || !cur_adapter) {
            continue;
        }
        for (UINT oi = 0;; ++oi) {
            ComPtr<IDXGIOutput> cur_output;
            hr = cur_adapter->EnumOutputs(oi, &cur_output);
            if (hr == DXGI_ERROR_NOT_FOUND) {
                break;
            }
            if (FAILED(hr) || !cur_output) {
                continue;
            }
            DXGI_OUTPUT_DESC desc{};
            if (FAILED(cur_output->GetDesc(&desc))) {
                continue;
            }
            const LONG w = desc.DesktopCoordinates.right - desc.DesktopCoordinates.left;
            const LONG h = desc.DesktopCoordinates.bottom - desc.DesktopCoordinates.top;

            DisplayDescriptor d{};
            d.id = WideToUtf8(desc.DeviceName);
            d.friendly_name = d.id;
            d.adapter_index = ai;
            d.output_index = oi;
            d.desktop_left = static_cast<int32_t>(desc.DesktopCoordinates.left);
            d.desktop_top = static_cast<int32_t>(desc.DesktopCoordinates.top);
            d.width = (w > 0) ? AlignEvenDimension(static_cast<uint32_t>(w)) : 0U;
            d.height = (h > 0) ? AlignEvenDimension(static_cast<uint32_t>(h)) : 0U;
            d.is_primary = (desc.DesktopCoordinates.left == 0 && desc.DesktopCoordinates.top == 0);
            d.is_attached = (desc.AttachedToDesktop != FALSE);
            descriptors.push_back(std::move(d));
        }
    }
    return descriptors;
}

} // namespace

struct DxgiVideoCapture::Impl {
    ComPtr<IDXGIFactory1> factory;
    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<IDXGIOutput1> output1;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGIOutputDuplication> duplication;
    ComPtr<ID3D11Texture2D> staging_texture;
    UINT staging_width = 0;
    UINT staging_height = 0;
    DXGI_FORMAT staging_format = DXGI_FORMAT_UNKNOWN;
    UINT adapter_vendor_id = 0;

    // Hardware cursor tracking & desktop frame caches (for mouse-only DXGI updates).
    CursorState cursor{};
    std::vector<uint8_t> pointer_shape_scratch;

    ComPtr<ID3D11Texture2D> cached_desktop_tex;
    UINT cached_desktop_w = 0;
    UINT cached_desktop_h = 0;
    DXGI_FORMAT cached_desktop_format = DXGI_FORMAT_UNKNOWN;

    ComPtr<ID3D11Texture2D> cursor_stage_tex;
    UINT cursor_stage_w = 0;
    UINT cursor_stage_h = 0;

    std::vector<uint8_t> cached_bgra;
    std::vector<uint8_t> composited_bgra;
    UINT cached_bgra_w = 0;
    UINT cached_bgra_h = 0;
    bool has_cached_desktop_bgra = false;

    void ResetFrameCaches() noexcept {
        cursor.Clear();
        cached_desktop_tex.Reset();
        cached_desktop_w = 0;
        cached_desktop_h = 0;
        cached_desktop_format = DXGI_FORMAT_UNKNOWN;
        cached_bgra.clear();
        composited_bgra.clear();
        cached_bgra_w = 0;
        cached_bgra_h = 0;
        has_cached_desktop_bgra = false;
    }

    void ReleaseDuplication() noexcept {
        duplication.Reset();
        ResetFrameCaches();
    }

    void ReleaseAll() noexcept {
        ResetFrameCaches();
        cursor_stage_tex.Reset();
        cursor_stage_w = 0;
        cursor_stage_h = 0;
        staging_texture.Reset();
        staging_width = 0;
        staging_height = 0;
        staging_format = DXGI_FORMAT_UNKNOWN;
        adapter_vendor_id = 0;
        duplication.Reset();
        context.Reset();
        device.Reset();
        output1.Reset();
        adapter.Reset();
        factory.Reset();
    }

    void UpdateCursorState(const DXGI_OUTDUPL_FRAME_INFO& info) {
        if (info.LastMouseUpdateTime.QuadPart != 0) {
            cursor.visible = (info.PointerPosition.Visible != FALSE);
            cursor.x = static_cast<int32_t>(info.PointerPosition.Position.x);
            cursor.y = static_cast<int32_t>(info.PointerPosition.Position.y);
        }
        if (info.PointerShapeBufferSize > 0 && duplication) {
            UINT buf_size = info.PointerShapeBufferSize;
            pointer_shape_scratch.resize(buf_size);
            UINT required_size = 0;
            DXGI_OUTDUPL_POINTER_SHAPE_INFO shape_info{};
            HRESULT hr = duplication->GetFramePointerShape(
                buf_size, pointer_shape_scratch.data(), &required_size, &shape_info);
            if (hr == DXGI_ERROR_MORE_DATA && required_size > buf_size) {
                buf_size = required_size;
                pointer_shape_scratch.resize(buf_size);
                hr = duplication->GetFramePointerShape(
                    buf_size, pointer_shape_scratch.data(), &required_size, &shape_info);
            }
            if (SUCCEEDED(hr) && required_size > 0 && required_size <= pointer_shape_scratch.size()) {
                cursor.shape_type = static_cast<uint32_t>(shape_info.Type);
                cursor.width = static_cast<uint32_t>(shape_info.Width);
                cursor.height = static_cast<uint32_t>(shape_info.Height);
                cursor.pitch = static_cast<uint32_t>(shape_info.Pitch);
                cursor.shape_bytes.assign(
                    pointer_shape_scratch.begin(),
                    pointer_shape_scratch.begin() + static_cast<std::ptrdiff_t>(required_size));
            }
        }
    }

    bool EnsureCachedDesktopTexture(UINT width, UINT height, DXGI_FORMAT format,
                                    const D3D11_TEXTURE2D_DESC& src_desc) {
        if (cached_desktop_tex && cached_desktop_w == width && cached_desktop_h == height &&
            cached_desktop_format == format) {
            return true;
        }
        cached_desktop_tex.Reset();
        D3D11_TEXTURE2D_DESC desc = src_desc;
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = 0;
        desc.MiscFlags = 0;
        if (FAILED(device->CreateTexture2D(&desc, nullptr, &cached_desktop_tex)) ||
            !cached_desktop_tex) {
            cached_desktop_w = 0;
            cached_desktop_h = 0;
            cached_desktop_format = DXGI_FORMAT_UNKNOWN;
            return false;
        }
        cached_desktop_w = width;
        cached_desktop_h = height;
        cached_desktop_format = format;
        return true;
    }

    bool EnsureCursorStageTexture(UINT min_w, UINT min_h) {
        if (cursor_stage_tex && cursor_stage_w >= min_w && cursor_stage_h >= min_h) {
            return true;
        }
        cursor_stage_tex.Reset();
        const UINT alloc_w = std::max<UINT>(128U, min_w);
        const UINT alloc_h = std::max<UINT>(128U, min_h);
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = alloc_w;
        desc.Height = alloc_h;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE;
        desc.MiscFlags = 0;
        if (FAILED(device->CreateTexture2D(&desc, nullptr, &cursor_stage_tex)) ||
            !cursor_stage_tex) {
            cursor_stage_w = 0;
            cursor_stage_h = 0;
            return false;
        }
        cursor_stage_w = alloc_w;
        cursor_stage_h = alloc_h;
        return true;
    }

    void CompositeCursorOnGpuTexture(ID3D11Texture2D* owned_tex,
                                     UINT frame_w,
                                     UINT frame_h,
                                     DXGI_FORMAT format) {
        if (format != DXGI_FORMAT_B8G8R8A8_UNORM || owned_tex == nullptr) {
            return;
        }
        const CursorRect rect = ComputeClippedCursorRect(cursor, frame_w, frame_h);
        if (rect.empty()) {
            return;
        }
        const UINT rw = rect.width();
        const UINT rh = rect.height();
        if (!EnsureCursorStageTexture(rw, rh)) {
            return;
        }

        D3D11_BOX src_box{};
        src_box.left = static_cast<UINT>(rect.left);
        src_box.top = static_cast<UINT>(rect.top);
        src_box.front = 0;
        src_box.right = static_cast<UINT>(rect.right);
        src_box.bottom = static_cast<UINT>(rect.bottom);
        src_box.back = 1;
        context->CopySubresourceRegion(
            cursor_stage_tex.Get(), 0, 0, 0, 0, owned_tex, 0, &src_box);

        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context->Map(cursor_stage_tex.Get(), 0, D3D11_MAP_READ_WRITE, 0, &mapped))) {
            return;
        }
        const bool modified = CompositeCursorOnBgra(cursor,
                                                    static_cast<uint8_t*>(mapped.pData),
                                                    rw,
                                                    rh,
                                                    mapped.RowPitch,
                                                    rect.left,
                                                    rect.top);
        context->Unmap(cursor_stage_tex.Get(), 0);
        if (modified) {
            D3D11_BOX stage_box{};
            stage_box.left = 0;
            stage_box.top = 0;
            stage_box.front = 0;
            stage_box.right = rw;
            stage_box.bottom = rh;
            stage_box.back = 1;
            context->CopySubresourceRegion(owned_tex,
                                           0,
                                           static_cast<UINT>(rect.left),
                                           static_cast<UINT>(rect.top),
                                           0,
                                           cursor_stage_tex.Get(),
                                           0,
                                           &stage_box);
        }
    }

    bool EnumerateAndSelect(const std::string& requested_id,
                            DisplayDescriptor& out_selected,
                            std::string& error_out) {
        factory.Reset();
        adapter.Reset();
        output1.Reset();

        HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
        if (FAILED(hr) || !factory) {
            error_out = FormatHr("CreateDXGIFactory1", hr);
            return false;
        }

        std::vector<DisplayDescriptor> descriptors = EnumerateOutputsFromFactory(factory.Get());

        const DisplaySelectionResult sel = SelectDisplayTarget(descriptors, requested_id);
        if (!sel.found) {
            error_out = sel.reason;
            return false;
        }

        ComPtr<IDXGIAdapter1> chosen_adapter;
        hr = factory->EnumAdapters1(sel.display.adapter_index, &chosen_adapter);
        if (FAILED(hr) || !chosen_adapter) {
            error_out = FormatHr("EnumAdapters1(selected)", hr);
            return false;
        }
        ComPtr<IDXGIOutput> chosen_output;
        hr = chosen_adapter->EnumOutputs(sel.display.output_index, &chosen_output);
        if (FAILED(hr) || !chosen_output) {
            error_out = FormatHr("EnumOutputs(selected)", hr);
            return false;
        }
        ComPtr<IDXGIOutput1> chosen_output1;
        hr = chosen_output.As(&chosen_output1);
        if (FAILED(hr) || !chosen_output1) {
            error_out = FormatHr("QueryInterface(IDXGIOutput1)", hr);
            return false;
        }

        DXGI_ADAPTER_DESC1 adapter_desc{};
        adapter_vendor_id = 0;
        if (SUCCEEDED(chosen_adapter->GetDesc1(&adapter_desc))) {
            adapter_vendor_id = adapter_desc.VendorId;
        }

        adapter = std::move(chosen_adapter);
        output1 = std::move(chosen_output1);
        out_selected = sel.display;
        return true;
    }

    bool CreateD3DDevice(std::string& error_out) {
        device.Reset();
        context.Reset();
        staging_texture.Reset();
        staging_width = 0;
        staging_height = 0;
        staging_format = DXGI_FORMAT_UNKNOWN;

        const D3D_FEATURE_LEVEL levels[] = {
            D3D_FEATURE_LEVEL_11_1,
            D3D_FEATURE_LEVEL_11_0,
        };
        D3D_FEATURE_LEVEL chosen_level = D3D_FEATURE_LEVEL_11_0;

        UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT;
        HRESULT hr = D3D11CreateDevice(adapter.Get(),
                                       D3D_DRIVER_TYPE_UNKNOWN,
                                       nullptr,
                                       flags,
                                       levels,
                                       static_cast<UINT>(std::size(levels)),
                                       D3D11_SDK_VERSION,
                                       &device,
                                       &chosen_level,
                                       &context);
        if (FAILED(hr)) {
            flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
            hr = D3D11CreateDevice(adapter.Get(),
                                   D3D_DRIVER_TYPE_UNKNOWN,
                                   nullptr,
                                   flags,
                                   levels,
                                   static_cast<UINT>(std::size(levels)),
                                   D3D11_SDK_VERSION,
                                   &device,
                                   &chosen_level,
                                   &context);
        }
        if (FAILED(hr) || !device || !context) {
            error_out = FormatHr("D3D11CreateDevice", hr);
            return false;
        }

        ComPtr<ID3D11Multithread> mt;
        if (SUCCEEDED(device.As(&mt)) && mt) {
            mt->SetMultithreadProtected(TRUE);
        }
        return true;
    }

    bool CreateDuplication(std::string& error_out) {
        duplication.Reset();
        if (!output1 || !device) {
            error_out = "DXGI output or D3D11 device is null";
            return false;
        }
        const HRESULT hr = output1->DuplicateOutput(device.Get(), &duplication);
        if (FAILED(hr) || !duplication) {
            error_out = FormatHr("IDXGIOutput1::DuplicateOutput", hr);
            return false;
        }
        return true;
    }

    bool EnsureStagingTexture(UINT width, UINT height, DXGI_FORMAT format, std::string& error_out) {
        if (staging_texture && staging_width == width && staging_height == height &&
            staging_format == format) {
            return true;
        }
        staging_texture.Reset();

        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        desc.MiscFlags = 0;

        const HRESULT hr = device->CreateTexture2D(&desc, nullptr, &staging_texture);
        if (FAILED(hr) || !staging_texture) {
            error_out = FormatHr("CreateTexture2D(staging)", hr);
            return false;
        }
        staging_width = width;
        staging_height = height;
        staging_format = format;
        return true;
    }
};

DxgiVideoCapture::DxgiVideoCapture(DxgiVideoCaptureOptions options)
    : impl_(std::make_unique<Impl>()),
      options_(std::move(options)),
      recovery_(options_.recovery),
      cpu_fallback_(options_.force_shm) {}

DxgiVideoCapture::~DxgiVideoCapture() {
    Stop();
}

void DxgiVideoCapture::SetCpuFallback(bool enabled) noexcept {
    cpu_fallback_.store(enabled, std::memory_order_release);
}

void DxgiVideoCapture::SetDisplayId(std::string display_id) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    options_.display_id = std::move(display_id);
}

void DxgiVideoCapture::SetForceShm(bool force_shm) noexcept {
    options_.force_shm = force_shm;
    cpu_fallback_.store(force_shm, std::memory_order_release);
}

bool DxgiVideoCapture::Initialize(const core::DisplayTarget& target) {
    Stop();

    {
        std::lock_guard<std::mutex> lock(wait_mutex_);
        stopping_ = false;
    }
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        recovery_.Reset();
        if (!target.id.empty() && options_.display_id.empty()) {
            options_.display_id = target.id;
        }
    }
    {
        std::lock_guard<std::mutex> lock(error_mutex_);
        last_error_.clear();
    }

    zero_copy_frames_.store(0, std::memory_order_release);
    cpu_fallback_frames_.store(0, std::memory_order_release);
    dropped_frames_.store(0, std::memory_order_release);
    last_capture_work_us_.store(0, std::memory_order_release);
    cpu_fallback_.store(options_.force_shm, std::memory_order_release);

    std::string err;
    DisplayDescriptor selected{};
    std::string requested;
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        requested = options_.display_id;
    }

    if (!impl_->EnumerateAndSelect(requested, selected, err) ||
        !impl_->CreateD3DDevice(err) ||
        !impl_->CreateDuplication(err)) {
        impl_->ReleaseAll();
        std::lock_guard<std::mutex> lock(error_mutex_);
        last_error_ = err;
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        active_display_ = selected;
    }
    initialized_.store(true, std::memory_order_release);
    return true;
}

bool DxgiVideoCapture::AcquireFrame(core::GpuFrame& out_frame, uint32_t timeout_ms) {
    out_frame.Reset();
    if (!initialized_.load(std::memory_order_acquire) || !impl_) {
        return false;
    }

    struct AcquireGuard {
        std::mutex& mu;
        std::condition_variable& cv;
        uint32_t& count;
        ~AcquireGuard() noexcept {
            std::lock_guard<std::mutex> lock(mu);
            if (count > 0) {
                --count;
            }
            if (count == 0) {
                cv.notify_all();
            }
        }
    };
    {
        std::lock_guard<std::mutex> lock(wait_mutex_);
        if (stopping_) {
            return false;
        }
        ++active_acquires_;
    }
    AcquireGuard acquire_guard{wait_mutex_, acquire_done_cv_, active_acquires_};

    auto handle_failure = [&](HRESULT hr) -> bool {
        const DxgiAcquireOutcome outcome = ClassifyDxgiHresult(static_cast<uint32_t>(hr));
        if (outcome == DxgiAcquireOutcome::kWaitTimeout) {
            return false;
        }

        DxgiRecoveryDecision decision{};
        std::string requested_id;
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            decision = recovery_.OnAcquireOutcome(outcome, core::NowUs());
            requested_id = options_.display_id;
        }

        if (decision.action == DxgiRecoveryAction::kEscalateFatal) {
            std::lock_guard<std::mutex> lock(error_mutex_);
            last_error_ = "DXGI recovery exhausted max retries";
            return false;
        }

        if (decision.should_wait) {
            const uint64_t now_us = core::NowUs();
            if (decision.next_retry_allowed_us > now_us) {
                const uint64_t wait_us = std::min<uint64_t>(
                    decision.next_retry_allowed_us - now_us, 50000ULL);
                std::unique_lock<std::mutex> wlock(wait_mutex_);
                wait_cv_.wait_for(wlock,
                                  std::chrono::microseconds(wait_us),
                                  [this]() { return stopping_; });
            }
            return false;
        }

        std::string reinit_err;
        bool ok = false;
        if (decision.action == DxgiRecoveryAction::kRebuildDevice) {
            impl_->ReleaseAll();
            DisplayDescriptor reselected{};
            ok = impl_->EnumerateAndSelect(requested_id, reselected, reinit_err) &&
                 impl_->CreateD3DDevice(reinit_err) &&
                 impl_->CreateDuplication(reinit_err);
            if (ok) {
                std::lock_guard<std::mutex> lock(state_mutex_);
                active_display_ = reselected;
            }
        } else if (decision.action == DxgiRecoveryAction::kReinitDuplication) {
            impl_->ReleaseDuplication();
            ok = impl_->CreateDuplication(reinit_err);
        }

        if (!ok) {
            std::lock_guard<std::mutex> lock(error_mutex_);
            last_error_ = reinit_err.empty() ? FormatHr("DXGI recovery", hr) : reinit_err;
        }
        return false;
    };

    if (!impl_->duplication) {
        return handle_failure(static_cast<HRESULT>(kDxgiHrAccessLost));
    }

    DXGI_OUTDUPL_FRAME_INFO frame_info{};
    ComPtr<IDXGIResource> desktop_resource;
    const HRESULT hr = impl_->duplication->AcquireNextFrame(
        timeout_ms, &frame_info, &desktop_resource);
    if (FAILED(hr)) {
        return handle_failure(hr);
    }

    // Release duplication frame deterministically on all exit paths so desktop compositor
    // never stalls while downstream threads encode or queue the copied texture.
    DuplicationFrameGuard frame_guard(impl_->duplication.Get());

    const bool desktop_updated =
        (frame_info.LastPresentTime.QuadPart != 0 && desktop_resource != nullptr);
    const bool mouse_updated =
        (frame_info.LastMouseUpdateTime.QuadPart != 0 || frame_info.PointerShapeBufferSize > 0);

    // Always pull hardware cursor position/shape before checking desktop_updated so
    // cursor-only frames and initial frame shapes are never lost.
    impl_->UpdateCursorState(frame_info);

    if (!desktop_updated && !mouse_updated) {
        return false;
    }

    const uint64_t work_t0 = core::NowUs();
    const bool use_cpu = cpu_fallback_.load(std::memory_order_acquire);

    ComPtr<ID3D11Texture2D> src_tex;
    D3D11_TEXTURE2D_DESC src_desc{};
    uint32_t frame_w = 0;
    uint32_t frame_h = 0;

    if (desktop_updated) {
        const HRESULT qi_hr = desktop_resource.As(&src_tex);
        if (FAILED(qi_hr) || !src_tex) {
            std::lock_guard<std::mutex> lock(error_mutex_);
            last_error_ = FormatHr("QueryInterface(ID3D11Texture2D)", qi_hr);
            return false;
        }
        src_tex->GetDesc(&src_desc);
        frame_w = AlignEvenDimension(src_desc.Width);
        frame_h = AlignEvenDimension(src_desc.Height);
        if (!HasValidDisplayDimensions(frame_w, frame_h)) {
            return false;
        }
    } else {
        if (use_cpu) {
            if (!impl_->has_cached_desktop_bgra) {
                return false;
            }
            frame_w = impl_->cached_bgra_w;
            frame_h = impl_->cached_bgra_h;
            src_desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        } else {
            if (!impl_->cached_desktop_tex) {
                return false;
            }
            impl_->cached_desktop_tex->GetDesc(&src_desc);
            frame_w = impl_->cached_desktop_w;
            frame_h = impl_->cached_desktop_h;
        }
    }

    const uint64_t pts_us = core::NowUs();
    const uint64_t frame_id = frame_id_counter_.fetch_add(1, std::memory_order_relaxed) + 1ULL;

    if (!use_cpu) {
        if (desktop_updated) {
            if (!impl_->EnsureCachedDesktopTexture(frame_w, frame_h, src_desc.Format, src_desc)) {
                std::lock_guard<std::mutex> lock(error_mutex_);
                last_error_ = "CreateTexture2D(cached_desktop) failed";
                return false;
            }
            D3D11_BOX src_box{};
            src_box.left = 0;
            src_box.top = 0;
            src_box.front = 0;
            src_box.right = frame_w;
            src_box.bottom = frame_h;
            src_box.back = 1;
            impl_->context->CopySubresourceRegion(
                impl_->cached_desktop_tex.Get(), 0, 0, 0, 0, src_tex.Get(), 0, &src_box);
        }

        D3D11_TEXTURE2D_DESC copy_desc = src_desc;
        copy_desc.Width = frame_w;
        copy_desc.Height = frame_h;
        copy_desc.MipLevels = 1;
        copy_desc.ArraySize = 1;
        copy_desc.SampleDesc.Count = 1;
        copy_desc.Usage = D3D11_USAGE_DEFAULT;
        copy_desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        copy_desc.CPUAccessFlags = 0;
        copy_desc.MiscFlags = 0;

        ComPtr<ID3D11Texture2D> owned_tex;
        HRESULT create_hr = impl_->device->CreateTexture2D(&copy_desc, nullptr, &owned_tex);
        if (FAILED(create_hr) || !owned_tex) {
            copy_desc.BindFlags = 0;
            create_hr = impl_->device->CreateTexture2D(&copy_desc, nullptr, &owned_tex);
        }
        if (FAILED(create_hr) || !owned_tex) {
            std::lock_guard<std::mutex> lock(error_mutex_);
            last_error_ = FormatHr("CreateTexture2D(zero-copy)", create_hr);
            return false;
        }

        impl_->context->CopyResource(owned_tex.Get(), impl_->cached_desktop_tex.Get());
        impl_->CompositeCursorOnGpuTexture(owned_tex.Get(), frame_w, frame_h, src_desc.Format);

        auto* info = new codec::D3D11FrameInfo{};
        info->texture = owned_tex.Detach();
        info->device = impl_->device.Get();
        impl_->device->AddRef();
        info->device_context = impl_->context.Get();
        impl_->context->AddRef();
        info->array_slice = 0;
        info->adapter_vendor_id = impl_->adapter_vendor_id;
        info->surface_format = (src_desc.Format == DXGI_FORMAT_NV12)
                                   ? codec::D3D11SurfaceFormat::kNv12
                                   : codec::D3D11SurfaceFormat::kBgra8;

        out_frame.native_handle = info;
        out_frame.native_fd = -1;
        out_frame.pts_us = pts_us;
        out_frame.frame_id = frame_id;
        out_frame.width = frame_w;
        out_frame.height = frame_h;
        out_frame.stride = 0;
        out_frame.data_size = sizeof(codec::D3D11FrameInfo);
        out_frame.format = core::PixelFormat::kD3D11;
        out_frame.is_zero_copy = true;
        out_frame.deleter = &ReleaseD3D11FrameDeleter;
        out_frame.deleter_context = nullptr;

        zero_copy_frames_.fetch_add(1, std::memory_order_relaxed);
    } else {
        const std::size_t nv12_size =
            static_cast<std::size_t>(frame_w) * static_cast<std::size_t>(frame_h) * 3U / 2U;
        auto* nv12_buf = new uint8_t[nv12_size];

        if (desktop_updated && src_desc.Format == DXGI_FORMAT_NV12) {
            std::string stage_err;
            if (!impl_->EnsureStagingTexture(
                    src_desc.Width, src_desc.Height, src_desc.Format, stage_err)) {
                delete[] nv12_buf;
                std::lock_guard<std::mutex> lock(error_mutex_);
                last_error_ = stage_err;
                return false;
            }
            impl_->context->CopyResource(impl_->staging_texture.Get(), src_tex.Get());

            D3D11_MAPPED_SUBRESOURCE mapped{};
            const HRESULT map_hr = impl_->context->Map(
                impl_->staging_texture.Get(), 0, D3D11_MAP_READ, 0, &mapped);
            if (FAILED(map_hr)) {
                delete[] nv12_buf;
                std::lock_guard<std::mutex> lock(error_mutex_);
                last_error_ = FormatHr("ID3D11DeviceContext::Map", map_hr);
                return false;
            }
            MappedSubresourceGuard unmap_guard(impl_->context.Get(), impl_->staging_texture.Get(), 0);
            const auto* src_bytes = static_cast<const uint8_t*>(mapped.pData);
            for (uint32_t y = 0; y < frame_h; ++y) {
                std::memcpy(nv12_buf + static_cast<std::size_t>(y) * frame_w,
                            src_bytes + static_cast<std::size_t>(y) * mapped.RowPitch,
                            frame_w);
            }
            const uint8_t* src_uv =
                src_bytes + static_cast<std::size_t>(src_desc.Height) * mapped.RowPitch;
            uint8_t* dst_uv = nv12_buf + static_cast<std::size_t>(frame_w) * frame_h;
            for (uint32_t y = 0; y < frame_h / 2U; ++y) {
                std::memcpy(dst_uv + static_cast<std::size_t>(y) * frame_w,
                            src_uv + static_cast<std::size_t>(y) * mapped.RowPitch,
                            frame_w);
            }
        } else {
            const std::size_t row_bytes = static_cast<std::size_t>(frame_w) * 4U;
            const std::size_t bgra_size = row_bytes * static_cast<std::size_t>(frame_h);

            if (desktop_updated) {
                std::string stage_err;
                if (!impl_->EnsureStagingTexture(
                        src_desc.Width, src_desc.Height, src_desc.Format, stage_err)) {
                    delete[] nv12_buf;
                    std::lock_guard<std::mutex> lock(error_mutex_);
                    last_error_ = stage_err;
                    return false;
                }
                impl_->context->CopyResource(impl_->staging_texture.Get(), src_tex.Get());

                D3D11_MAPPED_SUBRESOURCE mapped{};
                const HRESULT map_hr = impl_->context->Map(
                    impl_->staging_texture.Get(), 0, D3D11_MAP_READ, 0, &mapped);
                if (FAILED(map_hr)) {
                    delete[] nv12_buf;
                    std::lock_guard<std::mutex> lock(error_mutex_);
                    last_error_ = FormatHr("ID3D11DeviceContext::Map", map_hr);
                    return false;
                }
                MappedSubresourceGuard unmap_guard(
                    impl_->context.Get(), impl_->staging_texture.Get(), 0);

                impl_->cached_bgra.resize(bgra_size);
                const auto* src_bytes = static_cast<const uint8_t*>(mapped.pData);
                for (uint32_t y = 0; y < frame_h; ++y) {
                    std::memcpy(impl_->cached_bgra.data() + static_cast<std::size_t>(y) * row_bytes,
                                src_bytes + static_cast<std::size_t>(y) * mapped.RowPitch,
                                row_bytes);
                }
                impl_->cached_bgra_w = frame_w;
                impl_->cached_bgra_h = frame_h;
                impl_->has_cached_desktop_bgra = true;
            }

            if (!impl_->has_cached_desktop_bgra) {
                delete[] nv12_buf;
                return false;
            }

            // Composite cursor onto a scratch copy so cursor trails never bake into cached_bgra.
            impl_->composited_bgra = impl_->cached_bgra;
            (void)CompositeCursorOnBgra(impl_->cursor,
                                        impl_->composited_bgra.data(),
                                        frame_w,
                                        frame_h,
                                        static_cast<uint32_t>(row_bytes));
            ConvertBgraToNv12(impl_->composited_bgra.data(),
                              static_cast<uint32_t>(row_bytes),
                              frame_w,
                              frame_h,
                              nv12_buf);
        }

        out_frame.native_handle = nv12_buf;
        out_frame.native_fd = -1;
        out_frame.pts_us = pts_us;
        out_frame.frame_id = frame_id;
        out_frame.width = frame_w;
        out_frame.height = frame_h;
        out_frame.stride = frame_w;
        out_frame.data_size = nv12_size;
        out_frame.format = core::PixelFormat::kNv12;
        out_frame.is_zero_copy = false;
        out_frame.deleter = &ReleaseCpuBufferDeleter;
        out_frame.deleter_context = nullptr;

        cpu_fallback_frames_.fetch_add(1, std::memory_order_relaxed);
    }

    last_capture_work_us_.store(core::NowUs() - work_t0, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        recovery_.RecordFrameSuccess();
    }
    return true;
}

void DxgiVideoCapture::ReleaseFrame(const core::GpuFrame& frame) {
    // Ownership is managed by GpuFrame's noexcept RAII deleter.
    (void)frame;
}

void DxgiVideoCapture::Stop() noexcept {
    {
        std::unique_lock<std::mutex> lock(wait_mutex_);
        stopping_ = true;
        wait_cv_.notify_all();
        initialized_.store(false, std::memory_order_release);
        // Wait for any in-flight AcquireFrame() to exit before releasing DXGI/D3D11 COM objects
        // so Stop() never races with AcquireNextFrame()/CopySubresourceRegion().
        acquire_done_cv_.wait(lock, [this]() { return active_acquires_ == 0; });
    }
    if (impl_) {
        impl_->ReleaseAll();
    }
}

DxgiVideoStats DxgiVideoCapture::Stats() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    const DxgiRecoverySnapshot rec = recovery_.Snapshot();
    return DxgiVideoStats{
        .zero_copy_frames = zero_copy_frames_.load(std::memory_order_acquire),
        .cpu_fallback_frames = cpu_fallback_frames_.load(std::memory_order_acquire),
        .dropped_frames = dropped_frames_.load(std::memory_order_acquire),
        .access_lost_count = rec.total_access_lost,
        .device_removed_count = rec.total_device_removed,
        .device_reset_count = rec.total_device_reset,
        .reinit_count = rec.total_reinit_attempts,
        .width = active_display_.width,
        .height = active_display_.height,
        .cpu_fallback_active = cpu_fallback_.load(std::memory_order_acquire),
        .active_display_id = active_display_.id,
    };
}

std::string DxgiVideoCapture::last_error() const {
    std::lock_guard<std::mutex> lock(error_mutex_);
    return last_error_;
}

std::vector<DisplayDescriptor> EnumerateDxgiDisplays() {
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || !factory) {
        return {};
    }
    return EnumerateOutputsFromFactory(factory.Get());
}

} // namespace ghostdmi::platform::win_cap

#endif // _WIN32
