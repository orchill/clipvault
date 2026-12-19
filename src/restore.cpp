#include "restore.h"

#include <objidl.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <shlobj.h>

namespace cv {

namespace {

class ClipboardWriter {
 public:
  explicit ClipboardWriter(HWND owner) : ok_(OpenClipboard(owner) != 0) {
    if (ok_) {
      if (!EmptyClipboard()) { CloseClipboard(); ok_ = false; }
    }
  }
  ~ClipboardWriter() {
    if (ok_) CloseClipboard();
    for (HGLOBAL h : leftover_) GlobalFree(h);
  }
  bool ok() const { return ok_; }

  bool Set(UINT fmt, const void* data, size_t bytes) {
    if (!ok_) return false;
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes ? bytes : 1);
    if (!h) return false;
    void* p = GlobalLock(h);
    if (!p) { GlobalFree(h); return false; }
    if (bytes) memcpy(p, data, bytes);
    GlobalUnlock(h);
    if (SetClipboardData(fmt, h)) return true;
    leftover_.push_back(h);
    return false;
  }

  bool SetText(const wstring& s) {
    return Set(CF_UNICODETEXT, s.c_str(), (s.size() + 1) * sizeof(wchar_t));
  }

 private:
  bool ok_;
  std::vector<HGLOBAL> leftover_;
};

void BuildDibs(Gdiplus::Bitmap* bmp, std::vector<u8>& v5Out, std::vector<u8>& plainOut) {
  int w = bmp->GetWidth(), h = bmp->GetHeight();
  Gdiplus::BitmapData bd;
  Gdiplus::Rect rc(0, 0, w, h);
  if (bmp->LockBits(&rc, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) != Gdiplus::Ok)
    return;
  const u8* src = (const u8*)bd.Scan0;
  const size_t rowBytes = (size_t)w * 4;

  auto fill = [&](std::vector<u8>& out, const void* head, size_t headSize) {
    out.resize(headSize + rowBytes * h);
    memcpy(out.data(), head, headSize);
    for (int row = 0; row < h; row++)
      memcpy(out.data() + headSize + (size_t)(h - 1 - row) * rowBytes, src + (size_t)row * bd.Stride,
             rowBytes);
  };

  BITMAPV5HEADER v5{};
  v5.bV5Size = sizeof(v5);
  v5.bV5Width = w;
  v5.bV5Height = h;
  v5.bV5Planes = 1;
  v5.bV5BitCount = 32;
  v5.bV5Compression = BI_BITFIELDS;
  v5.bV5SizeImage = (DWORD)(rowBytes * h);
  v5.bV5RedMask = 0x00FF0000;
  v5.bV5GreenMask = 0x0000FF00;
  v5.bV5BlueMask = 0x000000FF;
  v5.bV5AlphaMask = 0xFF000000;
  fill(v5Out, &v5, sizeof(v5));

  struct {
    BITMAPINFOHEADER bi;
    DWORD masks[3];
  } plain{};
  plain.bi.biSize = sizeof(BITMAPINFOHEADER);
  plain.bi.biWidth = w;
  plain.bi.biHeight = h;
  plain.bi.biPlanes = 1;
  plain.bi.biBitCount = 32;
  plain.bi.biCompression = BI_BITFIELDS;
  plain.bi.biSizeImage = (DWORD)(rowBytes * h);
  plain.masks[0] = 0x00FF0000;
  plain.masks[1] = 0x0000FF00;
  plain.masks[2] = 0x000000FF;
  fill(plainOut, &plain, sizeof(plain));

  bmp->UnlockBits(&bd);
}

struct ImagePayloads {
  std::vector<u8> png;
  std::vector<u8> dibV5;
  std::vector<u8> dib;
};

bool BuildImagePayloads(const Item& it, ImagePayloads& out) {
  wstring path = BlobDir() + L"\\" + Utf8ToUtf16(it.imgFile);
  if (!it.imgJpeg) {
    if (!ReadAllBytes(path, out.png) || out.png.empty()) return false;
  }
  Gdiplus::Bitmap bmp(path.c_str());
  if (bmp.GetLastStatus() != Gdiplus::Ok) return false;
  UINT w = bmp.GetWidth(), h = bmp.GetHeight();
  if (!w || !h || (unsigned long long)w * h > 64000000ull) return false;
  BuildDibs(&bmp, out.dibV5, out.dib);
  return !out.dibV5.empty() || !out.dib.empty();
}

bool RestoreFiles(const Item& it, ClipboardWriter& w) {
  std::vector<wchar_t> names;
  size_t pos = 0;
  const wstring& t = it.text;
  while (pos < t.size()) {
    size_t nl = t.find(L'\n', pos);
    if (nl == wstring::npos) nl = t.size();
    wstring name = t.substr(pos, nl - pos);
    pos = nl + 1;
    if (name.empty()) continue;
    names.insert(names.end(), name.begin(), name.end());
    names.push_back(L'\0');
  }
  if (names.empty()) return false;
  names.push_back(L'\0');

  size_t bytes = sizeof(DROPFILES) + names.size() * sizeof(wchar_t);
  std::vector<u8> buf(bytes, 0);
  DROPFILES* df = (DROPFILES*)buf.data();
  df->pFiles = sizeof(DROPFILES);
  df->fWide = TRUE;
  memcpy(buf.data() + sizeof(DROPFILES), names.data(), names.size() * sizeof(wchar_t));
  return w.Set(CF_HDROP, buf.data(), buf.size());
}

wstring LoadFullText(const Item& it) {
  if (it.blobFile.empty() || it.blobFile.size() < 4 ||
      it.blobFile.compare(it.blobFile.size() - 4, 4, ".txt") != 0)
    return it.text;
  std::vector<u8> raw;
  if (!ReadAllBytes(BlobDir() + L"\\" + Utf8ToUtf16(it.blobFile), raw)) return it.text;
  wstring full = Utf8ToUtf16((const char*)raw.data(), raw.size());
  return full.empty() ? it.text : full;
}

}

bool RestoreItemToClipboard(const Item& it, HWND owner, bool plainText) {
  if (it.type == ItemType::Image) {

    if (it.imgFile.empty() || !FileExistsW(BlobDir() + L"\\" + Utf8ToUtf16(it.imgFile)))
      return false;
    ImagePayloads pay;
    if (!BuildImagePayloads(it, pay)) return false;

    ClipboardWriter w(owner);
    if (!w.ok()) return false;
    if (!pay.png.empty()) {
      UINT pngFmt = RegisterClipboardFormatW(L"PNG");
      w.Set(pngFmt, pay.png.data(), pay.png.size());
    }

    bool wrote = false;
    if (!pay.dibV5.empty()) wrote = w.Set(CF_DIBV5, pay.dibV5.data(), pay.dibV5.size());
    if (!pay.dib.empty()) wrote = w.Set(CF_DIB, pay.dib.data(), pay.dib.size()) || wrote;
    return wrote;
  }

  ClipboardWriter w(owner);
  if (!w.ok()) return false;

  if (plainText && (it.type == ItemType::Rtf || it.type == ItemType::Html))
    return w.SetText(LoadFullText(it));

  switch (it.type) {
    case ItemType::Rtf: {
      bool any = false;
      if (!it.blobFile.empty()) {
        std::vector<u8> raw;
        if (ReadAllBytes(BlobDir() + L"\\" + Utf8ToUtf16(it.blobFile), raw) && !raw.empty()) {
          UINT rtfFmt = RegisterClipboardFormatW(L"Rich Text Format");
          any = w.Set(rtfFmt, raw.data(), raw.size());
        }
      }
      return w.SetText(LoadFullText(it)) || any;
    }
    case ItemType::Html: {
      bool any = false;
      if (!it.blobFile.empty()) {
        std::vector<u8> raw;
        if (ReadAllBytes(BlobDir() + L"\\" + Utf8ToUtf16(it.blobFile), raw) && !raw.empty()) {
          UINT htmlFmt = RegisterClipboardFormatW(L"HTML Format");
          any = w.Set(htmlFmt, raw.data(), raw.size());
        }
      }
      return w.SetText(LoadFullText(it)) || any;
    }
    case ItemType::Files:
      return RestoreFiles(it, w);
    case ItemType::Text:
    default:
      return w.SetText(LoadFullText(it));
  }
}

}
