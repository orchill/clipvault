// sensitive.h — guesses whether copied text is a card number or an access key.
// Used only by the opt-in "forget after a minute" setting; it can be wrong in
// both directions, which is why that setting is off by default.
#pragma once
#include "util.h"

namespace cv {

bool LooksSensitive(const wstring& text);

}  // namespace cv
