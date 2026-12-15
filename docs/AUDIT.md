# ClipVault audit and theme handoff

This file hands off a code audit and theme plan so work can continue in any editor.

- **Audited commit:** `0f2dc75` (15 Dec 2026). Line numbers below refer to that commit.
- **Scope:** read-only review. No code was changed as part of the audit.
- **Stack:** native Windows clipboard manager, C++20, raw Win32 + GDI/GDI+ custom painting, about 5,700 lines.
- **Not built or run:** the review was done without a Windows build. Items marked **(unverified)** come from reading the code and should be reproduced on Windows before fixing. Every item should be confirmed on Windows after its fix.

## Status legend

Use the checkboxes to track progress. Suggested order is top to bottom.

## 1. Likely bugs (most important first)

- [ ] **1. Double-click to paste never fires.**
  The popup's window class has no `CS_DBLCLKS` style (`src/popup.cpp:1083`), so the `WM_LBUTTONDBLCLK` handler (`src/popup.cpp:937`) is dead code. Side effect: a fast double-click on a row's delete icon deletes two items.
  *Fix idea:* add `CS_DBLCLKS` to the class style, and make sure the delete-icon hit test ignores the double-click message.

- [ ] **2. "Large preview when hovering images" isn't saved.**
  `hoverPreview` (`src/settings.h:34`) is missing from `Settings::Load` and `Settings::Save` (`src/settings.cpp`, the `kKnown` list and the `Save` body). It resets to on at every restart.

- [ ] **3. Turning off "Save history between restarts" still leaves data on disk.**
  `Storage::Save` just returns when persistence is off (`src/storage.cpp`, `Save`), so the old `items.json` stays. Image, RTF, HTML and long-text blobs are still written to `blobs\` (`src/app.cpp:282-301`, `src/imaging.cpp:85,113`) and are never cleaned up if the session ends without "Clear on exit". This contradicts the privacy section of the README.
  *Fix idea:* when persistence is off, delete `items.json` and sweep `blobs\` on save/exit (or keep blobs in memory or a temp dir).

- [ ] **4. Pasting an image back from history probably adds a duplicate entry. (unverified)**
  The `selfWrite` guard is cleared right after writing (`src/app.cpp:364-366`), but `WM_CLIPBOARDUPDATE` is delivered later, so only the hash echo guard works. Image hashes differ by path: DIB captures hash pixels (`src/imaging.cpp:103`), PNG captures hash file bytes (`src/app.cpp:237`, `src/imaging.cpp:83`). Restore writes a PNG, which is re-captured with a different hash. For RTF/HTML the echo guard runs before their hash is computed (`src/app.cpp:254` vs `296-300`).
  *Fix idea:* compare clipboard sequence numbers (`GetClipboardSequenceNumber`) instead of a bool, and hash images the same way on every path.

- [ ] **5. Re-copying something doesn't move it to the top when nothing is pinned.**
  The move-to-top branch requires `pinnedCount_ > 0` (`src/history.cpp:54`). The timestamp updates, but the item stays where it was until restart.

- [ ] **6. Thumbnail leak on duplicate image copies.**
  `History::Add` returns 0 for a duplicate without freeing the incoming item's GDI+ thumbnail (`src/history.cpp:46-61`, caller `src/app.cpp:351`). `Item` has no destructor. About 37 KB leaks per repeated image copy.
  *Fix idea:* give `Item` RAII ownership of the thumbnail (e.g. `std::unique_ptr<Gdiplus::Bitmap>`).

- [ ] **7. RTF-only clipboard content is dropped.**
  In `RtfToText` the skip flag for `\fonttbl`/`\colortbl` only resets when nesting depth returns to 0 (`src/capture.cpp:102-107`), so everything after the font table is skipped, the text comes out empty, and the item is rejected. Escaped `\{` `\}` also miscount depth (`src/capture.cpp:110-135`).
  *Fix idea:* record the depth where skipping started and stop skipping when the group at that depth closes; handle `\{`, `\}`, `\\` as literals before counting braces.

- [ ] **8. Office copies may be saved as images. (unverified)**
  Image formats win whenever `CF_DIB` is available (`src/capture.cpp:189-192`). Excel, PowerPoint and OneNote put a bitmap next to the text, so copied cells or text can land as a picture.
  *Fix idea:* prefer text/RTF/HTML when they are present alongside `CF_DIB`, or detect Office formats.

- [ ] **9. A conflicting shortcut can be saved.**
  `hotkeyConflict` is set (`src/settings_window.cpp:274`) but never checked when saving, so the user can end up with no working shortcut.

- [ ] **10. Alt-based shortcuts can't be recorded.**
  The capture handler only listens to `WM_KEYDOWN` (`src/settings_window.cpp:381`). Alt+key arrives as `WM_SYSKEYDOWN`.

- [ ] **11. "Allow duplicates" mode can delete a blob that's in use.**
  When history is full, the oldest item is evicted and its blob GC'd before the new item is inserted (`src/history.cpp:64-77`). If both share the same content hash, the new item points at a deleted file.
  *Fix idea:* insert first, then evict and GC (or check refcount by hash before deleting).

- [ ] **12. The `/background` launch argument is ignored.**
  The Run key adds `/background` (`src/settings.cpp`, `ApplyRunKey`), but `src/main.cpp:50` only checks `nCmdShow` and the setting. If the user unchecks "Start minimized", the popup appears at every login.
  *Fix idea:* also treat `/background` on the command line as background.

- [ ] **13. Clipboard is written with a NULL owner.**
  `ClipboardWriter(nullptr)` (`src/restore.cpp:14,169,184`). Microsoft's docs say `SetClipboardData` can fail after `EmptyClipboard` with a NULL owner. Passing `hwndMain` is safer.

- [ ] **14. Tray click to close may reopen the popup. (unverified)**
  Clicking the tray icon deactivates the popup, which hides it (`src/popup.cpp:781`), then `WM_LBUTTONUP` toggles it back on (`src/app.cpp:579`).
  *Fix idea:* remember the time the popup was hidden by deactivation and ignore a tray toggle within a short window.

- [ ] **15. Config values aren't range-checked.**
  `dupMode`, `themeMode`, `autoCleanDays`, `maxImageMB` (`src/settings.cpp`, `Load`). A negative `maxImageMB` disables the image budget, and 0 deletes every unpinned image.
  *Fix idea:* clamp each value to its valid range on load.

- [ ] **16. Smaller items**
  - Shortcut labels are cut off ("Page Down", "Num Lock") by an 8-char buffer, and arrow/Insert/Delete keys show numpad names (`HotkeyToString`, `src/settings.cpp`). Set the extended-key bit when calling `GetKeyNameText`.
  - The debug log dereferences `it` before the null check (`src/app.cpp:362-363`).
  - Text cut at 65,536 chars can split an emoji's surrogate pair (`src/app.cpp:278`).
  - Deleting or pinning from the popup doesn't shrink its height (`src/popup.cpp`, `PopupDeleteSelection`).
  - `rowHImage` is computed but unused (`src/theme.cpp:150`).
  - `src/theme.cpp:70` cites a `final_report.md` that isn't in the repo.
  - There's no startup sweep for orphaned blobs.

### Accessibility

In Phosphor Dark, `textMuted #69756C` is 3.85:1 on the background, 3.55:1 on surfaces and 2.88:1 on hover. It's used for the meta line, footer and search placeholder, which fails WCAG AA's 4.5:1 for body text. The tests only enforce 3.5:1 for dark (`tests/test_core.cpp`, `testThemeContrast`). Phosphor Light passes.

## 2. Current styling and theming setup

- **No CSS or framework.** Everything is painted by hand with GDI (text) and GDI+ (shapes, images). The search box is a native EDIT control colored via `WM_CTLCOLOREDIT`.
- **Palette:** one `Theme` struct with 18 color roles (`src/theme.h`), filled in by `BuildTheme()` (`src/theme.cpp:44-90`). Rendering code uses only these roles, with no raw hex, so swapping colors is cheap.
- **Themes:** Phosphor Dark (default), Phosphor Light, and System (follows the Windows apps light/dark toggle). `ThemeMode` enum: System=0, Dark=1, Light=2. The Settings combo index equals the enum value (`src/settings_window.cpp:~493`). Switching is live through `ApplySettingsChanged` and `WM_SETTINGCHANGE`.
- **Fonts** (`UiCtx::ApplyDpi`, `src/theme.cpp:136-145`): Segoe UI 9pt regular and semibold, 8pt small, Consolas 8pt for metadata, Segoe Fluent Icons or Segoe MDL2 Assets for glyphs.
- **Metrics** (`src/theme.cpp:147-159`): row 44 or 56 DIP (compact or comfortable), padding 10, search 36, chips 28, header 30, footer 28, corner radius 2, popup 432×560.
- **Not centralized:** about 80 inline `S(n)` spacing literals in `src/popup.cpp` and `src/settings_window.cpp`. The settings window also has its own layout constants (`kW 460`, `kMargin 16`, `y += 27`). The app icon is generated by `tools/gen_icon.cpp` in the Phosphor style.
- **Docs and tests:** `DESIGN.md` §8a documents the palette, and `testThemeContrast` guards contrast.

## 3. Design guide takeaways

Source: https://griffinwooldridge.com/guide (v1.0). The guide is written for web projects (CSS tokens, Inter, 375/1280 px breakpoints). What carries over to this Win32 app:

- **Colors:** the guide's roles (background, surface, text, dim text, border, accent, accent text, danger, success) map directly onto `Theme`. The app needs four extra roles the guide doesn't define: hover, elevated/selected, idle chip, scrollbar. Derive these from the base roles. The guide's starter values (accent `#0d7fd0` light, `#3b9be6` dark) are placeholders to replace with your own brand color.
- **Radius:** 6 px for controls and 12 px for cards, instead of today's 2. This moves away from the "blocky" look.
- **Spacing:** a 4 px grid (4, 8, 12, 16, 24…). Current values such as 6, 10 and 26 are off-grid.
- **Type:** weights 400 and 600 only, which the app already uses. Inter isn't installed on Windows, so it would have to be embedded (`AddFontMemResourceEx`, about 300 KB more exe), or the app keeps Segoe UI.
- **Contrast and focus:** 4.5:1 minimum (fixes the dark muted text above). A visible 2 px accent focus ring for keyboard focus.
- **Motion:** one entrance animation or none. The app has none, which already fits. No glow or gradients, which the app already follows.

## 4. Suggested way to install a new theme

1. Add a `ThemeMode` value and a palette branch in `BuildTheme`, plus a combo entry in the settings window (keep combo index == enum value, or map explicitly).
2. Move radius and spacing into `UiCtx` as named tokens, and replace the inline `S(n)` literals in `src/popup.cpp` and `src/settings_window.cpp`.
3. Extend `testThemeContrast` to require 4.5:1 for text roles in every palette.
4. Update `DESIGN.md` §8a, and regenerate the icon (`tools/gen_icon.cpp`) if the accent changes.

## 5. Open decisions (owner to decide before theme work)

- [ ] **Accent / brand color.** The guide's blue is only a placeholder.
- [ ] **Replace or add.** Replace the Phosphor themes, or add the new theme alongside them.
- [ ] **Font.** Embed Inter (about 300 KB larger exe) or keep Segoe UI.
