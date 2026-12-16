// search.h — matching for the popup's search box. Pure functions, unit-tested.
#pragma once
#include "util.h"

namespace cv {

// "foo  bar" -> {"foo","bar"} (input is already lower-case)
std::vector<wstring> SplitSearchTokens(const wstring& lower);

// True when `pattern` appears in `text` with at most `maxErrors` single-character
// mistakes (a wrong, missing or extra letter). maxErrors = 0 is a plain substring test.
bool ApproxContains(const wstring& text, const wstring& pattern, int maxErrors);

// Every token must be found in the item's text or in the name of the app it came from.
// With `fuzzy`, tokens of four or more letters may contain one typo.
bool SearchMatches(const wstring& textLower, const wstring& appLower,
                   const std::vector<wstring>& tokens, bool fuzzy);

}  // namespace cv
