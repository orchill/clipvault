// sensitive.h — guesses whether copied text is a card number or an access key.
// Used only by the opt-in "forget after a minute" setting; it can be wrong in
// both directions, which is why that setting is off by default.
#pragma once
#include "util.h"

namespace cv {

// includeGenericTokens = false limits it to the clear-cut cases (card numbers, well-known key
// prefixes, JWTs, private key blocks), which is what the list uses to hide a row.
bool LooksSensitive(const wstring& text, bool includeGenericTokens = true);

}  // namespace cv
