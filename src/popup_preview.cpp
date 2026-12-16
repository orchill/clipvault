// popup_preview.cpp — the large hover preview shown next to the popup.
#include "popup_internal.h"

#include <dwmapi.h>

namespace cv {
namespace popup {

namespace {

// ---------------- large image hover preview ----------------

HWND g_hwndPreview = nullptr;                 // borderless topmost preview window
std::unique_ptr<Gdiplus::Bitmap> g_previewBmp;  // decoded full image, only while shown
wstring g_previewText;                        // full text of a long item, only while shown
int g_previewRow = -1;                        // view index being previewed / pending

LRESULT CALLBACK PreviewProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
  switch (msg) {
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(hwnd, &ps);
      RECT rc;
      GetClientRect(hwnd, &rc);
      Theme& t = A().ui.th;
      HBRUSH b = CreateSolidBrush(t.surface);
      FillRect(dc, &rc, b);
      DeleteObject(b);
      Gdiplus::Graphics g(dc);
      g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
      g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
      if (!g_previewText.empty()) {
        UiCtx& u = A().ui;
        HFONT old = (HFONT)SelectObject(dc, u.hUi);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, t.text);
        RECT tr = {u.S(12), u.S(10), rc.right - u.S(12), rc.bottom - u.S(10)};
        DrawTextW(dc, g_previewText.c_str(), (int)g_previewText.size(), &tr,
                  DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX | DT_END_ELLIPSIS | DT_EDITCONTROL);
        SelectObject(dc, old);
      } else if (g_previewBmp) {
        UINT iw = g_previewBmp->GetWidth(), ih = g_previewBmp->GetHeight();
        if (iw && ih) {
          int bw = rc.right - 2, bh = rc.bottom - 2;
          double scale = ((double)bw / iw < (double)bh / ih) ? (double)bw / iw : (double)bh / ih;
          if (scale > 2.0) scale = 2.0;  // small images: don't upscale into a blur
          int dw = (int)(iw * scale), dh = (int)(ih * scale);
          Gdiplus::Rect dst((rc.right - dw) / 2, (rc.bottom - dh) / 2, dw, dh);
          g.DrawImage(g_previewBmp.get(), dst, 0, 0, (int)iw, (int)ih, Gdiplus::UnitPixel);
        }
      }
      Gdiplus::Pen pen(Gcol(t.sep));
      g.DrawRectangle(&pen, 0, 0, rc.right - 1, rc.bottom - 1);
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_ERASEBKGND:
      return 1;
    default:
      return DefWindowProcW(hwnd, msg, w, l);
  }
}

}  // namespace

void HidePreview() {
  App& a = A();
  if (a.hwndMain) KillTimer(a.hwndMain, TIMER_PREVIEW);
  g_previewRow = -1;
  if (g_hwndPreview && IsWindowVisible(g_hwndPreview)) ShowWindow(g_hwndPreview, SW_HIDE);
  g_previewBmp.reset();
  g_previewText.clear();
}

static void ShowPreview(PopupState& s, Item* it, int row) {
  App& a = A();
  UiCtx& u = a.ui;
  if (!it) return;
  const bool isText = it->type != ItemType::Image;
  if (!isText && it->imgFile.empty()) return;
  std::unique_ptr<Gdiplus::Bitmap> src;
  if (!isText) {
    wstring path = BlobDir() + L"\\" + Utf8ToUtf16(it->imgFile);
    src.reset(new Gdiplus::Bitmap(path.c_str()));
    if (src->GetLastStatus() != Gdiplus::Ok || (unsigned long long)src->GetWidth() * src->GetHeight() > 64000000ull)
      return;  // unreadable, or larger than a capture can be: never decode it
  }

  if (!g_hwndPreview) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = PreviewProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"ClipVaultPreview";
    RegisterClassExW(&wc);
    // LAYERED + TRANSPARENT: mouse input passes through, so the popup beneath
    // keeps working even when a large preview overlaps it
    g_hwndPreview = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT,
        L"ClipVaultPreview", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
        GetModuleHandleW(nullptr), nullptr);
    if (g_hwndPreview) {
      DWORD pref = 2;
      DwmSetWindowAttribute(g_hwndPreview, 33, &pref, sizeof(pref));
      SetLayeredWindowAttributes(g_hwndPreview, 0, 255, LWA_ALPHA);
    }
  }

  UINT iw = isText ? 1 : src->GetWidth(), ih = isText ? 1 : src->GetHeight();
  if (!iw || !ih) return;

  // size: proportional to the monitor work area so full-desktop captures show
  // large, clamped so nothing leaves the screen; small images upscale max 2x
  RECT pr;
  GetWindowRect(a.hwndMain, &pr);
  HMONITOR mon = MonitorFromWindow(a.hwndMain, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi{};
  mi.cbSize = sizeof(mi);
  GetMonitorInfoW(mon, &mi);
  int workW = mi.rcWork.right - mi.rcWork.left;
  int workH = mi.rcWork.bottom - mi.rcWork.top;
  int maxW = workW * 55 / 100, maxH = workH * 70 / 100;
  double scale = ((double)maxW / iw < (double)maxH / ih) ? (double)maxW / iw : (double)maxH / ih;
  if (scale > 2.0) scale = 2.0;
  int w = (int)(iw * scale), h = (int)(ih * scale);
  wstring text;
  if (isText) {
    // first ~4000 characters, wrapped to a readable width, as tall as it needs (within the screen)
    text = it->text.substr(0, 4000);
    for (size_t k = 0; k < text.size(); k++)
      if (text[k] == L'\r') text.erase(k--, 1);
    w = u.S(460);
    if (w > workW * 55 / 100) w = workW * 55 / 100;
    HDC mdc = GetDC(a.hwndMain);
    HFONT oldFont = (HFONT)SelectObject(mdc, u.hUi);
    RECT calc = {0, 0, w - u.S(24), 0};
    DrawTextW(mdc, text.c_str(), (int)text.size(), &calc, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
    SelectObject(mdc, oldFont);
    ReleaseDC(a.hwndMain, mdc);
    h = calc.bottom + u.S(20);
    if (h > maxH) h = maxH;
  }

  // position: beside the popup when it fits, otherwise centered over the work
  // area (the preview is click-through, so the popup keeps working beneath it)
  int x;
  if (pr.right + u.S(10) + w <= mi.rcWork.right)
    x = pr.right + u.S(10);
  else if (pr.left - u.S(10) - w >= mi.rcWork.left)
    x = pr.left - u.S(10) - w;
  else
    x = mi.rcWork.left + (workW - w) / 2;
  RECT rr = RowRect(s, row);
  POINT pt{rr.left, (rr.top + rr.bottom) / 2};
  ClientToScreen(a.hwndMain, &pt);
  int y = pt.y - h / 2;
  if (y < mi.rcWork.top) y = mi.rcWork.top;
  if (y + h > mi.rcWork.bottom) y = mi.rcWork.bottom - h;

  g_previewBmp = std::move(src);
  g_previewText = text;
  SetWindowPos(g_hwndPreview, HWND_TOPMOST, x, y, w, h, SWP_SHOWWINDOW | SWP_NOACTIVATE);
  InvalidateRect(g_hwndPreview, nullptr, FALSE);
}

void UpdatePreviewIntent(HWND hwnd, int row) {
  PopupState& s = *S();
  Settings& st = Settings::I();
  bool eligible = false, isText = false;
  if (st.hoverPreview && row >= 0 && row < (int)s.view.size()) {
    const Item& it = *s.view[row];
    if (it.type == ItemType::Image) {
      eligible = !it.imgFile.empty();
    } else if (it.type != ItemType::Files) {
      // text that does not fit on the row's single line (and is not hidden as a secret)
      isText = eligible = !RowIsHidden(it) && (it.text.size() > 90 || it.text.find(L'\n') != wstring::npos);
    }
  }
  if (!eligible) {
    if (g_previewRow != -1) HidePreview();
    return;
  }
  if (row == g_previewRow) return;  // already pending or showing for this row
  HidePreview();
  g_previewRow = row;
  SetTimer(hwnd, TIMER_PREVIEW, isText ? 900 : 1500, nullptr);
}

void PreviewTimerFired(HWND hwnd) {
  KillTimer(hwnd, TIMER_PREVIEW);
  PopupState& s = *S();
  if (g_previewRow < 0 || g_previewRow >= (int)s.view.size()) { HidePreview(); return; }
  Item* it = s.view[g_previewRow];
  ShowPreview(s, it, g_previewRow);
}

// Tab: show or hide the preview of the selected row right away
void TogglePreviewForSelection(HWND hwnd) {
  PopupState& s = *S();
  if (g_previewRow >= 0) { HidePreview(); return; }
  if (s.sel < 0 || s.sel >= (int)s.view.size()) return;
  const Item& it = *s.view[s.sel];
  if (it.type == ItemType::Files || RowIsHidden(it)) return;
  g_previewRow = s.sel;
  PreviewTimerFired(hwnd);
}

}  // namespace popup
}  // namespace cv
