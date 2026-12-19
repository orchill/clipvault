#pragma once
#include "history.h"

namespace cv {

struct CaptureResult {
  bool ok = false;
  ItemType type = ItemType::Text;

  wstring text;
  std::vector<u8> rtfBytes;
  std::vector<u8> htmlBytes;

  std::vector<u8> pngBytes;
  std::vector<u8> dibHeader;
  std::vector<u8> dibBits;
  bool dibHasAlpha = false;

  std::vector<wstring> files;

  wstring srcApp;
  u64 contentSize = 0;
};

CaptureResult CaptureClipboard();

wstring RtfToText(const std::vector<u8>& rtf);

}
