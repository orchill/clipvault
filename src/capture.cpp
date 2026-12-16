#include "capture.h"

#include <shellapi.h>

namespace cv {

static constexpr size_t kMaxTextChars = 4000000;   // reject absurd paste payloads
static constexpr size_t kMaxBlobBytes = 8 << 20;   // RTF/HTML cap
static constexpr size_t kMaxImageBytes = 256 << 20;

static bool OpenClipboardRetry(HWND w) {
  // OLE clipboard owners (Office, browsers, .NET) hold the clipboard open
  // during SetClipboardData, and the update message reaches us while it is
  // still open. Wait up to ~1s, then give up gracefully (never blocks long).
  for (int i = 0; i < 50; i++) {
    if (OpenClipboard(w)) return true;
    Sleep(i < 10 ? 5 : 20);
  }
  return false;
}

static wstring GetSourceApp() {
  HWND owner = GetClipboardOwner();
  if (!owner) return L"";
  DWORD pid = 0;
  GetWindowThreadProcessId(owner, &pid);
  if (!pid) return L"";
  HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!p) return L"";
  wchar_t buf[1024];
  DWORD sz = 1024;
  wstring out;
  if (QueryFullProcessImageNameW(p, 0, buf, &sz) && sz) out = BaseNameW(buf);
  CloseHandle(p);
  return out;
}

static bool CopyGlobal(HGLOBAL h, std::vector<u8>& out) {
  if (!h) return false;
  SIZE_T sz = GlobalSize(h);
  if (!sz || sz > kMaxImageBytes) return false;
  void* p = GlobalLock(h);
  if (!p) return false;
  out.assign((u8*)p, (u8*)p + sz);
  GlobalUnlock(h);
  return true;
}

static wstring CopyGlobalText(HGLOBAL h) {
  if (!h) return L"";
  SIZE_T sz = GlobalSize(h);
  const wchar_t* p = (const wchar_t*)GlobalLock(h);
  if (!p || sz < sizeof(wchar_t)) {
    if (p) GlobalUnlock(h);
    return L"";
  }
  SIZE_T chars = sz / sizeof(wchar_t);
  // clipboard text is not guaranteed NUL-terminated by all apps
  SIZE_T len = 0;
  while (len < chars && p[len]) len++;
  wstring out(p, len);
  GlobalUnlock(h);
  if (out.size() > kMaxTextChars) out.clear();
  return out;
}

static void ParsePngDims(const std::vector<u8>& png, int& w, int& h) {
  w = h = 0;
  // 8-byte signature | 4-byte len | "IHDR" | width(4 BE) height(4 BE)
  if (png.size() >= 24 && png[12] == 'I' && png[13] == 'H' && png[14] == 'D' && png[15] == 'R') {
    w = (png[16] << 24) | (png[17] << 16) | (png[18] << 8) | png[19];
    h = (png[20] << 24) | (png[21] << 16) | (png[22] << 8) | png[23];
  }
}

static size_t DibBitsOffset(const BITMAPINFOHEADER* h) {
  size_t off = h->biSize;
  if (h->biCompression == BI_BITFIELDS && h->biSize == sizeof(BITMAPINFOHEADER)) off += 12;
  if (h->biBitCount <= 8) {
    int colors = h->biClrUsed ? (int)h->biClrUsed : (1 << h->biBitCount);
    off += (size_t)colors * sizeof(RGBQUAD);
  }
  return off;
}

// Crude RTF -> text for preview/search when the source provides no plain text
// (some apps put only RTF on the clipboard).
wstring RtfToText(const std::vector<u8>& rtf) {
  static const char* const kSkipDest[] = {"fonttbl", "colortbl", "stylesheet", "info", "pict",
                                          "header", "footer", "listtable", "listoverridetable",
                                          "rsidtbl", "generator", "themedata", "colorschememapping",
                                          "latentstyles", "datastore", "xmlnstbl", "object"};
  constexpr size_t kMaxOut = 8192;
  wstring out;
  int depth = 0;
  int skipDepth = 0;       // > 0: skipping the destination group opened at this depth
  bool groupStart = false; // just after '{': the next control word names the group
  int ucSkip = 1;          // \ucN: fallback chars to drop after each \uN
  int pendingSkip = 0;     // fallback chars still to drop
  auto emit = [&](wchar_t ch) {
    if (pendingSkip > 0) { pendingSkip--; return; }
    if (!skipDepth && out.size() < kMaxOut) out += ch;
  };
  auto hex = [](u8 h) -> int {
    if (h >= '0' && h <= '9') return h - '0';
    if (h >= 'a' && h <= 'f') return h - 'a' + 10;
    if (h >= 'A' && h <= 'F') return h - 'A' + 10;
    return -1;
  };
  const size_t n = rtf.size();
  for (size_t k = 0; k < n; k++) {
    u8 c = rtf[k];
    if (c == '{') {
      depth++;
      groupStart = true;
      pendingSkip = 0;
      continue;
    }
    if (c == '}') {
      if (skipDepth && depth == skipDepth) skipDepth = 0;  // skipped group closed
      if (depth > 0) depth--;
      groupStart = false;
      pendingSkip = 0;
      continue;
    }
    if (c == '\\') {
      if (k + 1 >= n) break;
      u8 d = rtf[k + 1];
      bool wasGroupStart = groupStart;
      groupStart = false;
      // control symbols: escaped literals and specials
      if (d == '\\' || d == '{' || d == '}') { emit((wchar_t)d); k++; continue; }
      if (d == '~') { emit(L'\xA0'); k++; continue; }
      if (d == '_') { emit(L'-'); k++; continue; }
      if (d == '*') {  // {\* ...}: ignorable destination
        if (wasGroupStart && !skipDepth) skipDepth = depth;
        k++;
        continue;
      }
      if (d == '\'') {  // \'hh: code page byte (treated as Latin-1)
        if (k + 3 < n) {
          int hi = hex(rtf[k + 2]), lo = hex(rtf[k + 3]);
          if (hi >= 0 && lo >= 0) emit((wchar_t)((hi << 4) | lo));
        }
        k += 3;
        continue;
      }
      if (d == '\r' || d == '\n') { emit(L'\n'); k++; continue; }  // \<newline> = \par
      if (!((d >= 'a' && d <= 'z') || (d >= 'A' && d <= 'Z'))) { k++; continue; }
      // control word: letters, optional signed number, optional space delimiter
      size_t j = k + 1, ws = j;
      while (j < n && ((rtf[j] >= 'a' && rtf[j] <= 'z') || (rtf[j] >= 'A' && rtf[j] <= 'Z'))) j++;
      string word((const char*)&rtf[ws], j - ws);
      bool hasNum = false, neg = false;
      long num = 0;
      if (j < n && rtf[j] == '-') { neg = true; j++; }
      while (j < n && rtf[j] >= '0' && rtf[j] <= '9') {
        hasNum = true;
        if (num < 1000000) num = num * 10 + (rtf[j] - '0');
        j++;
      }
      if (neg) num = -num;
      if (j < n && rtf[j] == ' ') j++;
      k = j - 1;

      if (wasGroupStart && !skipDepth) {
        for (auto* dest : kSkipDest)
          if (word == dest) { skipDepth = depth; break; }
      }
      if (word == "par" || word == "line" || word == "row") emit(L'\n');
      else if (word == "tab" || word == "cell") emit(L'\t');
      else if (word == "uc" && hasNum) ucSkip = num < 0 ? 0 : (int)num;
      else if (word == "u" && hasNum) {
        emit((wchar_t)(num < 0 ? num + 65536 : num));
        pendingSkip = ucSkip;
      }
      continue;
    }
    groupStart = false;
    if (c == '\r' || c == '\n') continue;  // raw line breaks are not content
    if (c < 0x20) continue;
    emit((wchar_t)c);
  }
  return out;
}

// Crude HTML -> text for preview/search.
static wstring HtmlToText(const std::vector<u8>& html) {
  wstring in = Utf8ToUtf16((const char*)html.data(), html.size());
  wstring out;
  bool inTag = false;
  for (wchar_t c : in) {
    if (!inTag && c == L'<') inTag = true;
    else if (inTag && c == L'>') inTag = false;
    else if (!inTag) out += c;
    if (out.size() > 8192) break;
  }
  return out;
}

// Password managers mark what they copy as "do not record". Windows' own history
// honours these markers, so ClipVault does too. The clipboard must be open.
static bool MarkedPrivate() {
  static const UINT excl = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
  static const UINT ignore = RegisterClipboardFormatW(L"Clipboard Viewer Ignore");
  static const UINT canInclude = RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
  if (IsClipboardFormatAvailable(excl) || IsClipboardFormatAvailable(ignore)) return true;
  if (IsClipboardFormatAvailable(canInclude)) {
    if (HANDLE h = GetClipboardData(canInclude)) {
      if (const DWORD* v = (const DWORD*)GlobalLock(h)) {
        bool no = GlobalSize(h) >= sizeof(DWORD) && *v == 0;
        GlobalUnlock(h);
        if (no) return true;
      }
    }
  }
  return false;
}

CaptureResult CaptureClipboard() {
  CaptureResult r;
  UINT rtfFmt = RegisterClipboardFormatW(L"Rich Text Format");
  UINT htmlFmt = RegisterClipboardFormatW(L"HTML Format");
  UINT pngFmt = RegisterClipboardFormatW(L"PNG");

  if (!IsClipboardFormatAvailable(CF_UNICODETEXT) &&
      !IsClipboardFormatAvailable(rtfFmt) && !IsClipboardFormatAvailable(htmlFmt) &&
      !IsClipboardFormatAvailable(CF_DIB) && !IsClipboardFormatAvailable(CF_DIBV5) &&
      !IsClipboardFormatAvailable(pngFmt) && !IsClipboardFormatAvailable(CF_HDROP))
    return r;  // formats we don't understand -> skip silently

  if (!OpenClipboardRetry(nullptr)) return r;
  if (MarkedPrivate()) {
    CloseClipboard();
    return r;
  }

  r.srcApp = GetSourceApp();

  // --- always grab the plain text if present (used by every type) ---
  bool hasText = IsClipboardFormatAvailable(CF_UNICODETEXT);
  if (hasText) {
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) r.text = CopyGlobalText((HGLOBAL)h);
  }

  auto bail = [&] {
    CloseClipboard();
    return CaptureResult{};
  };

  // --- priority: image > rtf > html > text > files ---
  // A malformed/unreadable higher-priority format falls through to the next
  // one instead of discarding the whole capture; nothing malformed is accepted.
  //
  // Exception: Office (Excel cells, Word/PowerPoint/OneNote text) puts a
  // rendered picture next to real text + RTF. Text with RTF means the user
  // copied text, so the picture is ignored. Browsers copying an image offer
  // no RTF, so real image copies are unaffected.
  UINT dibFmt = IsClipboardFormatAvailable(CF_DIBV5) ? CF_DIBV5
                : IsClipboardFormatAvailable(CF_DIB) ? CF_DIB : 0;
  bool hasPng = IsClipboardFormatAvailable(pngFmt);
  bool textCopy = IsClipboardFormatAvailable(rtfFmt) &&
                  r.text.find_first_not_of(L" \t\r\n\xFFFC") != wstring::npos;
  if ((dibFmt || hasPng) && !textCopy) {
    bool got = false;
    if (hasPng) {
      std::vector<u8> png;
      if (CopyGlobal((HGLOBAL)GetClipboardData(pngFmt), png) && !png.empty()) {
        int pw = 0, ph = 0;
        ParsePngDims(png, pw, ph);
        // zero dims = malformed payload; >64 MP = decompression bomb: try the DIB
        if (pw > 0 && ph > 0 && (long long)pw * ph <= 64'000'000) {
          r.pngBytes = std::move(png);
          r.contentSize = r.pngBytes.size();
          got = true;
        }
      }
    }
    if (!got && dibFmt) {
      HGLOBAL h = (HGLOBAL)GetClipboardData(dibFmt);
      if (h) {
        SIZE_T sz = GlobalSize(h);
        const void* base = GlobalLock(h);
        if (base && sz && sz <= kMaxImageBytes) {
          const BITMAPINFOHEADER* hdr = (const BITMAPINFOHEADER*)base;
          long long bw = hdr->biWidth;
          long long bh = hdr->biHeight < 0 ? -(long long)hdr->biHeight : hdr->biHeight;
          bool dimsOk = hdr->biSize >= sizeof(BITMAPINFOHEADER) && hdr->biSize <= sz &&
                        bw > 0 && bh > 0 && bw * bh <= 64'000'000 &&  // >64MP: refuse
                        hdr->biBitCount >= 1 && hdr->biBitCount <= 32 &&
                        (hdr->biCompression == BI_RGB || hdr->biCompression == BI_BITFIELDS);
          if (dimsOk) {
            size_t off = DibBitsOffset(hdr);
            // Bounds proof before storing: the buffer must actually contain
            // stride * height pixel bytes (64-bit math: w<=64M, bpp<=32).
            unsigned long long stride = (((unsigned long long)bw * hdr->biBitCount + 31) / 32) * 4;
            unsigned long long need = stride * (unsigned long long)bh;
            if (off < sz && need <= (unsigned long long)(sz - off)) {
              r.dibHeader.assign((u8*)base, (u8*)base + off);
              r.dibBits.assign((u8*)base + off, (u8*)base + sz);
              if (hdr->biSize == sizeof(BITMAPV5HEADER)) {
                const BITMAPV5HEADER* v5 = (const BITMAPV5HEADER*)hdr;
                r.dibHasAlpha = v5->bV5AlphaMask != 0;
              } else {
                r.dibHasAlpha = hdr->biBitCount == 32;
              }
              r.contentSize = sz;
              got = true;
            }
          }
        }
        if (base) GlobalUnlock(h);
      }
    }
    if (got) {
      r.type = ItemType::Image;
      r.ok = true;
      CloseClipboard();
      return r;
    }
    // both image formats unusable -> fall through to rtf/html/text/files
  }

  if (IsClipboardFormatAvailable(rtfFmt)) {
    std::vector<u8> rtf;
    if (CopyGlobal((HGLOBAL)GetClipboardData(rtfFmt), rtf) && !rtf.empty() &&
        rtf.size() <= kMaxBlobBytes) {
      wstring text = r.text.empty() ? RtfToText(rtf) : r.text;
      if (!text.empty()) {
        r.rtfBytes = std::move(rtf);
        r.text = std::move(text);
        r.type = ItemType::Rtf;
        r.contentSize = r.rtfBytes.size();
        r.ok = true;
        CloseClipboard();
        return r;
      }
    }
    // unreadable/degenerate RTF -> fall back to HTML/text below
  }

  if (IsClipboardFormatAvailable(htmlFmt)) {
    std::vector<u8> html;
    if (CopyGlobal((HGLOBAL)GetClipboardData(htmlFmt), html) && !html.empty() &&
        html.size() <= kMaxBlobBytes) {
      wstring text = r.text.empty() ? HtmlToText(html) : r.text;
      if (!text.empty()) {
        r.htmlBytes = std::move(html);
        r.text = std::move(text);
        r.type = ItemType::Html;
        r.contentSize = r.htmlBytes.size();
        r.ok = true;
        CloseClipboard();
        return r;
      }
    }
    // unreadable/degenerate HTML -> fall back to plain text below
  }

  if (!r.text.empty()) {
    r.type = ItemType::Text;
    r.contentSize = r.text.size() * 2;
    r.ok = true;
    CloseClipboard();
    return r;
  }

  if (IsClipboardFormatAvailable(CF_HDROP)) {
    HDROP drop = (HDROP)GetClipboardData(CF_HDROP);
    if (!drop) return bail();
    UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
    u64 totalChars = 0;
    for (UINT k = 0; k < n && k < 128; k++) {
      UINT len = DragQueryFileW(drop, k, nullptr, 0);
      if (!len) continue;
      std::vector<wchar_t> buf(len + 1);
      DragQueryFileW(drop, k, buf.data(), len + 1);
      wstring name(buf.data(), len);
      totalChars += name.size();
      if (totalChars > 200000) break;
      r.files.push_back(std::move(name));
    }
    // NOTE: the HDROP belongs to the clipboard — do not free it (no DragFinish).
    if (r.files.empty()) return bail();
    // preview text = newline-joined names (also the search text)
    for (auto& f : r.files) {
      r.text += f;
      r.text += L'\n';
    }
    r.type = ItemType::Files;
    r.contentSize = r.text.size() * 2;
    r.ok = true;
    CloseClipboard();
    return r;
  }

  CloseClipboard();
  return r;  // unknown combination
}

}  // namespace cv
