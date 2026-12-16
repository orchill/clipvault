// restore.h — write an item's formats back to the Windows clipboard.
#pragma once
#include "history.h"

namespace cv {

// Writes all captured formats (text+RTF / text+HTML / DIBV5+DIB+PNG / HDROP).
// Returns false when the clipboard is locked or the payload is unavailable.
// `owner` should be a window of this process: with a NULL owner,
// SetClipboardData can fail after EmptyClipboard.
bool RestoreItemToClipboard(const Item& it, HWND owner = nullptr, bool plainText = false);
// plainText: RTF and HTML items are written as unformatted text only.

}  // namespace cv
