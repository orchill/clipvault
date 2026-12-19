#pragma once
#include "util.h"

namespace cv {

std::vector<wstring> SplitSearchTokens(const wstring& lower);

bool ApproxContains(const wstring& text, const wstring& pattern, int maxErrors);

bool SearchMatches(const wstring& textLower, const wstring& appLower,
                   const std::vector<wstring>& tokens, bool fuzzy);

}
