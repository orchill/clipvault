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
void PopupMoveSelection(KeyCmd cmd);
void PopupHidePreview();

}
