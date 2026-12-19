# 📋 ClipVault

A lightweight, **native Windows clipboard manager**. ClipVault sits in your system tray, remembers everything you copy, and brings it back with a single keystroke.

<p align="center">
  <a href="https://github.com/orchill/clipvault/releases/latest"><img alt="Download ClipVault for Windows" src="https://img.shields.io/badge/%E2%AC%87%20DOWNLOAD-ClipVault%20for%20Windows-D99BB5?style=for-the-badge&labelColor=1C191B" height="48"></a>
</p>

![popup](screenshots/popup.png)

See [CHANGELOG.md](CHANGELOG.md) for what changed in each version.

## Install

Download from the [Releases](https://github.com/orchill/clipvault/releases) page:

- **`ClipVault_<version>_x64-setup.exe`** (recommended) — installs for your user only, no admin prompt, into a single folder (`%LOCALAPPDATA%\Programs\ClipVault`). Uninstall from Windows Settings → Apps; your clipboard history is kept unless you choose to delete it.
- **`ClipVault_<version>_x64-portable.zip`** — unzip anywhere and run `ClipVault.exe`.
- `SHA256SUMS.txt` — checksums for both downloads.

To update later, right-click the tray icon and choose **Check for updates…** (or use the same link in Settings). Installed copies update themselves after you confirm; the portable zip just opens the download page.

The executables are not code-signed, so Windows SmartScreen may show a warning the first time you run them.

## How it works

1. Copy anything, from anywhere — ClipVault records it in the background.
2. Press `Ctrl+Shift+V` (configurable) to open your history.
3. Search or filter, then press `Enter` to paste the entry back.

## Features

- **Full history** of text, rich text (RTF), HTML, emojis, fancy Unicode, images and copied files
- **Format-preserving restore** — an image goes back as an image, RTF as RTF, files as a file list
- **Search as you type** plus filters: All / Text / Images / Pinned / Snippets. It also matches the app a copy came from (try "chrome") and forgives a typo when nothing matches exactly
- **Pin** the entries you use often — pinned items never age out
- **Snippets** — text you reuse. Save an entry as a snippet from the right-click menu, or press `Ctrl+N` to write one. Snippets have their own filter and stay when you clear history
- **Pick several** entries with `Ctrl`+click and paste them together, or one at a time
- **Edit** an entry before pasting it (`F2` or right-click)
- **Duplicate handling** — copying the same thing again moves it to the top
- **Large preview** on hover for images and long text (press `Tab` to peek at the selected item); right-click an image for *Open image*
- **Resizable** — drag any edge or corner of the list to make it bigger or smaller (it remembers), or pick Small / Normal / Large / Extra large under Settings → Size to scale everything
- **Simple and easy to start** — a short skippable tutorial on first launch, a handful of settings, and eight themes (Rose by default; Sage, Lavender, Sky, Apricot, Dark, Light, or match Windows) with 4.5:1 text contrast
- **System tray** integration: open, pause monitoring, paste-on-Enter, start with Windows, clear history

## Using Win+V (experimental)

Windows keeps the `Win+V` shortcut for its own clipboard history, so an app cannot simply register it. If you want ClipVault to replace it, Settings has an opt-in **Windows+V (experimental)** section with two independent switches:

- **Open ClipVault with Win+V** — ClipVault watches the keyboard with a low-level keyboard hook, catches `Win+V` before Windows does, and opens itself instead. Nothing in Windows is changed. Some antivirus programs report any keyboard hook as suspicious, which is why it is off by default.
- **Turn off Windows' own clipboard history** — flips the same switch as *Settings → System → Clipboard* (`HKCU\Software\Microsoft\Clipboard\EnableClipboardHistory`). Before changing it, ClipVault saves your current value to `%LOCALAPPDATA%\ClipVault\windows-clipboard-backup.reg`; double-click that file to undo it by hand, turn the switch off in ClipVault, or uninstall ClipVault (the uninstaller restores it).

If you would rather not use a built-in keyboard hook, PowerToys works too: install it, open *Keyboard Manager → Remap a shortcut*, and map `Win + V` to `Ctrl + Shift + V` (or whatever shortcut you chose for ClipVault). PowerToys is a signed Microsoft program, so antivirus tools do not flag it, and removing the remap restores Windows' own `Win+V`.

Both built-in switches are reversible, and neither touches system files. Only plain `Win+V` is handled; `Win+Shift+V`, `Ctrl+Win+V` and similar combinations are left to other programs. It is experimental: it has been unit-tested but not on every Windows build, so make sure you are comfortable undoing the change before you try it.

## Privacy

Your history stays on your machine: nothing you copy is ever uploaded, and there is no telemetry and no account. The only thing ClipVault connects to is GitHub: when you click **Check for updates**, and once a day if you turn on "Check for updates once a day" in Settings (it is off by default). While ClipVault runs it keeps one backup copy of your history file (refreshed every ten minutes) so a crash cannot lose it; the copy is deleted when you quit, clear history or turn on the forget setting. Password managers such as KeePass and Bitwarden are ignored by default. You can pause monitoring, delete entries, clear history, disable persistence, and exclude specific apps from ever being recorded. Copies that a password manager marks as private are skipped automatically, and an optional setting forgets copied card numbers and access keys after a minute (it guesses from the text, so it is off by default). Card numbers and obvious keys also show as dots in the list so they are not readable over your shoulder.

## Performance

- **0% CPU while idle** — event-driven, no polling, no background scanning
- **Low, fixed memory** — text previews are capped, images live on disk, only small thumbnails stay in RAM
- **~1 MB executable** — statically linked, no runtime dependencies
- Disk writes are debounced and deduplicated — identical copies share one file

## Building

You need Windows 10 (1607+) or 11, and either Visual Studio Build Tools (C++ workload) or MinGW-w64 (`g++` + `windres` on PATH).

```bat
build.bat
```

or with CMake (Ninja + MinGW shown; with Visual Studio's default generator the binaries land in `build\Release\`):

```bat
cmake -S . -B build -G Ninja
cmake --build build
```

Run `ClipVault.exe` — it lives in the tray. Press `Ctrl+Shift+V` to open your history.

Run the test suite (never touches your real history):

```bat
cmake --build build --target test_core
build\test_core.exe
```

## Shortcuts

| Key | Action |
|-----|--------|
| `Ctrl+Shift+V` | Open / close history |
| `↑` / `↓` | Select an entry |
| `Enter` | Paste it back |
| `Shift+Enter` | Paste without formatting |
| `Alt+1` – `Alt+9` | Paste one of the first nine entries |
| `Tab` | Peek at the whole selected entry |
| `Ctrl+P` | Pin / unpin |
| `Ctrl+click` or `Ctrl+Space` | Pick several entries; `Enter` pastes them together, one per line |
| `Ctrl+Enter` | Paste the picked entries one at a time (press your shortcut for each next one) |
| `F2` | Edit the selected entry |
| `Ctrl+N` | Write a new snippet |
| `Del` | Delete entry |
| `Esc` | Close |

## Settings

![settings](screenshots/settings.png)

Settings is one short window with changes applied immediately:

- **General** — the shortcut, start with Windows, paste when you press Enter, paste with a single click, group items by app, remember history after restart, check for updates once a day
- **Appearance** — theme (Rose by default; Sage, Lavender, Sky, Apricot, Dark, Light or match Windows) and Size
- **Windows+V (experimental)** — see above
- **Privacy** — forget card numbers and keys after a minute, apps to ignore, Clear history, and Export / Import of your history to a `.cvbackup` file (not encrypted, so keep it private)

*How it works* replays the first-run tutorial. Less common options — history size (100 by default), image storage limit, duplicate handling, auto-clean, row density, image preview, tray icon, start hidden and clear-on-exit — have sensible defaults and live in `config.json`; *Open settings file* opens it.

## Notes

- Don't type test strings into a PowerShell console to check Unicode — its codepage can mangle the characters *before* they reach the clipboard. Copy from a real app and paste back into Notepad.
- Emoji render as monochrome outlines in the list (a GDI limitation); the underlying characters are preserved exactly and paste correctly.

<p align="center">
  <a href="https://github.com/orchill/clipvault/releases/latest"><img alt="Download ClipVault" src="https://img.shields.io/badge/%E2%AC%87%20DOWNLOAD-Get%20the%20latest%20release-D99BB5?style=for-the-badge&labelColor=1C191B" height="40"></a>
</p>

## License

MIT — see [LICENSE](LICENSE).
