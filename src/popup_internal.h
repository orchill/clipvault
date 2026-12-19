#pragma once
#include "app.h"

#include <objidl.h>
#include <gdiplus.h>

namespace cv {
namespace popup {

struct PopupState {
  std::vector<Item*> view;
  int sel = 0;
  int scroll = 0;
  int hover = -1;
  int hoverBtn = 0;
  int chip = 0;
  wstring search, searchLower;
  RECT rcHeader{}, rcSearch{}, rcChips{}, rcList{}, rcFooter{}, rcGear{}, rcClose{};
  RECT rcChip[5]{};
  int rowH = 0;
  bool dragScroll = false;
  int dragY0 = 0, dragScroll0 = 0;
  bool trackMouse = false;
  int resizeEdges = 0;
  POINT resizeStart{};
  RECT resizeRect{};
  int visibleRows = 1;
  int totalRowsPx = 0;
  std::vector<i64> marked;
};

PopupState* S();

bool IsMarked(const PopupState& s, i64 id);
void ToggleMark(PopupState& s, i64 id);
std::vector<Item*> MarkedItems(PopupState& s);
bool CanEdit(const Item& it);

void Layout(HWND hwnd);
void EnsureVisible(PopupState& s);
void RebuildView();
int MaxScroll(PopupState& s);
int RowAtY(PopupState& s, int y);
RECT RowRect(PopupState& s, int idx);
int PinBtnRect(PopupState& s, int idx, RECT* out);
int DelBtnRect(PopupState& s, int idx, RECT* out);
bool InRect(const RECT& r, int x, int y);

void Paint(HWND hwnd);

LRESULT OnMouseMove(HWND hwnd, LPARAM lParam);
LRESULT OnMouseLeave(HWND hwnd);
LRESULT OnMouseWheel(HWND hwnd, WPARAM wParam);
LRESULT OnLButtonDown(HWND hwnd, LPARAM lParam);
LRESULT OnLButtonDblClk(HWND hwnd, LPARAM lParam);
LRESULT OnLButtonUp(HWND hwnd);
LRESULT OnRButtonUp(HWND hwnd, LPARAM lParam);
LRESULT OnSetCursor(HWND hwnd);


bool RowIsHidden(const Item& it);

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

}
}
