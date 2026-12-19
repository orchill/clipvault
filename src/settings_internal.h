#pragma once
#include "settings_window.h"
#include "backup.h"
#include "version.h"
#include "app.h"
#include "popup.h"
#include "tutorial.h"
#include "ui_draw.h"
#include "winv.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <commdlg.h>
#include <windowsx.h>

#include <functional>

namespace cv {
namespace sui {

using namespace draw;

constexpr wchar_t kVersionText[] = L"ClipVault " CV_VERSION;

constexpr int kClientW = 440;
constexpr int kMargin = 24;
constexpr int kColW = kClientW - 2 * kMargin;
constexpr int kRowH = 36;
constexpr int kHeadH = 28;
constexpr int kGap = 16;
constexpr int kCtlH = 32;

constexpr int ID_EXCLUDE = 2000;
constexpr UINT WM_APP_FOCUSMOVE = WM_APP + 20;

enum class Kind { Toggle, Swatch, Segment, Button, Link, Hotkey, Edit };

struct Control {
  Kind kind = Kind::Toggle;
  std::wstring label;
  RECT r{};
  RECT hit{};
  RECT labelR{};
  RECT nameR{};
  std::vector<std::wstring> opts;
  std::vector<RECT> sub;
  std::function<int()> get;
  std::function<void(int)> set;
  std::function<void()> act;
};

struct TextBlock {
  std::wstring text;
  RECT r;
  bool heading;
};

struct State {
  HWND hwnd = nullptr;
  HWND edit = nullptr;
  std::vector<Control> c;
  std::vector<TextBlock> texts;
  RECT rcStatus{};
  RECT rcEdit{};
  RECT rcFooterLine{};
  RECT rcVersion{};
  std::wstring status;
  int focus = -1;
  int hover = -1;
  int hoverSub = -1;
  bool capturing = false;
  bool kbdFocus = false;
  int lastDpi = 0;
  int clientH = 0;
  HBRUSH surfaceBrush = nullptr;
  COLORREF surfaceFrom = 0;
};

extern State g;

UiCtx& U();
int S(int dip);
int TW(HFONT f, const std::wstring& s);

struct ThemeChoice {
  int mode;
  const wchar_t* name;
};
extern const ThemeChoice kThemes[];
extern const int kThemeCount;
extern const int kScales[];
extern const int kScaleCount;
int ThemeIndex(int mode);

std::function<int()> GetB(bool Settings::*m);
std::function<void(int)> SetB(bool Settings::*m);

void Build();
void Paint(HWND hwnd);
void Redraw();

void CommitExcluded();
void LoadExcluded();
void ExportHistoryUi();
void ImportHistoryUi();
void OpenSettingsFile();

}  // namespace sui
}  // namespace cv
