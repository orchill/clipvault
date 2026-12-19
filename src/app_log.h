#pragma once
#include "app.h"

#include <cstdio>

inline FILE* alog() {
  static bool enabled = [] {
    wchar_t buf[8] = {};
    DWORD n = GetEnvironmentVariableW(L"CLIPVAULT_DEBUG", buf, 8);
    return n > 0 && n < 8 && buf[0] != L'0';
  }();
  static FILE* f = nullptr;
  if (!enabled) return nullptr;
  if (!f) f = _wfopen((cv::DataDir() + L"\\app.log").c_str(), L"a");
  return f;
}
#define ALOG(...) do { FILE* f = alog(); if (f) { fprintf(f, "%llu ", (unsigned long long)GetTickCount64()); fprintf(f, __VA_ARGS__); fprintf(f, "\n"); fflush(f); } } while (0)
