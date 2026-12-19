#pragma once
#include "history.h"

namespace cv {

bool RestoreItemToClipboard(const Item& it, HWND owner = nullptr, bool plainText = false);

}
