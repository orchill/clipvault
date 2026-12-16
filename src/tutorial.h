// tutorial.h — the short first-run walkthrough (also opened from Settings -> How it works).
#pragma once

namespace cv {

// Opens the tutorial (or brings it to the front). It can be skipped on every page.
void ShowTutorial();

// A short "what's new" note, shown once after an update. One button closes it.
void ShowWhatsNew();

}  // namespace cv
