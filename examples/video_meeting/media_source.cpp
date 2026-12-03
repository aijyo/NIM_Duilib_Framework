#include "media_source.h"

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <mmsystem.h>
#include <shobjidl.h>
#include <strmif.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <list>
#include <random>

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mf.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "winmm.lib")

namespace meeting_media {
namespace {

using Microsoft::WRL::ComPtr;

std::wstring FileNameOnly(const std::wstring& path) {
    size_t pos = path.find_last_of(L"\\/");
    return (pos == std::wstring::npos) ? path : path.substr(pos + 1);
}

bool IsSupportedVideoExtension(const std::wstring& path) {
    size_t dot = path.find_last_of(L'.');
    if (dot == std::wstring::npos) return false;
    std::wstring ext = path.substr(dot);
    for (wchar_t& c : ext) c = static_cast<wchar_t>(towlower(c));
    return ext == L".mp4" || ext == L".mov" || ext == L".mkv" ||
           ext == L".wmv" || ext == L".avi" || ext == L".m4v" || ext == L".asf";
}

void ScanFolderLevel(const std::wstring& dir, int depth, std::vector<std::wstring>& out) {
    if (dir.empty() || depth < 0 || out.size() >= 256) return;
    std::wstring pattern = dir;
    if (pattern.back() != L'\\' && pattern.back() != L'/') pattern.push_back(L'\\');
    std::wstring base = pattern;
    pattern += L"*";

    WIN32_FIND_DATAW fd = {};
    HANDLE h = ::FindFirstFileW(pattern.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        std::wstring full = base + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth > 0) ScanFolderLevel(full, depth - 1, out);
        } else if (IsSupportedVideoExtension(full)) {
            out.push_back(std::move(full));
            if (out.size() >= 256) break;
        }
    } while (::FindNextFileW(h, &fd));
    ::FindClose(h);
}

// Pointer-stable waveOut PCM player with smooth backpressure (never drops audio frames).
class SimpleWaveOutPlayer {
public:
    ~SimpleWaveOutPlayer() { Close(); }

    bool Open(int channels, int sample_rate, int bits_per_sample) {
        Close();
        if (channels <= 0 || sample_rate <= 0 || bits_per_sample <= 0) return false;
        WAVEFORMATEX wfx = {};
        wfx.wFormatTag = WAVE_FORMAT_PCM;
        wfx.nChannels = static_cast<WORD>(channels);
        wfx.nSamplesPerSec = static_cast<DWORD>(sample_rate);
        wfx.wBitsPerSample = static_cast<WORD>(bits_per_sample);
        wfx.nBlockAlign = static_cast<WORD>(channels * (bits_per_sample / 8));
        wfx.nAvgBytesPerSec = wfx.nSamplesPerSec * wfx.nBlockAlign;

        if (::waveOutOpen(&hwo_, WAVE_MAPPER, &wfx, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
            hwo_ = nullptr;
            return false;
        }
        avg_bytes_per_sec_ = static_cast<double>(wfx.nAvgBytesPerSec);
        was_muted_ = false;
        queued_bytes_ = 0;
        return true;
    }

    void Close() {
        if (hwo_) {
            ::waveOutReset(hwo_);
            for (auto& slot : slots_) {
                if (slot.prepared) {
                    ::waveOutUnprepareHeader(hwo_, &slot.hdr, sizeof(WAVEHDR));
                    slot.prepared = false;
                }
            }
            ::waveOutClose(hwo_);
            hwo_ = nullptr;
        }
        slots_.clear();
        queued_bytes_ = 0;
        was_muted_ = false;
    }

    void ResetStream() {
        if (!hwo_) return;
        ::waveOutReset(hwo_);
        ReclaimDone();
    }

    void MuteResetIfNeeded() {
        if (!hwo_ || was_muted_) return;
        ::waveOutReset(hwo_);
        ReclaimDone();
        was_muted_ = true;
    }

    void ReclaimDone() {
        if (!hwo_) return;
        for (auto it = slots_.begin(); it != slots_.end();) {
            if (it->prepared && (it->hdr.dwFlags & WHDR_DONE)) {
                ::waveOutUnprepareHeader(hwo_, &it->hdr, sizeof(WAVEHDR));
                it->prepared = false;
                if (queued_bytes_ >= it->data.size()) {
                    queued_bytes_ -= it->data.size();
                } else {
                    queued_bytes_ = 0;
                }
                it = slots_.erase(it);
            } else {
                ++it;
            }
        }
    }

    double QueuedMs() {
        ReclaimDone();
        if (avg_bytes_per_sec_ <= 0.0) return 0.0;
        return (static_cast<double>(queued_bytes_) * 1000.0) / avg_bytes_per_sec_;
    }

    void SubmitPcm(const uint8_t* data, size_t bytes) {
        if (!hwo_ || !data || bytes == 0) return;
        ReclaimDone();
        was_muted_ = false;

        slots_.emplace_back();
        Slot& back = slots_.back();
        back.data.assign(data, data + bytes);
        back.hdr.lpData = reinterpret_cast<LPSTR>(back.data.data());
        back.hdr.dwBufferLength = static_cast<DWORD>(back.data.size());
        if (::waveOutPrepareHeader(hwo_, &back.hdr, sizeof(WAVEHDR)) == MMSYSERR_NOERROR) {
            back.prepared = true;
            queued_bytes_ += back.data.size();
            ::waveOutWrite(hwo_, &back.hdr, sizeof(WAVEHDR));
        } else {
            slots_.pop_back();
        }
    }

private:
    struct Slot {
        std::vector<uint8_t> data;
        WAVEHDR hdr = {};
        bool prepared = false;
    };
    HWAVEOUT hwo_ = nullptr;
    double avg_bytes_per_sec_ = 0.0;
    size_t queued_bytes_ = 0;
    bool was_muted_ = false;
    std::list<Slot> slots_;
};

struct DecodedVideoParams {
    GUID subtype = MFVideoFormat_NV12;
    int coded_width = 0;
    int coded_height = 0;
    int display_width = 0;
    int display_height = 0;
    int default_stride = 0;
    bool bottom_up = false;
};

// Reads current video geometry/stride WITHOUT calling SetCurrentMediaType
// (critical when MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED fires mid-stream).
bool RefreshVideoParamsFromCurrentType(IMFSourceReader* reader, DecodedVideoParams& out_params) {
    ComPtr<IMFMediaType> actual;
    if (FAILED(reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, actual.GetAddressOf())) || !actual) {
        return false;
    }

    GUID fmt = GUID_NULL;
    actual->GetGUID(MF_MT_SUBTYPE, &fmt);
    UINT32 w = 0, h = 0;
    if (FAILED(::MFGetAttributeSize(actual.Get(), MF_MT_FRAME_SIZE, &w, &h)) || w == 0 || h == 0) {
        return false;
    }

    out_params.subtype = fmt;
    out_params.coded_width = static_cast<int>(w);
    out_params.coded_height = static_cast<int>(h);
    out_params.display_width = out_params.coded_width;
    out_params.display_height = out_params.coded_height;

    MFVideoArea aperture = {};
    UINT32 cb_area = 0;
    if (SUCCEEDED(actual->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE,
                                  reinterpret_cast<UINT8*>(&aperture),
                                  sizeof(aperture), &cb_area)) &&
        cb_area == sizeof(aperture) &&
        aperture.Area.cx > 0 && aperture.Area.cy > 0 &&
        aperture.Area.cx <= static_cast<LONG>(w) &&
        aperture.Area.cy <= static_cast<LONG>(h)) {
        out_params.display_width = static_cast<int>(aperture.Area.cx);
        out_params.display_height = static_cast<int>(aperture.Area.cy);
    }

    LONG default_stride = 0;
    UINT32 stride_u32 = 0;
    if (SUCCEEDED(actual->GetUINT32(MF_MT_DEFAULT_STRIDE, &stride_u32))) {
        default_stride = static_cast<LONG>(stride_u32);
    } else {
        ::MFGetStrideForBitmapInfoHeader(fmt.Data1, w, &default_stride);
    }
    if (default_stride == 0) {
        default_stride = (fmt == MFVideoFormat_NV12) ? static_cast<LONG>(w) : static_cast<LONG>(w * 4);
    }
    out_params.bottom_up = (default_stride < 0);
    out_params.default_stride = std::abs(default_stride);
    return true;
}

bool ConfigureVideoOutputType(IMFSourceReader* reader, DecodedVideoParams& out_params) {
    // Prefer NV12 so GPU shader pipeline (DCC / RAISR) works directly on the Y plane.
    const GUID preferred[] = {MFVideoFormat_NV12, MFVideoFormat_RGB32};
    for (const GUID& fmt : preferred) {
        ComPtr<IMFMediaType> type;
        if (FAILED(::MFCreateMediaType(type.GetAddressOf()))) continue;
        type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        type->SetGUID(MF_MT_SUBTYPE, fmt);
        if (SUCCEEDED(reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, type.Get()))) {
            if (RefreshVideoParamsFromCurrentType(reader, out_params)) {
                return true;
            }
        }
    }
    return false;
}

// Bounds software H.264/HEVC decoder worker threads & lookahead buffering per IMFSourceReader.
// Without this, msmpeg2vdec.dll spawns up to 16 worker threads + multi-frame parallel DPB
// per video (~50-60 MB & 16 threads per tile -> 144+ threads & ~500 MB for 9 tiles).
void ConfigureLowMemoryDecoder(IMFSourceReader* reader) {
    if (!reader) return;
    // CODECAPI_AVDecNumWorkerThreads = {9561C3E8-EA9E-4435-9B1E-A93E691894D8}
    static const GUID kAVDecNumWorkerThreads = {
        0x9561c3e8, 0xea9e, 0x4435, {0x9b, 0x1e, 0xa9, 0x3e, 0x69, 0x18, 0x94, 0xd8}};
    // CODECAPI_AVLowLatencyMode = {9C27891A-ED7A-40E1-88E8-B22727A024EE}
    static const GUID kAVLowLatencyMode = {
        0x9c27891a, 0xed7a, 0x40e1, {0x88, 0xe8, 0xb2, 0x27, 0x27, 0xa0, 0x24, 0xee}};

    ComPtr<ICodecAPI> codec_api;
    if (SUCCEEDED(reader->GetServiceForStream(MF_SOURCE_READER_FIRST_VIDEO_STREAM,
                                              GUID_NULL,
                                              IID_PPV_ARGS(codec_api.GetAddressOf()))) && codec_api) {
        VARIANT threads_var;
        VariantInit(&threads_var);
        threads_var.vt = VT_UI4;
        threads_var.ulVal = 1;
        codec_api->SetValue(&kAVDecNumWorkerThreads, &threads_var);

        VARIANT low_lat_var;
        VariantInit(&low_lat_var);
        low_lat_var.vt = VT_BOOL;
        low_lat_var.boolVal = VARIANT_TRUE;
        codec_api->SetValue(&kAVLowLatencyMode, &low_lat_var);
    }
}

bool OpenVideoFileReader(const std::wstring& path,
                         ComPtr<IMFSourceReader>& out_reader,
                         DecodedVideoParams& out_vp) {
    // Pass 1: open WITHOUT MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING so standard H.264/HEVC MP4s
    // output native NV12 directly without instantiating a heavy Video Processor MFT & extra surface pools.
    // Pass 2: fallback with video processing enabled for exotic formats (YUY2/RGB24 AVI/WMV).
    for (int pass = 0; pass < 2; ++pass) {
        ComPtr<IMFAttributes> attrs;
        ::MFCreateAttributes(attrs.GetAddressOf(), 3);
        if (attrs) {
            attrs->SetUINT32(MF_LOW_LATENCY, TRUE);
            attrs->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
            if (pass == 1) {
                attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
            }
        }

        ComPtr<IMFSourceReader> reader;
        if (FAILED(::MFCreateSourceReaderFromURL(path.c_str(), attrs.Get(), reader.GetAddressOf())) || !reader) {
            return false;
        }
        reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE);
        reader->SetStreamSelection(MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);

        if (ConfigureVideoOutputType(reader.Get(), out_vp)) {
            ConfigureLowMemoryDecoder(reader.Get());
            out_reader = std::move(reader);
            return true;
        }
    }
    return false;
}

// Emits a decoded video sample using IMF2DBuffer2 / IMF2DBuffer when available so
// non-16-aligned widths and padded GPU pitches NEVER suffer diagonal shearing.
void EmitVideoSample(const std::string& user_id,
                     IMFSample* sample,
                     const DecodedVideoParams& vp,
                     uint64_t ts_us,
                     const MediaSourceManager::FrameCallback& cb) {
    if (!sample || !cb || vp.display_width <= 0 || vp.display_height <= 0) return;

    DWORD buf_count = 0;
    ComPtr<IMFMediaBuffer> raw_buf;
    if (SUCCEEDED(sample->GetBufferCount(&buf_count)) && buf_count == 1) {
        sample->GetBufferByIndex(0, raw_buf.GetAddressOf());
    }

    // Fast & exact path 1: IMF2DBuffer2 (gives exact pitch AND total buffer bounds).
    if (raw_buf) {
        ComPtr<IMF2DBuffer2> buf2d2;
        if (SUCCEEDED(raw_buf.As(&buf2d2)) && buf2d2) {
            BYTE* scanline = nullptr;
            LONG pitch = 0;
            BYTE* buf_start = nullptr;
            DWORD buf_len = 0;
            if (SUCCEEDED(buf2d2->Lock2DSize(MF2DBuffer_LockFlags_Read,
                                             &scanline, &pitch, &buf_start, &buf_len)) &&
                scanline && pitch != 0 && buf_start && buf_len > 0) {
                const int abs_pitch = std::abs(pitch);
                if (vp.subtype == MFVideoFormat_NV12 && pitch > 0) {
                    const size_t y_bytes = static_cast<size_t>(abs_pitch) * static_cast<size_t>(vp.coded_height);
                    const size_t uv_need = static_cast<size_t>(abs_pitch) * static_cast<size_t>((vp.display_height + 1) / 2);
                    const size_t avail = static_cast<size_t>((buf_start + buf_len) - scanline);
                    if (avail >= y_bytes + uv_need && abs_pitch >= vp.display_width) {
                        auto view = nim_video::VideoFrameView::FromNV12(
                            scanline, abs_pitch, scanline + y_bytes, abs_pitch,
                            vp.display_width, vp.display_height,
                            nim_video::VideoColorSpace::BT709_Limited, ts_us);
                        cb(user_id, view);
                    }
                } else if (vp.subtype == MFVideoFormat_RGB32) {
                    const size_t need = static_cast<size_t>(abs_pitch) * static_cast<size_t>(vp.display_height);
                    if (buf_len >= need && abs_pitch >= vp.display_width * 4) {
                        const uint8_t* base = (pitch < 0) ? buf_start : scanline;
                        auto view = nim_video::VideoFrameView::FromBGRA32(
                            base, static_cast<int>(pitch), vp.display_width, vp.display_height, ts_us);
                        cb(user_id, view);
                    }
                }
                buf2d2->Unlock2D();
                return;
            }
        }

        // Exact path 2: IMF2DBuffer (gives exact pitch).
        ComPtr<IMF2DBuffer> buf2d;
        if (SUCCEEDED(raw_buf.As(&buf2d)) && buf2d) {
            BYTE* scanline = nullptr;
            LONG pitch = 0;
            if (SUCCEEDED(buf2d->Lock2D(&scanline, &pitch)) && scanline && pitch != 0) {
                const int abs_pitch = std::abs(pitch);
                if (vp.subtype == MFVideoFormat_NV12 && pitch > 0 && abs_pitch >= vp.display_width) {
                    const size_t y_bytes = static_cast<size_t>(abs_pitch) * static_cast<size_t>(vp.coded_height);
                    auto view = nim_video::VideoFrameView::FromNV12(
                        scanline, abs_pitch, scanline + y_bytes, abs_pitch,
                        vp.display_width, vp.display_height,
                        nim_video::VideoColorSpace::BT709_Limited, ts_us);
                    cb(user_id, view);
                } else if (vp.subtype == MFVideoFormat_RGB32 && pitch > 0 && abs_pitch >= vp.display_width * 4) {
                    auto view = nim_video::VideoFrameView::FromBGRA32(
                        scanline, abs_pitch, vp.display_width, vp.display_height, ts_us);
                    cb(user_id, view);
                }
                buf2d->Unlock2D();
                return;
            }
        }
    }

    // Fallback path 3: Contiguous 1D buffer.
    ComPtr<IMFMediaBuffer> buf;
    if (FAILED(sample->ConvertToContiguousBuffer(buf.GetAddressOf())) || !buf) return;

    BYTE* data = nullptr;
    DWORD max_len = 0, cur_len = 0;
    if (FAILED(buf->Lock(&data, &max_len, &cur_len)) || !data || cur_len == 0) return;

    if (vp.subtype == MFVideoFormat_NV12) {
        int stride = vp.default_stride;
        if (vp.coded_height > 0 && cur_len > 0) {
            const size_t expected_total = static_cast<size_t>(stride) * static_cast<size_t>(vp.coded_height) * 3 / 2;
            if (cur_len > expected_total && (cur_len * 2) % (static_cast<size_t>(vp.coded_height) * 3) == 0) {
                stride = static_cast<int>((cur_len * 2) / (static_cast<size_t>(vp.coded_height) * 3));
            }
        }
        const size_t y_bytes = static_cast<size_t>(stride) * static_cast<size_t>(vp.coded_height);
        const size_t uv_bytes = static_cast<size_t>(stride) * static_cast<size_t>((vp.display_height + 1) / 2);
        if (cur_len >= y_bytes + uv_bytes && stride >= vp.display_width) {
            auto view = nim_video::VideoFrameView::FromNV12(
                data, stride, data + y_bytes, stride,
                vp.display_width, vp.display_height,
                nim_video::VideoColorSpace::BT709_Limited, ts_us);
            cb(user_id, view);
        }
    } else if (vp.subtype == MFVideoFormat_RGB32) {
        const size_t need = static_cast<size_t>(vp.default_stride) * static_cast<size_t>(vp.display_height);
        if (cur_len >= need && vp.default_stride >= vp.display_width * 4) {
            const int signed_stride = vp.bottom_up ? -vp.default_stride : vp.default_stride;
            auto view = nim_video::VideoFrameView::FromBGRA32(
                data, signed_stride, vp.display_width, vp.display_height, ts_us);
            cb(user_id, view);
        }
    }

    buf->Unlock();
}

void SeekReaderTo(IMFSourceReader* reader, LONGLONG pos_100ns) {
    if (!reader) return;
    PROPVARIANT var;
    PropVariantInit(&var);
    var.vt = VT_I8;
    var.hVal.QuadPart = pos_100ns;
    reader->SetCurrentPosition(GUID_NULL, var);
    PropVariantClear(&var);
}

}  // namespace

struct MediaSourceManager::ActiveReader {
    std::string user_id;
    uint64_t revision = 0;
    MediaSourceDesc desc;
    std::atomic<bool> stop{false};
    std::atomic<bool> muted{false};
    std::atomic<bool> first_frame_emitted{false};

    // Protected by MediaSourceManager::mutex_:
    bool started_opening = false;

    // Lifecycle sync between loader_thread_ (opener) and reaper_thread_ (joiner):
    std::mutex lifecycle_mutex;
    std::condition_variable lifecycle_cv;
    bool open_finished = false;

    // Shared playback clock synchronized between decoupled video and lazy audio threads.
    std::mutex clock_mutex;
    bool clock_ready = false;
    LONGLONG start_offset_100ns = 0;
    LONGLONG base_pts_100ns = 0;
    std::chrono::steady_clock::time_point wall_base;
    std::atomic<uint32_t> loop_epoch{0};

    std::thread video_worker;
};

MediaSourceManager::MediaSourceManager() = default;

MediaSourceManager::~MediaSourceManager() {
    Shutdown();
}

void MediaSourceManager::EnsureServiceThreadsLocked() {
    if (shutdown_) return;
    if (!reaper_thread_.joinable()) {
        reaper_thread_ = std::thread([this]() { RunReaperLoop(); });
    }
    if (!loader_thread_.joinable()) {
        loader_thread_ = std::thread([this]() { RunLoaderLoop(); });
    }
}

bool MediaSourceManager::Initialize() {
    if (!mf_initialized_) {
        HRESULT hr = ::MFStartup(MF_VERSION, MFSTARTUP_LITE);
        if (FAILED(hr)) {
            hr = ::MFStartup(MF_VERSION, MFSTARTUP_FULL);
        }
        mf_initialized_ = SUCCEEDED(hr);
    }
    if (!mf_initialized_) return false;

    std::lock_guard<std::mutex> lock(mutex_);
    shutdown_ = false;
    EnsureServiceThreadsLocked();
    return true;
}

void MediaSourceManager::Shutdown() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        shutdown_ = true;
        load_queue_.clear();
        for (auto& kv : active_readers_) {
            RetireReaderLocked(kv.second);
        }
        active_readers_.clear();
        configs_.clear();
        visible_order_.clear();
        visible_set_.clear();
        visibility_filter_enabled_ = false;
    }
    loader_cv_.notify_all();
    reaper_cv_.notify_all();

    if (loader_thread_.joinable()) {
        loader_thread_.join();
    }
    if (reaper_thread_.joinable()) {
        reaper_thread_.join();
    }

    if (mf_initialized_) {
        ::MFShutdown();
        mf_initialized_ = false;
    }
}

std::vector<CameraDeviceInfo> MediaSourceManager::EnumerateCameras() {
    std::vector<CameraDeviceInfo> result;
    HRESULT co_hr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool need_uninit = SUCCEEDED(co_hr);

    ComPtr<IMFAttributes> attr;
    if (SUCCEEDED(::MFCreateAttributes(attr.GetAddressOf(), 1))) {
        attr->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
        IMFActivate** devices = nullptr;
        UINT32 count = 0;
        if (SUCCEEDED(::MFEnumDeviceSources(attr.Get(), &devices, &count))) {
            for (UINT32 i = 0; i < count; ++i) {
                if (!devices[i]) continue;
                CameraDeviceInfo info;
                WCHAR* str = nullptr;
                UINT32 len = 0;
                if (SUCCEEDED(devices[i]->GetAllocatedString(MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME, &str, &len)) && str) {
                    info.friendly_name = str;
                    ::CoTaskMemFree(str);
                }
                str = nullptr;
                if (SUCCEEDED(devices[i]->GetAllocatedString(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK, &str, &len)) && str) {
                    info.symbolic_link = str;
                    ::CoTaskMemFree(str);
                }
                if (!info.symbolic_link.empty()) {
                    if (info.friendly_name.empty()) {
                        info.friendly_name = L"Camera #" + std::to_wstring(i + 1);
                    }
                    result.push_back(std::move(info));
                }
                devices[i]->Release();
            }
            ::CoTaskMemFree(devices);
        }
    }

    if (need_uninit) ::CoUninitialize();
    return result;
}

std::vector<std::wstring> MediaSourceManager::ScanVideoFolder(const std::wstring& folder_path) {
    std::vector<std::wstring> files;
    ScanFolderLevel(folder_path, 0, files);
    if (files.empty()) {
        ScanFolderLevel(folder_path, 2, files);
    }
    return files;
}

void MediaSourceManager::RetireReaderLocked(std::shared_ptr<ActiveReader> reader) {
    if (!reader) return;
    reader->stop.store(true, std::memory_order_release);
    if (!reader->started_opening) {
        std::lock_guard<std::mutex> lk(reader->lifecycle_mutex);
        reader->open_finished = true;
        reader->lifecycle_cv.notify_all();
        return;
    }
    retire_queue_.push_back(std::move(reader));
}

void MediaSourceManager::ReconcileLocked() {
    if (shutdown_ || batch_depth_ > 0) return;

    // 1. Retire active readers that are no longer configured, no longer visible, or stale revision.
    bool retired_any = false;
    for (auto it = active_readers_.begin(); it != active_readers_.end();) {
        const std::string& uid = it->first;
        const auto& reader = it->second;
        auto cfg_it = configs_.find(uid);
        const bool configured = (cfg_it != configs_.end() && cfg_it->second.desc.kind != MediaSourceKind::Synthetic);
        const bool visible = (!visibility_filter_enabled_ || visible_set_.find(uid) != visible_set_.end());
        const bool rev_match = (configured && reader->revision == cfg_it->second.revision);

        if (!configured || !visible || !rev_match) {
            RetireReaderLocked(reader);
            it = active_readers_.erase(it);
            retired_any = true;
        } else {
            ++it;
        }
    }

    // 2. Build ordered priority target list (visible layout order first; off-page sources are NOT loaded).
    std::vector<std::string> targets;
    if (visibility_filter_enabled_) {
        targets = visible_order_;
    } else {
        targets.reserve(configs_.size());
        for (const auto& kv : configs_) targets.push_back(kv.first);
    }

    std::deque<std::shared_ptr<ActiveReader>> next_queue;
    for (const std::string& uid : targets) {
        auto cfg_it = configs_.find(uid);
        if (cfg_it == configs_.end() || cfg_it->second.desc.kind == MediaSourceKind::Synthetic) continue;

        auto act_it = active_readers_.find(uid);
        if (act_it != active_readers_.end()) {
            // Keep running reader; if it hasn't been picked up by loader yet, re-enqueue in new priority order.
            if (!act_it->second->started_opening) {
                next_queue.push_back(act_it->second);
            }
        } else {
            auto reader = std::make_shared<ActiveReader>();
            reader->user_id = uid;
            reader->revision = cfg_it->second.revision;
            reader->desc = cfg_it->second.desc;
            reader->muted.store(cfg_it->second.muted, std::memory_order_release);
            active_readers_[uid] = reader;
            next_queue.push_back(std::move(reader));
        }
    }

    load_queue_.swap(next_queue);
    if (!load_queue_.empty()) {
        EnsureServiceThreadsLocked();
        loader_cv_.notify_one();
    }
    if (retired_any) {
        EnsureServiceThreadsLocked();
        reaper_cv_.notify_one();
    }
}

void MediaSourceManager::SetVisibleUsers(const std::vector<std::string>& visible_user_ids) {
    std::lock_guard<std::mutex> lock(mutex_);
    visibility_filter_enabled_ = true;
    visible_order_ = visible_user_ids;
    visible_set_.clear();
    for (const auto& uid : visible_order_) {
        visible_set_.insert(uid);
    }
    ReconcileLocked();
}

void MediaSourceManager::BeginBatchUpdate() {
    std::lock_guard<std::mutex> lock(mutex_);
    ++batch_depth_;
}

void MediaSourceManager::EndBatchUpdate() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (batch_depth_ > 0) --batch_depth_;
    if (batch_depth_ == 0) {
        ReconcileLocked();
    }
}

bool MediaSourceManager::SetVideoFileSource(const std::string& user_id,
                                            const std::wstring& file_path,
                                            bool random_start_offset) {
    if (user_id.empty() || file_path.empty()) return false;
    if (!Initialize()) return false;

    std::lock_guard<std::mutex> lock(mutex_);
    UserSourceConfig& cfg = configs_[user_id];
    cfg.desc.kind = MediaSourceKind::VideoFile;
    cfg.desc.path_or_link = file_path;
    cfg.desc.label = FileNameOnly(file_path);
    cfg.desc.random_start_offset = random_start_offset;
    cfg.revision = ++next_revision_;
    ReconcileLocked();
    return true;
}

bool MediaSourceManager::SetCameraSource(const std::string& user_id,
                                         const std::wstring& symbolic_link,
                                         const std::wstring& friendly_name) {
    if (user_id.empty() || symbolic_link.empty()) return false;
    if (!Initialize()) return false;

    std::lock_guard<std::mutex> lock(mutex_);
    UserSourceConfig& cfg = configs_[user_id];
    cfg.desc.kind = MediaSourceKind::Camera;
    cfg.desc.path_or_link = symbolic_link;
    cfg.desc.label = friendly_name.empty() ? L"Webcam" : friendly_name;
    cfg.desc.random_start_offset = false;
    cfg.revision = ++next_revision_;
    ReconcileLocked();
    return true;
}

void MediaSourceManager::ClearSource(const std::string& user_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    configs_.erase(user_id);
    ReconcileLocked();
}

void MediaSourceManager::ClearAllSources() {
    std::lock_guard<std::mutex> lock(mutex_);
    configs_.clear();
    ReconcileLocked();
}

bool MediaSourceManager::HasRealSource(const std::string& user_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = configs_.find(user_id);
    return it != configs_.end() && it->second.desc.kind != MediaSourceKind::Synthetic;
}

MediaSourceDesc MediaSourceManager::GetSourceDesc(const std::string& user_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = configs_.find(user_id);
    return (it != configs_.end()) ? it->second.desc : MediaSourceDesc{};
}

MediaLoadStats MediaSourceManager::GetLoadStats() const {
    std::lock_guard<std::mutex> lock(mutex_);
    MediaLoadStats st;
    st.configured_total = configs_.size();
    st.visible_target = active_readers_.size();
    st.queued = load_queue_.size();
    st.opening = loader_opening_.load(std::memory_order_acquire);
    for (const auto& kv : active_readers_) {
        if (kv.second && kv.second->first_frame_emitted.load(std::memory_order_acquire)) {
            ++st.visible_ready;
        }
    }
    return st;
}

void MediaSourceManager::SetUserMuted(const std::string& user_id, bool muted) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto cfg_it = configs_.find(user_id);
    if (cfg_it != configs_.end()) {
        cfg_it->second.muted = muted;
    }
    auto act_it = active_readers_.find(user_id);
    if (act_it != active_readers_.end() && act_it->second) {
        act_it->second->muted.store(muted, std::memory_order_release);
    }
}

void MediaSourceManager::SetAudioPlaybackEnabled(bool enabled) {
    audio_enabled_.store(enabled, std::memory_order_release);
}

void MediaSourceManager::RunLoaderLoop() {
    HRESULT co_hr = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool need_uninit = SUCCEEDED(co_hr);

    for (;;) {
        std::shared_ptr<ActiveReader> reader;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            loader_cv_.wait(lock, [this]() { return shutdown_ || !load_queue_.empty(); });
            if (shutdown_) break;
            reader = std::move(load_queue_.front());
            load_queue_.pop_front();
            if (!reader) continue;
            if (reader->stop.load(std::memory_order_acquire)) {
                std::lock_guard<std::mutex> lk(reader->lifecycle_mutex);
                reader->open_finished = true;
                reader->lifecycle_cv.notify_all();
                continue;
            }
            reader->started_opening = true;
            loader_opening_.store(true, std::memory_order_release);
        }

        OpenAndStartReader(std::move(reader));
        loader_opening_.store(false, std::memory_order_release);
    }

    if (need_uninit) ::CoUninitialize();
}

void MediaSourceManager::RunReaperLoop() {
    HRESULT co_hr = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool need_uninit = SUCCEEDED(co_hr);

    for (;;) {
        std::shared_ptr<ActiveReader> reader;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            reaper_cv_.wait(lock, [this]() { return shutdown_ || !retire_queue_.empty(); });
            if (retire_queue_.empty()) {
                if (shutdown_) break;
                continue;
            }
            reader = std::move(retire_queue_.front());
            retire_queue_.pop_front();
        }
        JoinAndDestroyReader(std::move(reader));
    }

    if (need_uninit) ::CoUninitialize();
}

void MediaSourceManager::JoinAndDestroyReader(std::shared_ptr<ActiveReader> reader) {
    if (!reader) return;
    reader->stop.store(true, std::memory_order_release);
    {
        std::unique_lock<std::mutex> lk(reader->lifecycle_mutex);
        reader->lifecycle_cv.wait(lk, [&]() { return reader->open_finished; });
    }
    if (reader->video_worker.joinable()) {
        reader->video_worker.join();
    }
}

void MediaSourceManager::OpenAndStartReader(std::shared_ptr<ActiveReader> reader) {
    if (!reader) return;
    struct FinishOpenGuard {
        std::shared_ptr<ActiveReader>& r;
        ~FinishOpenGuard() {
            std::lock_guard<std::mutex> lk(r->lifecycle_mutex);
            r->open_finished = true;
            r->lifecycle_cv.notify_all();
        }
    } guard{reader};

    if (reader->stop.load(std::memory_order_acquire)) return;

    if (reader->desc.kind == MediaSourceKind::VideoFile) {
        ComPtr<IMFSourceReader> src_reader;
        DecodedVideoParams vp;
        if (!OpenVideoFileReader(reader->desc.path_or_link, src_reader, vp)) return;
        if (reader->stop.load(std::memory_order_acquire)) return;

        // Compute optional random start position (shared with lazy audio thread).
        LONGLONG start_offset_100ns = 0;
        if (reader->desc.random_start_offset) {
            PROPVARIANT dur_var;
            PropVariantInit(&dur_var);
            if (SUCCEEDED(src_reader->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &dur_var))) {
                if (dur_var.vt == VT_UI8 && dur_var.uhVal.QuadPart > 20000000ULL) {
                    std::mt19937_64 rng(static_cast<uint64_t>(::GetTickCount64()) ^
                                        std::hash<std::string>{}(reader->user_id));
                    start_offset_100ns = static_cast<LONGLONG>(rng() % (dur_var.uhVal.QuadPart / 2));
                }
            }
            PropVariantClear(&dur_var);
        }
        reader->start_offset_100ns = start_offset_100ns;
        if (start_offset_100ns > 0) {
            SeekReaderTo(src_reader.Get(), start_offset_100ns);
        }

        // Decode & emit the first frame on loader_thread_ so tiles light up cleanly one-by-one.
        bool clock_init = false;
        LONGLONG base_pts_100ns = 0;
        LONGLONG last_pts_100ns = 0;
        auto wall_base = std::chrono::steady_clock::now();

        for (int tries = 0; tries < 16 && !reader->stop.load(std::memory_order_acquire); ++tries) {
            DWORD stream_idx = 0;
            DWORD flags = 0;
            LONGLONG ts_100ns = 0;
            ComPtr<IMFSample> sample;
            HRESULT hr = src_reader->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0,
                                                &stream_idx, &flags, &ts_100ns, sample.GetAddressOf());
            if (FAILED(hr)) return;
            if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
                RefreshVideoParamsFromCurrentType(src_reader.Get(), vp);
            }
            if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
                SeekReaderTo(src_reader.Get(), 0);
                continue;
            }
            if (sample) {
                auto now = std::chrono::steady_clock::now();
                clock_init = true;
                base_pts_100ns = ts_100ns;
                last_pts_100ns = ts_100ns;
                wall_base = now;
                {
                    std::lock_guard<std::mutex> lock(reader->clock_mutex);
                    reader->base_pts_100ns = base_pts_100ns;
                    reader->wall_base = wall_base;
                    reader->clock_ready = true;
                }
                if (!reader->stop.load(std::memory_order_acquire)) {
                    EmitVideoSample(reader->user_id, sample.Get(), vp,
                                    static_cast<uint64_t>((std::max)(0LL, ts_100ns / 10)), on_frame_);
                    reader->first_frame_emitted.store(true, std::memory_order_release);
                }
                break;
            }
        }

        // Hand off the opened reader to a steady playback thread if still active.
        std::lock_guard<std::mutex> lk(reader->lifecycle_mutex);
        if (reader->stop.load(std::memory_order_acquire)) return;

        reader->video_worker = std::thread([this, reader, src_reader, vp, clock_init, base_pts_100ns, last_pts_100ns, wall_base]() mutable {
            HRESULT w_co = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            const bool w_uninit = SUCCEEDED(w_co);

            // Audio reader is opened LAZILY only when this participant is actually unmuted!
            std::thread audio_worker;

            while (!reader->stop.load(std::memory_order_acquire)) {
                if (!audio_worker.joinable() &&
                    !reader->muted.load(std::memory_order_acquire) &&
                    audio_enabled_.load(std::memory_order_acquire)) {
                    audio_worker = std::thread([this, reader]() { RunAudioFileWorker(reader); });
                }

                DWORD stream_idx = 0;
                DWORD flags = 0;
                LONGLONG ts_100ns = 0;
                ComPtr<IMFSample> sample;
                HRESULT hr = src_reader->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0,
                                                    &stream_idx, &flags, &ts_100ns, sample.GetAddressOf());
                if (FAILED(hr)) break;

                if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
                    RefreshVideoParamsFromCurrentType(src_reader.Get(), vp);
                }

                if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
                    SeekReaderTo(src_reader.Get(), 0);
                    clock_init = false;
                    {
                        std::lock_guard<std::mutex> lock(reader->clock_mutex);
                        reader->clock_ready = false;
                    }
                    reader->loop_epoch.fetch_add(1, std::memory_order_acq_rel);
                    continue;
                }

                if (!sample) continue;

                auto now = std::chrono::steady_clock::now();
                if (!clock_init) {
                    clock_init = true;
                    base_pts_100ns = ts_100ns;
                    last_pts_100ns = ts_100ns;
                    wall_base = now;
                    std::lock_guard<std::mutex> lock(reader->clock_mutex);
                    reader->base_pts_100ns = base_pts_100ns;
                    reader->wall_base = wall_base;
                    reader->clock_ready = true;
                } else {
                    const double step_ms = static_cast<double>(ts_100ns - last_pts_100ns) / 10000.0;
                    if (step_ms < -500.0 || step_ms > 2000.0) {
                        base_pts_100ns = ts_100ns;
                        wall_base = now;
                        std::lock_guard<std::mutex> lock(reader->clock_mutex);
                        reader->base_pts_100ns = base_pts_100ns;
                        reader->wall_base = wall_base;
                    }
                    last_pts_100ns = ts_100ns;

                    const double target_ms = static_cast<double>(ts_100ns - base_pts_100ns) / 10000.0;
                    const double elapsed_ms = std::chrono::duration<double, std::milli>(now - wall_base).count();
                    const double wait_ms = target_ms - elapsed_ms;

                    if (wait_ms > 2.0) {
                        const auto wake_at = wall_base + std::chrono::microseconds(static_cast<int64_t>(target_ms * 1000.0));
                        while (!reader->stop.load(std::memory_order_acquire)) {
                            auto cur = std::chrono::steady_clock::now();
                            if (cur >= wake_at) break;
                            auto rem_ms = std::chrono::duration_cast<std::chrono::milliseconds>(wake_at - cur).count();
                            std::this_thread::sleep_for(std::chrono::milliseconds(
                                (std::max)(1LL, (std::min)(rem_ms, 10LL))));
                        }
                    } else if (wait_ms < -400.0) {
                        base_pts_100ns = ts_100ns;
                        wall_base = std::chrono::steady_clock::now();
                        std::lock_guard<std::mutex> lock(reader->clock_mutex);
                        reader->base_pts_100ns = base_pts_100ns;
                        reader->wall_base = wall_base;
                    }
                }

                if (reader->stop.load(std::memory_order_acquire)) break;
                EmitVideoSample(reader->user_id, sample.Get(), vp,
                                static_cast<uint64_t>((std::max)(0LL, ts_100ns / 10)), on_frame_);
                reader->first_frame_emitted.store(true, std::memory_order_release);
            }

            reader->stop.store(true, std::memory_order_release);
            if (audio_worker.joinable()) {
                audio_worker.join();
            }
            src_reader.Reset();
            if (w_uninit) ::CoUninitialize();
        });
        return;
    }

    if (reader->desc.kind == MediaSourceKind::Camera) {
        ComPtr<IMFAttributes> dev_attr;
        if (FAILED(::MFCreateAttributes(dev_attr.GetAddressOf(), 2))) return;
        dev_attr->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
        dev_attr->SetString(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK, reader->desc.path_or_link.c_str());

        ComPtr<IMFMediaSource> media_src;
        if (FAILED(::MFCreateDeviceSource(dev_attr.Get(), media_src.GetAddressOf())) || !media_src) return;
        if (reader->stop.load(std::memory_order_acquire)) {
            media_src->Shutdown();
            return;
        }

        ComPtr<IMFAttributes> rdr_attr;
        ::MFCreateAttributes(rdr_attr.GetAddressOf(), 1);
        if (rdr_attr) rdr_attr->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);

        ComPtr<IMFSourceReader> src_reader;
        if (FAILED(::MFCreateSourceReaderFromMediaSource(media_src.Get(), rdr_attr.Get(), src_reader.GetAddressOf())) ||
            !src_reader) {
            media_src->Shutdown();
            return;
        }

        DecodedVideoParams vp;
        if (!ConfigureVideoOutputType(src_reader.Get(), vp)) {
            src_reader.Reset();
            media_src->Shutdown();
            return;
        }

        std::lock_guard<std::mutex> lk(reader->lifecycle_mutex);
        if (reader->stop.load(std::memory_order_acquire)) {
            src_reader.Reset();
            media_src->Shutdown();
            return;
        }

        reader->video_worker = std::thread([this, reader, media_src, src_reader, vp]() mutable {
            HRESULT w_co = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            const bool w_uninit = SUCCEEDED(w_co);

            while (!reader->stop.load(std::memory_order_acquire)) {
                DWORD stream_idx = 0;
                DWORD flags = 0;
                LONGLONG ts_100ns = 0;
                ComPtr<IMFSample> sample;
                HRESULT hr = src_reader->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0,
                                                    &stream_idx, &flags, &ts_100ns, sample.GetAddressOf());
                if (FAILED(hr)) break;
                if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
                    RefreshVideoParamsFromCurrentType(src_reader.Get(), vp);
                }
                if (sample && !reader->stop.load(std::memory_order_acquire)) {
                    EmitVideoSample(reader->user_id, sample.Get(), vp,
                                    static_cast<uint64_t>((std::max)(0LL, ts_100ns / 10)), on_frame_);
                    reader->first_frame_emitted.store(true, std::memory_order_release);
                }
            }

            src_reader.Reset();
            media_src->Shutdown();
            if (w_uninit) ::CoUninitialize();
        });
    }
}

void MediaSourceManager::RunAudioFileWorker(std::shared_ptr<ActiveReader> reader) {
    HRESULT co_hr = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool need_uninit = SUCCEEDED(co_hr);

    ComPtr<IMFSourceReader> audio_reader;
    if (FAILED(::MFCreateSourceReaderFromURL(reader->desc.path_or_link.c_str(), nullptr, audio_reader.GetAddressOf())) ||
        !audio_reader) {
        if (need_uninit) ::CoUninitialize();
        return;
    }

    audio_reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE);
    if (FAILED(audio_reader->SetStreamSelection(MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE))) {
        if (need_uninit) ::CoUninitialize();
        return;  // Video-only file (no audio track).
    }

    ComPtr<IMFMediaType> pcm_req;
    if (FAILED(::MFCreateMediaType(pcm_req.GetAddressOf()))) {
        if (need_uninit) ::CoUninitialize();
        return;
    }
    pcm_req->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    pcm_req->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
    pcm_req->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    if (FAILED(audio_reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, pcm_req.Get()))) {
        if (need_uninit) ::CoUninitialize();
        return;
    }

    ComPtr<IMFMediaType> actual;
    UINT32 ch = 0, sr = 0, bps = 0;
    if (FAILED(audio_reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, actual.GetAddressOf())) || !actual) {
        if (need_uninit) ::CoUninitialize();
        return;
    }
    actual->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &ch);
    actual->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &sr);
    actual->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &bps);
    if (ch == 0 || sr == 0 || bps != 16) {
        if (need_uninit) ::CoUninitialize();
        return;
    }

    SimpleWaveOutPlayer audio_player;
    if (!audio_player.Open(static_cast<int>(ch), static_cast<int>(sr), 16)) {
        if (need_uninit) ::CoUninitialize();
        return;
    }

    uint32_t seen_epoch = reader->loop_epoch.load(std::memory_order_acquire);

    auto get_current_video_pts = [&]() -> std::pair<bool, LONGLONG> {
        std::lock_guard<std::mutex> lock(reader->clock_mutex);
        if (!reader->clock_ready) return {false, 0};
        auto elapsed_100ns = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - reader->wall_base).count() * 10LL;
        return {true, reader->base_pts_100ns + elapsed_100ns};
    };

    // Wait briefly for video thread to publish its first frame PTS so A/V start in sync.
    for (int i = 0; i < 60 && !reader->stop.load(std::memory_order_acquire); ++i) {
        if (get_current_video_pts().first) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    // Seek directly to the current video clock when audio is lazily opened mid-playback.
    auto [init_clock_ok, init_video_pts] = get_current_video_pts();
    const LONGLONG initial_seek = (init_clock_ok && init_video_pts > 0) ? init_video_pts : reader->start_offset_100ns;
    if (initial_seek > 0) {
        SeekReaderTo(audio_reader.Get(), initial_seek);
    }

    while (!reader->stop.load(std::memory_order_acquire)) {
        // Check if video looped back to 0.
        const uint32_t cur_epoch = reader->loop_epoch.load(std::memory_order_acquire);
        if (cur_epoch != seen_epoch) {
            seen_epoch = cur_epoch;
            audio_player.ResetStream();
            SeekReaderTo(audio_reader.Get(), 0);
            for (int i = 0; i < 60 && !reader->stop.load(std::memory_order_acquire); ++i) {
                if (get_current_video_pts().first) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        }

        DWORD stream_idx = 0;
        DWORD flags = 0;
        LONGLONG ts_100ns = 0;
        ComPtr<IMFSample> sample;
        HRESULT hr = audio_reader->ReadSample(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0,
                                              &stream_idx, &flags, &ts_100ns, sample.GetAddressOf());
        if (FAILED(hr)) break;

        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
            // Wait until video loops (or loop if video hasn't yet).
            while (!reader->stop.load(std::memory_order_acquire) &&
                   reader->loop_epoch.load(std::memory_order_acquire) == seen_epoch) {
                audio_player.ReclaimDone();
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            continue;
        }
        if (!sample) continue;

        const bool muted = reader->muted.load(std::memory_order_acquire) ||
                           !audio_enabled_.load(std::memory_order_acquire);

        auto [clock_ok, video_pts] = get_current_video_pts();
        if (clock_ok) {
            // Skip stale pre-roll audio behind video clock (e.g. right after seek or unmute).
            if (ts_100ns + 1500000LL < video_pts) {
                continue;
            }
            // Pace audio ahead of video clock cleanly without dropping frames.
            const LONGLONG lead_limit_100ns = muted ? 200000LL : 2500000LL;  // 20ms muted, 250ms unmuted
            while (!reader->stop.load(std::memory_order_acquire) &&
                   reader->loop_epoch.load(std::memory_order_acquire) == seen_epoch) {
                auto [ok2, vpts2] = get_current_video_pts();
                if (!ok2 || ts_100ns <= vpts2 + lead_limit_100ns) break;
                audio_player.ReclaimDone();
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        }

        if (reader->stop.load(std::memory_order_acquire)) break;

        if (muted) {
            audio_player.MuteResetIfNeeded();
            if (on_audio_level_) on_audio_level_(reader->user_id, 0.0f);
            continue;
        }

        // Smooth waveOut backpressure: wait until queued audio < 240ms (NEVER drop packets!).
        while (!reader->stop.load(std::memory_order_acquire) &&
               !reader->muted.load(std::memory_order_acquire) &&
               audio_enabled_.load(std::memory_order_acquire) &&
               reader->loop_epoch.load(std::memory_order_acquire) == seen_epoch &&
               audio_player.QueuedMs() >= 240.0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }

        if (reader->stop.load(std::memory_order_acquire) ||
            reader->muted.load(std::memory_order_acquire) ||
            !audio_enabled_.load(std::memory_order_acquire)) {
            audio_player.MuteResetIfNeeded();
            continue;
        }

        ComPtr<IMFMediaBuffer> buf;
        if (SUCCEEDED(sample->ConvertToContiguousBuffer(buf.GetAddressOf())) && buf) {
            BYTE* data = nullptr;
            DWORD max_len = 0, cur_len = 0;
            if (SUCCEEDED(buf->Lock(&data, &max_len, &cur_len)) && data && cur_len >= 2) {
                const int16_t* pcm = reinterpret_cast<const int16_t*>(data);
                const size_t n = (std::min)(static_cast<size_t>(cur_len / 2), static_cast<size_t>(256));
                double sum_sq = 0.0;
                for (size_t i = 0; i < n; ++i) {
                    double s = pcm[i] / 32768.0;
                    sum_sq += s * s;
                }
                const float level = (std::min)(1.0f, static_cast<float>(std::sqrt(sum_sq / (std::max)(size_t(1), n)) * 3.5));
                if (on_audio_level_) on_audio_level_(reader->user_id, level);
                audio_player.SubmitPcm(data, cur_len);
                buf->Unlock();
            }
        }
    }

    audio_player.Close();
    if (need_uninit) ::CoUninitialize();
}

// ---------------------------------------------------------------------------
// Native Windows File / Folder Pickers
// ---------------------------------------------------------------------------

std::wstring PickVideoFileDialog(HWND owner_hwnd) {
    std::wstring selected;
    HRESULT co_hr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool need_uninit = SUCCEEDED(co_hr);

    ComPtr<IFileOpenDialog> dlg;
    if (SUCCEEDED(::CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL,
                                     IID_PPV_ARGS(dlg.GetAddressOf()))) && dlg) {
        const COMDLG_FILTERSPEC filters[] = {
            {L"Video Files (*.mp4;*.mov;*.mkv;*.wmv;*.avi;*.m4v)", L"*.mp4;*.mov;*.mkv;*.wmv;*.avi;*.m4v"},
            {L"All Files (*.*)", L"*.*"},
        };
        dlg->SetFileTypes(_countof(filters), filters);
        dlg->SetTitle(L"Select Video File");
        if (SUCCEEDED(dlg->Show(owner_hwnd))) {
            ComPtr<IShellItem> item;
            if (SUCCEEDED(dlg->GetResult(item.GetAddressOf())) && item) {
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                    selected = path;
                    ::CoTaskMemFree(path);
                }
            }
        }
    }
    if (need_uninit) ::CoUninitialize();
    return selected;
}

std::wstring PickVideoFolderDialog(HWND owner_hwnd) {
    std::wstring selected;
    HRESULT co_hr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool need_uninit = SUCCEEDED(co_hr);

    ComPtr<IFileOpenDialog> dlg;
    if (SUCCEEDED(::CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL,
                                     IID_PPV_ARGS(dlg.GetAddressOf()))) && dlg) {
        DWORD opts = 0;
        if (SUCCEEDED(dlg->GetOptions(&opts))) {
            dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST);
        }
        dlg->SetTitle(L"Select Video Folder (Random MP4/Video Input)");
        if (SUCCEEDED(dlg->Show(owner_hwnd))) {
            ComPtr<IShellItem> item;
            if (SUCCEEDED(dlg->GetResult(item.GetAddressOf())) && item) {
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                    selected = path;
                    ::CoTaskMemFree(path);
                }
            }
        }
    }
    if (need_uninit) ::CoUninitialize();
    return selected;
}

}  // namespace meeting_media
