#pragma once
#include "app.h"

namespace cv {

bool CreatePopupWindow(HINSTANCE hInst);
void PopupReset();
void PopupRefresh();
void PopupRebuild();
void PopupActivateSelection(bool plainText = false);
void PopupActivateIndex(int index);
void PopupDeleteSelection();
void PopupPinSelection();
void PopupCopySelection();
void PopupToggleMark();
void PopupStartQueue();
void PopupEditItem(i64 id);
void PopupEditSelection();
void PopupNewSnippet();
void PopupMoveSelection(KeyCmd cmd);
void PopupHidePreview();

}
