#pragma once
#include "history.h"

namespace cv {

struct ImageJob {
  Item item;
  std::vector<u8> pngBytes;
  std::vector<u8> dibHeader;
  std::vector<u8> dibBits;
  bool dibHasAlpha = false;
  bool thumbOnly = false;
};

struct ImageResult {
  Item item;
  bool thumbOnly = false;
};

void ImagingStart(HWND notifyWnd, UINT msg);
void ImagingStop();
void ImagingPost(std::shared_ptr<ImageJob> job);

bool DibToBgra(const std::vector<u8>& header, const std::vector<u8>& bits, bool alphaHint,
               std::vector<u8>& bgra, int& w, int& h);

u64 PixelHash(const void* bgra, int w, int h, int stride);

bool GetEncoderClsid(const wchar_t* mime, CLSID* out);

}
