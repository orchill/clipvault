// popup.h — the main history popup window (custom painted Win32).
#pragma once
#include "app.h"

namespace cv {

bool CreatePopupWindow(HINSTANCE hInst);
void PopupReset();    // fresh open: clear search/filter/selection
void PopupRefresh();  // contents changed: rebuild view (+ repaint when visible)
void PopupRebuild();  // metrics/theme changed: re-layout + repaint
void PopupActivateSelection(bool plainText = false);
void PopupActivateIndex(int index);  // paste the nth row (0-based); ignored when out of range
void PopupDeleteSelection();
void PopupPinSelection();
void PopupCopySelection();
void PopupMoveSelection(KeyCmd cmd);
void PopupHidePreview();  // close the large image preview (on popup hide)

}  // namespace cv
