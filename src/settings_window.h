// settings_window.h — settings dialog window (native controls, dark themed).
#pragma once

namespace cv {

void OpenSettingsWindow();     // creates/activates the settings window
bool IsSettingsWindowOpen();
void SettingsWindowRefresh();  // re-read settings, fonts and theme (after a commit elsewhere)

}  // namespace cv
