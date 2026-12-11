// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/media_reader.h"

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wincodec.h>

#include <chrono>
#include <cstring>

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace pstf::media {
namespace {

template <class T>
void Release(T*& p) {
  if (p) p->Release();
  p = nullptr;
}

// COM for the calling thread, undone at its end only if this call started it.
struct ComScope {
  bool mine;
  explicit ComScope(DWORD model) : mine(SUCCEEDED(CoInitializeEx(nullptr, model))) {}
  ~ComScope() {
    if (mine) CoUninitialize();
  }
};

}  // namespace

bool LoadImageFile(const std::wstring& path, Image* out, bool keep_alpha) {
  if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
  ComScope com(COINIT_MULTITHREADED);
  IWICImagingFactory* f = nullptr;
  IWICBitmapDecoder* dec = nullptr;
  IWICBitmapFrameDecode* frame = nullptr;
  IWICFormatConverter* conv = nullptr;
  bool ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) &&
            SUCCEEDED(f->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) &&
            SUCCEEDED(dec->GetFrame(0, &frame)) && SUCCEEDED(f->CreateFormatConverter(&conv)) &&
            SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0,
                                       WICBitmapPaletteTypeCustom));
  UINT w = 0, h = 0;
  if (ok) ok = SUCCEEDED(conv->GetSize(&w, &h)) && w && h;
  if (ok) {
    out->w = int(w), out->h = int(h);
    out->rgba.assign(size_t(w) * h * 4, 0);
    ok = SUCCEEDED(conv->CopyPixels(nullptr, w * 4, UINT(out->rgba.size()), out->rgba.data()));
    for (size_t i = 3; ok && !keep_alpha && i < out->rgba.size(); i += 4) out->rgba[i] = 255;
  }
  Release(conv);
  Release(frame);
  Release(dec);
  Release(f);
  return ok;
}

VideoStream::~VideoStream() {
  stop_ = true;
  if (th_.joinable()) th_.join();
}

bool VideoStream::Open(const std::wstring& path) {
  if (th_.joinable() || GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
  path_ = path;
  th_ = std::thread([this] { Run(); });
  return true;
}

bool VideoStream::Latest(Image* out, uint64_t* serial) {
  std::lock_guard<std::mutex> lock(mu_);
  if (serial_ == 0 || serial_ == *serial) return false;
  *out = shared_;
  *serial = serial_;
  return true;
}

void VideoStream::Run() {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
  ComScope com(COINIT_MULTITHREADED);
  if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) {
    failed_ = true;
    return;
  }
  IMFSourceReader* rd = nullptr;
  IMFAttributes* at = nullptr;
  MFCreateAttributes(&at, 2);
  if (at) {
    at->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    at->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, FALSE);
  }
  HRESULT hr = MFCreateSourceReaderFromURL(path_.c_str(), at, &rd);
  Release(at);
  UINT32 w = 0, h = 0;
  LONG stride = 0;
  if (SUCCEEDED(hr)) {
    rd->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE);
    rd->SetStreamSelection(MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);
    IMFMediaType* mt = nullptr;
    MFCreateMediaType(&mt);
    mt->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    mt->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    hr = rd->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, mt);
    Release(mt);
    IMFMediaType* cur = nullptr;
    if (SUCCEEDED(hr)) hr = rd->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, &cur);
    if (SUCCEEDED(hr)) hr = MFGetAttributeSize(cur, MF_MT_FRAME_SIZE, &w, &h);
    if (cur) {
      UINT32 st = 0;
      stride = SUCCEEDED(cur->GetUINT32(MF_MT_DEFAULT_STRIDE, &st)) ? LONG(st) : LONG(w) * 4;
    }
    Release(cur);
  }
  if (FAILED(hr) || !w || !h) {
    Release(rd);
    MFShutdown();
    failed_ = true;
    return;
  }
  w_ = int(w), h_ = int(h);
  using Clock = std::chrono::steady_clock;
  Clock::time_point start = Clock::now();
  Image img;
  img.w = w_, img.h = h_;
  img.rgba.resize(size_t(w) * h * 4);
  while (!stop_) {
    DWORD flags = 0;
    LONGLONG ts = 0;
    IMFSample* sample = nullptr;
    hr = rd->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr, &flags, &ts, &sample);
    if (FAILED(hr)) {
      failed_ = true;
      break;
    }
    if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {  // loop
      Release(sample);
      PROPVARIANT pv;
      PropVariantInit(&pv);
      pv.vt = VT_I8;
      pv.hVal.QuadPart = 0;
      rd->SetCurrentPosition(GUID_NULL, pv);
      start = Clock::now();
      continue;
    }
    if (!sample) continue;
    // wait until it is due (100 ns units); a late frame is shown at once
    const auto due = start + std::chrono::microseconds(ts / 10);
    while (!stop_ && Clock::now() < due) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    IMFMediaBuffer* buf = nullptr;
    if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buf)) && buf) {
      BYTE* data = nullptr;
      DWORD len = 0;
      if (SUCCEEDED(buf->Lock(&data, nullptr, &len))) {
        const LONG pitch = stride < 0 ? -stride : stride;
        for (int y = 0; y < h_; ++y) {
          const size_t row = stride < 0 ? size_t(h_ - 1 - y) : size_t(y);
          if ((row + 1) * size_t(pitch) > len) break;
          const BYTE* s = data + row * pitch;
          uint8_t* d = &img.rgba[size_t(y) * w_ * 4];
          for (int x = 0; x < w_; ++x, s += 4, d += 4) d[0] = s[2], d[1] = s[1], d[2] = s[0], d[3] = 255;
        }
        buf->Unlock();
        std::lock_guard<std::mutex> lock(mu_);
        std::swap(shared_, img);
        if (img.rgba.size() != shared_.rgba.size()) img = shared_;
        ++serial_;
        ++frames_;
      }
      Release(buf);
    }
    Release(sample);
  }
  Release(rd);
  MFShutdown();
}

}  // namespace pstf::media
