# BathyView and HydroBridge on macOS — test guide

*Draft for the macOS tester (T15). To be checked by the author before sending (A-VALIDER Q49). Text in English.*

Thank you for your logs: they showed why PersonalDepth never loaded on your Mac. These two test builds fix it.
They are test builds only, not releases: please do not share them.

You receive two files (the number `<n>` is the build number):

| File | What it is |
|---|---|
| `BathyView-0.1.0-dev.<n>_darwin-wx32-10-universal.tar.gz` | **BathyView**, the plugin that replaces PersonalDepth (same functions, new name) |
| `HydroBridge-0.1.0-dev.<n>_macos-universal.tar.gz` | **HydroBridge**, a separate application: it reads the boat's instruments and sends live soundings to BathyView |

Both run on Apple Silicon and Intel Macs, macOS 11 or newer. BathyView needs **OpenCPN 5.14** (you have 5.14.2,
which is fine); OpenCPN 5.12 refuses it.

## 1. Install BathyView

1. **Do not unpack** the BathyView `.tar.gz`: OpenCPN reads it as it is.
2. In OpenCPN: *Options › Plugins › Import plugin…*, select
   `BathyView-0.1.0-dev.<n>_darwin-wx32-10-universal.tar.gz`.
3. **Do not use the download arrow** next to BathyView in the plugin list: there is nothing to download yet, it
   gives "URL rejected: Malformed input". The import above is the only way for now.
4. Tick **Enable** next to BathyView, then *OK*.
5. Click the BathyView icon in the toolbar: the panel opens.

**BathyView starts from scratch.** It is a new plugin, separate from PersonalDepth: it takes no setting from it.
On the *Data* tab, choose a **new, empty folder** for the BathyView database, then import your surveys again (the
files themselves are unchanged and still readable). PersonalDepth can stay installed next to it, but the copy on
your Mac (beta.15) will never load on macOS; you may remove it in *Options › Plugins* (select PersonalDepth,
*Uninstall*). This does not touch your survey files.

The rest works as described in the PersonalDepth user guide.

## 2. Start HydroBridge

HydroBridge is a command-line program with a web page. It is not signed by Apple (no paid developer account), so
macOS blocks a copy received by e-mail or downloaded with a browser. One command removes that block.

1. Double-click the HydroBridge `.tar.gz` (or run `tar -xzf` on it): you get a folder
   `HydroBridge-0.1.0-dev.<n>_macos-universal`. Move it where you like, for example to your home folder.
2. Open *Terminal* (*Applications › Utilities*), then type (drag the folder onto the Terminal window to paste its
   path):

   ```
   xattr -dr com.apple.quarantine ~/HydroBridge-0.1.0-dev.<n>_macos-universal
   cd ~/HydroBridge-0.1.0-dev.<n>_macos-universal
   ./hydrobridge --version
   ```

   It should print `HydroBridge 0.1.0`.

   *Without the `xattr` command:* macOS says "“hydrobridge” Not Opened" (or "cannot be opened because Apple cannot
   check it for malicious software"). Click *Done*, open *System Settings › Privacy & Security*, scroll down to
   the message about `hydrobridge`, click **Open Anyway**, run `./hydrobridge --version` again and confirm with
   *Open*.
3. Start it: `./hydrobridge`. It prints a 6-digit pairing code and the address of its web page,
   **http://localhost:10120/**. Open that address in Safari. Stop HydroBridge with *Ctrl+C* in Terminal.
4. macOS may ask whether *Terminal* may access your *Documents* folder (HydroBridge records into
   `~/Documents/HydroBridge`), whether `hydrobridge` may accept incoming network connections, or may find devices
   on your local network: answer **Allow** (they are needed to record and to show the page to a tablet on board).

With HydroBridge running, BathyView's **Live** tab connects to it by itself (`localhost:10120`).

## 3. What to tell us

- Does BathyView import without "incompatible plugin"? Does the icon appear, does the panel open?
- Does `./hydrobridge --version` run? Does the web page open?
- Your macOS version, Mac model and OpenCPN version, if they changed since your last report.

**If something fails**, please send the OpenCPN log: in Finder, *Go › Go to Folder…* (*Shift+Cmd+G*), type
`~/Library/Logs`, and send `opencpn.log` (quit OpenCPN first). It contains folder names of your Mac: send it to us
only, not on a public forum. For HydroBridge, copy what Terminal printed.
