#include "search.h"

namespace cv {

std::vector<wstring> SplitSearchTokens(const wstring& lower) {
  std::vector<wstring> out;
  size_t i = 0;
  while (i < lower.size()) {
    size_t a = lower.find_first_not_of(L" \t", i);
    if (a == wstring::npos) break;
    size_t b = lower.find_first_of(L" \t", a);
    if (b == wstring::npos) b = lower.size();
    out.push_back(lower.substr(a, b - a));
    i = b;
  }
  return out;
}

bool ApproxContains(const wstring& text, const wstring& p, int k) {
  if (p.empty()) return true;
  if (k <= 0) return text.find(p) != wstring::npos;
  // Sellers' approximate substring search: column[i] = fewest edits to match p[0..i) ending here.
  const size_t m = p.size();
  const size_t n = text.size() < 2000 ? text.size() : 2000;  // previews only; keeps typing snappy
  std::vector<int> col(m + 1);
  for (size_t i = 0; i <= m; i++) col[i] = (int)i;
  if (col[m] <= k) return true;
  for (size_t j = 0; j < n; j++) {
    int diag = col[0];  // col[0] stays 0: a match may start anywhere
    for (size_t i = 1; i <= m; i++) {
      int up = col[i];
      int cost = (p[i - 1] == text[j]) ? 0 : 1;
      int best = diag + cost;
      if (col[i - 1] + 1 < best) best = col[i - 1] + 1;
      if (up + 1 < best) best = up + 1;
      diag = up;
      col[i] = best;
    }
    if (col[m] <= k) return true;
  }
  return false;
}

bool SearchMatches(const wstring& textLower, const wstring& appLower,
                   const std::vector<wstring>& tokens, bool fuzzy) {
  for (const wstring& t : tokens) {
    if (textLower.find(t) != wstring::npos || (!appLower.empty() && appLower.find(t) != wstring::npos))
      continue;
    if (fuzzy && t.size() >= 4 &&
        (ApproxContains(textLower, t, 1) || (!appLower.empty() && ApproxContains(appLower, t, 1))))
      continue;
    return false;
  }
  return true;
}

}  // namespace cv
