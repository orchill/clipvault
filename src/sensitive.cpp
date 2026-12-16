#include "sensitive.h"

#include <algorithm>

namespace cv {

namespace {

bool LuhnOk(const std::string& digits) {
  int sum = 0;
  bool dbl = false;
  for (size_t i = digits.size(); i-- > 0;) {
    int d = digits[i] - '0';
    if (dbl) {
      d *= 2;
      if (d > 9) d -= 9;
    }
    sum += d;
    dbl = !dbl;
  }
  return sum % 10 == 0;
}

bool StartsWith(const wstring& s, const wchar_t* p) { return s.compare(0, wcslen(p), p) == 0; }

}  // namespace

bool LooksSensitive(const wstring& in, bool includeGenericTokens) {
  // trim whitespace around the copy
  size_t a = in.find_first_not_of(L" \t\r\n"), b = in.find_last_not_of(L" \t\r\n");
  if (a == wstring::npos) return false;
  wstring t = in.substr(a, b - a + 1);
  if (t.size() < 13 || t.size() > 4096) return false;

  if (t.find(L"PRIVATE KEY-----") != wstring::npos && StartsWith(t, L"-----BEGIN")) return true;

  // payment card: 13-19 digits, optionally grouped by spaces or dashes, Luhn-valid
  {
    std::string digits;
    bool ok = true;
    for (wchar_t c : t) {
      if (c >= L'0' && c <= L'9') digits += (char)c;
      else if (c != L' ' && c != L'-') { ok = false; break; }
    }
    if (ok && digits.size() >= 13 && digits.size() <= 19 && LuhnOk(digits)) return true;
  }

  // access keys and tokens: one unbroken word
  if (t.size() > 200 || t.find_first_of(L" \t\r\n") != wstring::npos) return false;
  static const wchar_t* const kPrefixes[] = {L"sk-",  L"ghp_", L"gho_", L"ghs_", L"github_pat_",
                                             L"xoxb-", L"xoxp-", L"AKIA", L"AIza"};
  for (const wchar_t* p : kPrefixes)
    if (StartsWith(t, p) && t.size() >= 20) return true;
  // JWT: three dot-separated parts starting with the base64 of {"
  if (StartsWith(t, L"eyJ") && std::count(t.begin(), t.end(), L'.') == 2) return true;

  // generic secret: long, mixed upper/lower/digit, only token characters.
  // All-hex strings (git hashes, checksums) are deliberately left alone.
  if (!includeGenericTokens || t.size() < 24) return false;
  bool up = false, low = false, dig = false, hexOnly = true;
  for (wchar_t c : t) {
    bool isUp = c >= L'A' && c <= L'Z', isLow = c >= L'a' && c <= L'z', isDig = c >= L'0' && c <= L'9';
    if (!(isUp || isLow || isDig || c == L'_' || c == L'-' || c == L'+' || c == L'/' || c == L'=')) return false;
    up |= isUp;
    low |= isLow;
    dig |= isDig;
    if (!(isDig || (c >= L'a' && c <= L'f') || (c >= L'A' && c <= L'F'))) hexOnly = false;
  }
  return up && low && dig && !hexOnly;
}

}  // namespace cv
