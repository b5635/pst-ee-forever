// SPDX-License-Identifier: GPL-2.0-or-later
#include "media.h"

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <shlwapi.h>

#include "core/resample.h"

namespace media {

namespace {
ULONG_PTR g_gdip = 0;
bool g_mf = false;
template <class T>
void Release(T*& p) {
  if (p) p->Release();
  p = nullptr;
}
}  // namespace

bool Startup() {
  Gdiplus::GdiplusStartupInput in;
  Gdiplus::GdiplusStartup(&g_gdip, &in, nullptr);
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  g_mf = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
  return g_mf;
}

void Shutdown() {
  if (g_mf) MFShutdown();
  g_mf = false;
  if (g_gdip) Gdiplus::GdiplusShutdown(g_gdip);
  g_gdip = 0;
}

bool VideoAvailable() { return g_mf; }

Stats& GetStats() {
  static Stats s;
  return s;
}

namespace {
double NowMs() {
  static LARGE_INTEGER f = [] {
    LARGE_INTEGER x;
    QueryPerformanceFrequency(&x);
    return x;
  }();
  LARGE_INTEGER c;
  QueryPerformanceCounter(&c);
  return static_cast<double>(c.QuadPart) * 1000.0 / static_cast<double>(f.QuadPart);
}
struct TickTimer {
  double t0 = NowMs();
  ~TickTimer() {
    const double d = NowMs() - t0;
    Stats& s = GetStats();
    s.tick_ms += d;
    s.tick_max_ms = std::max(s.tick_max_ms, d);
    ++s.ticks;
  }
};
}  // namespace

std::unique_ptr<Gdiplus::Bitmap> LoadStill(const std::wstring& path) {
  if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return nullptr;
  Gdiplus::Bitmap src(path.c_str());
  if (src.GetLastStatus() != Gdiplus::Ok) return nullptr;
  auto out = std::make_unique<Gdiplus::Bitmap>(static_cast<int>(src.GetWidth()), static_cast<int>(src.GetHeight()),
                                               PixelFormat32bppPARGB);
  Gdiplus::Graphics g(out.get());
  g.DrawImage(&src, 0, 0, static_cast<int>(src.GetWidth()), static_cast<int>(src.GetHeight()));
  return out;
}

struct Video::Impl {
  IMFSourceReader* rd = nullptr;
  LONG stride = 0;
  unsigned long long start_ms = 0;
  bool started = false;
  LONGLONG pending_ts = 0;
  IMFSample* pending = nullptr;
};

Video::~Video() {
  if (p_) {
    Release(p_->pending);
    Release(p_->rd);
    delete p_;
  }
}

bool Video::Open(const std::wstring& path) {
  if (!g_mf) return false;
  auto* p = new Impl;
  IMFAttributes* at = nullptr;
  MFCreateAttributes(&at, 2);
  if (at) {
    at->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    at->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, FALSE);
  }
  HRESULT hr = MFCreateSourceReaderFromURL(path.c_str(), at, &p->rd);
  Release(at);
  if (FAILED(hr)) {
    delete p;
    return false;
  }
  p->rd->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE);
  p->rd->SetStreamSelection(MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);
  IMFMediaType* mt = nullptr;
  MFCreateMediaType(&mt);
  mt->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
  mt->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
  hr = p->rd->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, mt);
  Release(mt);
  IMFMediaType* cur = nullptr;
  if (SUCCEEDED(hr)) hr = p->rd->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, &cur);
  UINT32 w = 0, h = 0;
  if (SUCCEEDED(hr)) hr = MFGetAttributeSize(cur, MF_MT_FRAME_SIZE, &w, &h);
  if (cur) {
    UINT32 st = 0;
    if (SUCCEEDED(cur->GetUINT32(MF_MT_DEFAULT_STRIDE, &st))) p->stride = static_cast<LONG>(st);
    else p->stride = static_cast<LONG>(w) * 4;
  }
  Release(cur);
  if (FAILED(hr) || !w || !h) {
    Release(p->rd);
    delete p;
    return false;
  }
  p_ = p;
  w_ = static_cast<int>(w);
  h_ = static_cast<int>(h);
  return true;
}

bool Video::Tick(unsigned long long now_ms) {
  if (!p_) return false;
  TickTimer timer;
  Impl& s = *p_;
  if (!s.started) {
    s.started = true;
    s.start_ms = now_ms;
  }
  const LONGLONG elapsed = static_cast<LONGLONG>(now_ms - s.start_ms) * 10000;
  // Read on while samples are due; only the newest due one is copied (a late window skips, it does not catch up).
  IMFSample* show = nullptr;
  LONGLONG show_ts = 0;
  for (int guard = 0; guard < 8; ++guard) {
    if (!s.pending) {
      DWORD flags = 0;
      LONGLONG ts = 0;
      IMFSample* sample = nullptr;
      HRESULT hr = s.rd->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr, &flags, &ts, &sample);
      if (FAILED(hr)) break;
      if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {  // loop
        Release(sample);
        PROPVARIANT pv;
        PropVariantInit(&pv);
        pv.vt = VT_I8;
        pv.hVal.QuadPart = 0;
        s.rd->SetCurrentPosition(GUID_NULL, pv);
        s.start_ms = now_ms;
        break;
      }
      if (!sample) break;
      s.pending = sample;
      s.pending_ts = ts;
    }
    if (s.pending_ts > elapsed) break;  // not due yet
    if (show) {
      Release(show);
      ++GetStats().skipped;
    }
    show = s.pending;
    show_ts = s.pending_ts;
    s.pending = nullptr;
  }
  if (!show) return false;
  Stats& st = GetStats();
  ++st.frames;
  st.lag_max_ms = std::max(st.lag_max_ms, static_cast<double>(elapsed - show_ts) / 10000.0);
  bool changed = false;
  IMFMediaBuffer* buf = nullptr;
  if (SUCCEEDED(show->ConvertToContiguousBuffer(&buf)) && buf) {
    BYTE* data = nullptr;
    DWORD len = 0;
    if (SUCCEEDED(buf->Lock(&data, nullptr, &len))) {
      raw_.resize(static_cast<size_t>(w_) * h_);
      const LONG pitch = s.stride < 0 ? -s.stride : s.stride;
      for (int y = 0; y < h_; ++y) {
        const BYTE* srcrow = s.stride < 0 ? data + static_cast<size_t>(h_ - 1 - y) * pitch : data + static_cast<size_t>(y) * pitch;
        if (s.stride > 0 && static_cast<size_t>(y + 1) * pitch > len) break;
        memcpy(&raw_[static_cast<size_t>(y) * w_], srcrow, static_cast<size_t>(w_) * 4);
      }
      have_raw_ = true;
      Rebuild();
      changed = true;
      buf->Unlock();
    }
    Release(buf);
  }
  Release(show);
  return changed;
}

void Video::Fit(int w, int h) {
  if (w == fit_w_ && h == fit_h_) return;
  fit_w_ = w;
  fit_h_ = h;
  Rebuild();
}

void Video::Rebuild() {
  if (!have_raw_) return;
  const int tw = fit_w_ > 0 ? fit_w_ : w_, th = fit_h_ > 0 ? fit_h_ : h_;
  if (!frame_ || static_cast<int>(frame_->GetWidth()) != tw || static_cast<int>(frame_->GetHeight()) != th)
    frame_ = std::make_unique<Gdiplus::Bitmap>(tw, th, PixelFormat32bppPARGB);
  Gdiplus::BitmapData bd;
  Gdiplus::Rect r(0, 0, tw, th);
  if (frame_->LockBits(&r, Gdiplus::ImageLockModeWrite, PixelFormat32bppPARGB, &bd) != Gdiplus::Ok) return;
  // RGB32 has no alpha: the result is opaque, so already premultiplied (PARGB = GDI+'s fast drawing format)
  if (!rs_) rs_ = std::make_shared<pstf::Resampler>();
  pstf::Resample(*static_cast<pstf::Resampler*>(rs_.get()), raw_.data(), w_, h_, w_, static_cast<uint32_t*>(bd.Scan0), tw, th, bd.Stride / 4);
  frame_->UnlockBits(&bd);
}

}  // namespace media
