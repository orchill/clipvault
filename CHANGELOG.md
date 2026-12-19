# Changelog

## 1.8.2
- If saving your history fails once, ClipVault no longer refreshes the backup copy from the old file when it tries again.

## 1.8.1
- The history backup copy is now removed as soon as you delete or edit an item, so removed text does not linger in it.

## 1.8.0
- Pick several items with `Ctrl`+click (or `Ctrl+Space`) and press `Enter` to paste them together, one per line.
- `Ctrl+Enter` pastes the picked items one at a time: press your shortcut again for each next item. Stop it from the tray menu.
- **Snippets**: keep text you reuse. Right-click an item and choose Save as snippet, or press `Ctrl+N` to write one. Snippets stay when you clear history.
- Edit an item before pasting it: right-click and choose Edit, or press `F2`.
- New option, **Group items by app**, in Settings.
- Password managers (KeePass, KeePassXC, Bitwarden, 1Password, Dashlane, NordPass, Enpass) are ignored by default on new installs.
- ClipVault keeps a backup copy of your history while it runs and uses it if the main file is damaged. It is removed when you quit, clear history, or turn on the forget setting.

## 1.7.5
- Nothing changes in how ClipVault works. The code was tidied: the large files were split into smaller ones and the comments were removed.

## 1.7.4
- New setting, **Paste with a single click**: one click on an item pastes it, instead of a double-click. Off by default.

## 1.7.3
- Pictures are checked against the size limit again whenever ClipVault opens them (thumbnails, preview, paste), and the backup importer reads JPEG headers more carefully.

## 1.7.2
- Importing a history backup also checks the full PNG signature, refuses pictures larger than a screen capture can be, and only accepts file types that fit the item.

## 1.7.1
- Importing a history backup is stricter: files must belong to the item that names them, pictures must be real PNG or JPEG files, and sizes come from the files themselves.

## 1.7.0
- Long text opens in a preview: hover over it, or press `Tab` on the selected item.
- Search also matches the app a copy came from, and allows a typo when nothing matches exactly.
- Card numbers and obvious keys show as dots in the list. Pasting them still works.
- Export and import your history from Settings (a `.cvbackup` file, not encrypted).
- New option: check for updates once a day (off by default). It only changes the tray tooltip and menu; it never pops up.
- Behind the scenes: the unit tests now run on every push.

## 1.6.6
- "Forget card numbers and keys" now also covers text copied from web pages and documents, and restarts the minute if you copy the same thing again.

## 1.6.5
- New: "Check for updates" in the tray menu and Settings. It only runs when you click it. If there is a newer version it asks, downloads the installer, checks it against the published checksum, and restarts ClipVault with your history intact.
- Copies from password managers are no longer saved.
- `Shift+Enter` pastes without formatting. Right-click also has "Paste as plain text".
- `Alt+1` to `Alt+9` paste the first nine items.
- New setting: forget card numbers and keys after a minute (off by default).
- A short "What's new" note shows once after an update.

## 1.6.4
- Faster image copying and pasting.
- The popup re-centres itself when you move it between screens with different scaling.
- The search placeholder follows the theme.
- `SHA256SUMS.txt` works with `sha256sum -c` on Linux and macOS.

## 1.6.3
- Holding Delete no longer clears the history. Tapping it is not limited.

## 1.6.2
- Delete and pin respond to every click, so deleting quickly works.

## 1.6.1
- Shorter welcome tutorial.
- The tray and window icon follows the theme.

## 1.6.0
- The popup can be resized by dragging its edges, and Settings has a Size option.
- Experimental: use Win+V for ClipVault (Settings, Windows+V).

## 1.5.0
- Rose is the default theme, with Sage, Lavender, Sky and Apricot alongside Dark and Light.
- Simpler Settings and tray menu.
- First-run tutorial.
- Windows installer and portable zip.
