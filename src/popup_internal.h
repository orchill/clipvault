// popup_internal.h — pieces shared by popup.cpp (window + input), popup_paint.cpp
// (drawing, hit testing) and popup_preview.cpp (hover preview). Not for other files.
#pragma once
#include "app.h"

#include <objidl.h>
#include <gdiplus.h>

namespace cv {
namespace popup {

struct PopupState {
  std::vector<Item*> view;
  int sel = 0;
  int scroll = 0;  // first visible row
  int hover = -1;  // view index under cursor, -1 none
  int hoverBtn = 0;  // 0 none, 1 pin, 2 delete
  int chip = 0;    // 0 All, 1 Text, 2 Images, 3 Pinned
  wstring search, searchLower;
  RECT rcHeader{}, rcSearch{}, rcChips{}, rcList{}, rcFooter{}, rcGear{}, rcClose{};
  RECT rcChip[4]{};  // the four filter chips, computed once in Layout()
  int rowH = 0;
  bool dragScroll = false;
  int dragY0 = 0, dragScroll0 = 0;
  bool trackMouse = false;
  int resizeEdges = 0;  // while dragging an edge/corner: EDGE_* bits
  POINT resizeStart{};  // cursor (screen) when the drag began
  RECT resizeRect{};    // window rect when the drag began
  int visibleRows = 1;
  int totalRowsPx = 0;
};

PopupState* S();

// geometry and view
void Layout(HWND hwnd);
void EnsureVisible(PopupState& s);
void RebuildView();
int MaxScroll(PopupState& s);
int RowAtY(PopupState& s, int y);
RECT RowRect(PopupState& s, int idx);
int PinBtnRect(PopupState& s, int idx, RECT* out);
int DelBtnRect(PopupState& s, int idx, RECT* out);
bool InRect(const RECT& r, int x, int y);

// painting
void Paint(HWND hwnd);
// true when the row should show dots instead of the text (card numbers, obvious keys)
bool RowIsHidden(const Item& it);

// hover preview (large image, or the full text of a long item)
void HidePreview();
void UpdatePreviewIntent(HWND hwnd, int row);
void PreviewTimerFired(HWND hwnd);
void TogglePreviewForSelection(HWND hwnd);

inline Gdiplus::Color Gcol(COLORREF c, int a = 255) {
  return Gdiplus::Color((BYTE)a, GetRValue(c), GetGValue(c), GetBValue(c));
}

inline std::unique_ptr<Gdiplus::GraphicsPath> RoundPath(int x, int y, int w, int h, int r) {
  auto p = std::make_unique<Gdiplus::GraphicsPath>();
  if (w <= 0 || h <= 0) return p;
  int d = r * 2;
  if (d > w) d = w;
  if (d > h) d = h;
  p->AddArc(x, y, d, d, 180, 90);
  p->AddArc(x + w - d, y, d, d, 270, 90);
  p->AddArc(x + w - d, y + h - d, d, d, 0, 90);
  p->AddArc(x, y + h - d, d, d, 90, 90);
  p->CloseFigure();
  return p;
}

inline void FillRound(Gdiplus::Graphics& g, int x, int y, int w, int h, int r, COLORREF c, int a = 255) {
  auto p = RoundPath(x, y, w, h, r);
  Gdiplus::SolidBrush b(Gcol(c, a));
  g.FillPath(&b, p.get());
}

}  // namespace popup
}  // namespace cv
