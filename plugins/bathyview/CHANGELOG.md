# Changelog / Journal des modifications

[🇬🇧 English](#english) · [🇫🇷 Français](#français)

## English

### BathyView 0.1.0 (unreleased) — from PersonalDepth_pi

- **Survey record** (task T25, A-VALIDER Q86): new button *Record…* in *Data management*, for one or several surveys: author, licence,
  instrument, method, sharing agreement (not stated counts as no; its date is kept) and note, all optional. Nothing is sent. The
  record survives a new import, a new split of the files and the conversion of a live source; *Remove* erases it. Existing databases
  open as before. Exports write the licence, instrument, method and agreement; author and note only if a box is ticked.
- **Export the merged surface** (task T24, A-VALIDER Q85): the export window can write what the chart shows, as GeoTIFF or XYZ. Area
  shown or whole database, pixel size, one vertical reference for all (pixels with no link stay empty and are counted), survey
  number of each pixel and list of surveys (can be left out). *Export…* now works without selecting a survey.
- **Export several surveys at once**: one file per selected survey, in a folder; a refused survey does not stop the others.
- The texts now say "pixel" instead of "cell" for the grid step of the surveys.
- **Gaps on the chart fixed**: when zoomed in on a fine survey, pixels of a coarser survey could be missing along the edge of a third
  one of intermediate resolution.
- **Export a survey as XYZ** (task T23, A-VALIDER Q84): new *Format* and *Coordinates* lists in the export window. Text file, one
  point per pixel, in WGS84 degrees (default), Web Mercator or UTM metres; `#` lines at the top describe the file.
- **Export a survey as GeoTIFF** (task T22, A-VALIDER Q83): new button *Export…* in *Data management*, for QGIS, a backup or
  sharing. Whole survey or area shown; vertical reference of the survey or another one (refused, with no file written, where
  the link is unknown); elevations or depths; interpolated pixels left out unless asked for, then marked in a second band.
  The file never contains local paths; `SIMULATION` is written in the name and the file for simulated data.
- **New Windows 64-bit package** (`msvc-64`, wxWidgets 3.4.0) for OpenCPN 5.15 (development) and 5.16; the 32-bit package
  (`msvc-wx32`) remains the one for OpenCPN 5.14. Each OpenCPN accepts only its own package. Built and tested automatically,
  and tried in OpenCPN 5.15 x64 on one PC (Windows Sandbox, Intel graphics): import of the package and of an XYZ file,
  display, closing and restarting. The guide says what the two OpenCPN share when both are installed.
- **New packages**: Ubuntu 24.04 and 26.04 (64-bit PC and ARM), Debian 13 armhf, and OpenCPN Flatpak from Flathub (64-bit PC
  and ARM), based on the work of serjkrog (sea4friends) for PersonalDepth_pi. Built and tested automatically; only the
  Flatpak and Ubuntu 26.04 PC packages were tried in OpenCPN (loading and OpenGL drawing, software rendering). Debian 13 packages now announce version "13", as OpenCPN 5.14 of trixie-backports expects, instead of "n/a".
- **Sounder tracks taken for a grid**: with the automatic data type, some logs whose positions are rounded to 1 m (Lowrance)
  were imported as a grid, so without interpolation between soundings. A track (GPX, `.sl2`, `.sl3`, Humminbird, Garmin) is
  now always a cloud of soundings unless "grid" is chosen. Import the sources concerned again.
- **3D soundings of StructureScan 3D `.sl3` logs** (task T21, A-VALIDER Q80): new box in the import window, unticked and shown
  only when a log contains them. Approximate values, kept to ± 45° by default and matched at the centre to the sounder.
- **User guide**, README, contribution page and external data guide: they now speak of BathyView, with its own packages, folders and reporting page (OpenBathy issues).
- **Tide of OpenCPN stations**: OpenCPN can give a subordinate station a wrong height, sometimes by metres, when another
  station was computed just before (an OpenCPN fault, 5.14 and 5.15). BathyView now asks in a way that avoids it, for the
  display, the tide curve and live soundings. Live sessions already reduced with a subordinate station keep their tide.
- **OpenCPN log**: when HydroBridge is absent, `opencpn.log` no longer gets two lines every 6 seconds or so: one line when the
  connection fails, is made or is lost.
- **Display language**: the names of the built-in palettes and of HydroBridge sounders were shown in French in every
  language. User guide: the macOS log is `~/Library/Logs/opencpn.log`.
- **New Zealand** (task T18, A-VALIDER Q78): predicted tide of 16 LINZ standard ports and measured levels of 7 GeoNet
  gauges (zero estimated from the predictions over ± 7 days, both sensors compared), in the *Tide* tab, live and at
  import; *NZVD2016* vertical reference at import with NZGeoid2016 (*External data* window). 273 LINZ
  secondary ports, derived from their standard port (2026-27 almanac table).
- *Tide* tab without any sounding loaded: the tide of the map centre is now shown (OpenCPN stations, FES2022, tide
  gauges and ports) instead of "Waiting for displayed data".
- *Tide* tab: the source is now called "Online tide gauge or port", without a list of countries.
- *Tide* tab: new choice "No tide (lake, river)". Live data and HydroBridge logs no longer use an OpenCPN tide station
  more than 30 km away: the source is stored without tide and the *Live* tab gives the distance (A-VALIDER Q79 b).
- Online tide gauges: a file downloaded before the end of its period is now completed later instead of being kept
  with a gap.
- Started from PersonalDepth_pi 0.1.0-beta.16 (unreleased) inside OpenBathy, with its history. Behaviour
  unchanged; new name and identifiers so that it installs next to PersonalDepth: plugin `BathyView`
  (`BathyView_pi`), settings `/PlugIns/BathyView`, user folder `BathyView_pi` (palettes, references,
  translations `BathyView_<code>.po`), package `BathyView-<version>_…`. No setting is taken from
  PersonalDepth: choose a database folder of its own. Databases and files of PersonalDepth stay readable
  (formats unchanged).
- All symbols hidden except `create_pi` / `destroy_pi` (new `bathyview_exports` test), so both plugins can
  be loaded together.
- Shared OpenBathy code (`libs/util`) instead of the plugin's own copies: JSON, SHA-256, numbers, zlib,
  `.zip` / `.7z` archives, file opening. Third-party code from `deps/` (SQLite 3.38.2, miniz 3.1.2, LZMA SDK
  26.06), unmodified. Visible changes:
  - **checksums checked by default**: a deflate block of a GeoTIFF, or a `.pdgrid` / `.pdtide` tile, whose
    adler32 is wrong is now refused (existing messages "TIFF: unreadable compressed block", "Corrupt
    .pdgrid / .pdtide tile") instead of being read with wrong values; each file of a downloaded `.zip` is
    checked (CRC-32): a damaged file is refused and not left on disk, new message "Zip archive: wrong
    checksum (name)" (English, Russian);
  - `.zip` archives over 4 GB (zip64) are now accepted; archives are read as a stream (less memory).
- No compiler warning left (MSVC x86, GCC, Clang); 64 → 32-bit conversions that could truncate on a 32-bit
  system (point cloud cache, shapefile record) now give an error.
- **Live data from HydroBridge** (contract C2, protocol 2.0, WebSocket `ws://<host>:10120/v2`): new **Live** tab
  (receive on/off — on by default, HydroBridge address and port — `localhost:10120` by default, connection state,
  session and number of soundings received, SIMULATION, show live soundings, clear live soundings). Live
  soundings are drawn on the chart as points coloured by the palette (doubtful: ringed, rejected: grey), depths
  below the surface as received, without tide; banners at the top of the chart: SIMULATION, GNSS DEAD
  RECKONING, and "HydroBridge: disconnected" only after a lost connection. Reconnection every 5 s, catch-up of
  missed soundings (`resume`, `fetch`); up to one million soundings kept in memory; nothing written to the
  database yet. Read only: BathyView sends nothing but `hello` and `fetch`; an anonymous installation identifier
  (random UUID) is sent, never the computer name. Texts in English and Russian.
  The automatic palette also takes the live soundings into account; connection changes are written to
  `opencpn.log`.
- The package now includes `third-party-licenses.txt` (MIT notices of miniz, CivetWeb and delaunator-cpp).
- **Live data stored in the database** (task T07a): each HydroBridge session becomes a **"Live" source** of the
  current database ("Live YYYY-MM-DD hh:mm", UTC start time; class "Live"), kept after OpenCPN is closed and
  listed in *Data management* like the others (hide, delete, priorities). Each sounding is reduced to chart
  datum by the tide of the *Tide* tab (OpenCPN stations, FES2022 or tide gauge) at its own time (heights every
  minute, interpolated); without any tide available the source is "not tied, no tide" (name ending with "(no
  tide)", written in orange in the *Live* tab). Gridding every 30 s and at the end of the session, mean of the
  soundings of each cell, no interpolation; valid soundings only (new box "Include doubtful soundings"), never
  the rejected ones; new setting "Live grid step" 2, 5 or 10 m (5 m by default; the cell is the tile pixel
  closest to the step), for the next sessions. Previous sessions stay on the chart as surfaces; the current
  session shows its points over its surface; a new session no longer clears anything from the chart. A
  simulated session is stored too ("Live … SIMULATION") and the SIMULATION banner is shown as long as a
  simulated source is displayed. *Live* tab: line "Source: Live 2026-12-01 09:12 — 12,345 soundings, gridded
  12 s ago, tide: FES2022". OpenCPN restarted during a session: the whole session is asked again from
  HydroBridge and the source is rebuilt identically. Texts in English and Russian (A-VALIDER Q29).
- **Convert to a normal source, import of `.hbj` logs** (task T07b): new **Convert to a normal source…** button
  in the *Live* tab (last session) and in *Data management* (one "Live" source selected), greyed out during the
  current session ("Available once the session has ended" written next to it); nothing opens by itself at the end of a
  session. It opens the import window reduced to the useful settings (data type — single-beam sounder by
  default —, interpolation, method, max distance, resolution, bounds, class — "HydroBridge" by default —, date —
  UTC day of the start of the session). All the soundings of the session are asked again from HydroBridge when
  it still serves that session, otherwise BathyView asks for its `.hbj` log; received soundings are kept in
  `<database folder>/HydroBridge/` (36 bytes per sounding), so the source can be edited like any import. Tide of
  the *Tide* tab at the time of each sounding (same computation as the live data); the conversion waits for a
  tide being prepared, asks before importing without tide, and leaves out soundings without a height (count
  shown at the end). The new source "HydroBridge YYYY-MM-DD hh:mm" (class "HydroBridge") takes the place of the
  "Live" source in the priorities, and the "Live" source is removed only after success. Simulated session:
  confirmation, source stays marked SIMULATION. New import format **"HydroBridge log (*.hbj)"** (with its
  following logs `_2`, `_3`…), same settings; `.hbj` logs are imported on their own; the log of a session that
  has a "Live" source in the database replaces it. Rejected soundings always left out, doubtful ones according to
  the *Live* tab box. A converted session is no longer stored as "Live" when HydroBridge sends it again. Texts in
  English and Russian (A-VALIDER Q30, Q32).
- **Horizontal uncertainty `thu`** (task T11b, C2 contract v0.13): read from the live `soundings` messages and from
  the `.hbj` logs fetched from HydroBridge (56-byte records), and kept with the live soundings in memory and in the
  rebuilt `.hbj` log; display and database unchanged.
- **Vertical uncertainty `tvu`** (HydroBridge recipe 0.9, C2 contract v0.15): now filled by HydroBridge; also kept
  with the live soundings in memory (it was already read from the fetched `.hbj` logs); display unchanged.
- **Sonar logs `.sl2` / `.sl3`** (task T14a): reading of the logs (depths of the soundings import), side-scan
  mosaic and transducer / antenna offset moved to the shared library `libs/sonar`, which HydroBridge will also use
  (V2). Behaviour unchanged: same soundings, same mosaic pixel for pixel, same offsets, same messages (English,
  Russian); checked by fingerprints taken before the move.
- **Sonar logs: one reader** (task T14b): the two readers of `.sl2` / `.sl3` logs (depths, side-scan) are
  replaced by a single one in `libs/sonar`. Same soundings and same mosaic as before (fingerprints unchanged). One
  fix: in a `.sl3` log, a frame with a short header (128 bytes, some channels of version 2 logs, e.g. channel 9)
  no longer stops the side-scan import; the depths import already read past it.
- **Echogram cursor on the chart** (task T16, contract C2 v0.20, A-VALIDER Q53): the live client subscribes to
  `cursor`. The cursor placed in the "Echogram" tab of HydroBridge's web page is shown on the chart: magenta circle
  and cross with a white halo at the ping, label "Echogram 10:01:45 UTC · 12.4 m" (log time without alignment, "log
  position" without HydroBridge navigation, SIMULATION when simulated); the chart is never moved. New chart
  right-click item **"Echogram: nearest ping"** (shown while connected to HydroBridge): asks HydroBridge for the
  ping nearest to the clicked point (radius 24 pixels at the chart scale, 2 to 2,000 m); the page of the echogram
  follows. Without a ping nearby, a banner for 5 s ("Echogram: no ping within 60 m"…). Reply time written to
  opencpn.log. The live client now also connects to an idle HydroBridge that has not recorded anything yet.
  English and Russian texts.
- **Bottom intensity and hardness layers** (task T14f, contract C2 v0.19, A-VALIDER Q46 c option 1): soundings
  carrying bottom attributes (display logs processed by `hydrobridge sonar --soundings`: `bi`, `e1`) give two
  **imagery** layers, "Bottom intensity" (`bi`, dB) and "Bottom hardness" (10·log10 `e1`, dB), one per stream
  (one sounder, one channel, one setting: never mixed), mean per 2 m cell, stretched 2–98 % per layer, imagery
  palette; information text: "relative values, to be compared for the same sounder and the same channel". Built
  from live soundings (valid and doubtful ones; recomputed as a whole when soundings arrive, a "Live" source of
  the session converted with it) and when a `.hbj` log is imported ("HydroBridge" class, replacing the layers of
  the same session). Never in the depth database. Names, texts and cell size: A-VALIDER **Q51**.
- Imagery import (A-VALIDER Q50 f 2): a GeoTIFF that declares `GDAL_NODATA` (HydroBridge mosaics) no longer has a
  uniform background searched for: every other value is kept, as in the tiles received live.
- **Side-scan mosaic received from HydroBridge** (task T14e, contract C2 v0.18): the live client subscribes to
  `tiles`; the tiles of each product (side-scan mosaic computed by HydroBridge) are stored in the **imagery**
  database (`.pdi`) as a "Live" source of the session (marked SIMULATION when needed), gaps between grid nodes
  filled, statistics, pyramid and redraw: the source is the one an import of the same GeoTIFF would give (checked
  by a test). Missing messages are fetched again; a recomputed mosaic replaces its source. When the session is
  converted into a normal source, its mosaics become normal sources too ("HydroBridge" class). The SIMULATION
  banner also follows displayed simulated imagery. Name and presentation: A-VALIDER **Q50**.
- Live sources: the pyramid of a "Live" depth source now keeps the cells of earlier passes (a parent tile was only
  made of the tiles changed by the last pass).
- **Web Mercator tiles** (task T14d): the tile arithmetic of the imagery and soundings bases (`WebMerc`) moved to
  the new shared library `libs/geo`, also used by HydroBridge. Behaviour unchanged (same code, checked against
  independent reference values). BathyView reads the GeoTIFF mosaics written by HydroBridge like any other
  imagery (checked by a test).
- **macOS: the plugin loads in OpenCPN 5.14** (task T15; PersonalDepth beta.15 never loaded on a tester's Mac).
  The macOS (and Linux) library is built without wxWidgets assertions: OpenCPN for macOS ships a wxWidgets
  without them (`Symbol not found: _wxTheAssertHandler`). The tide of OpenCPN no longer uses a `dynamic_cast` to
  a class of OpenCPN (`HostApi121`). `metadata.xml` now announces **API 1.21**, the one BathyView really needs
  (OpenCPN 5.14): OpenCPN 5.12 refuses the package at import instead of failing to load it (`symbol not found
  '__ZTI10HostApi121'`). New tests `bathyview_symbols` (symbols asked from OpenCPN: no debug wxWidgets, no type
  information of an OpenCPN class, nothing outside API 1.21, announced API = required API; checked to fail on
  the old defects) and, on macOS, `bathyview_macos` (architectures, wxWidgets taken from OpenCPN.app,
  signature). No download address yet in `metadata.xml`: the download arrow of *Options › Plugins* does not
  work, the package is imported by hand.

- **XTF and EdgeTech JSF logs** (task T19g, A-VALIDER Q61): survey side-scan sonar logs (`.xtf`, `.jsf`) are
  imported as side-scan mosaics in *Imagery*; file filters and tooltip name them (English, Russian). Not imported as
  depth tracks (they give the towfish height above the bottom, not a depth). New messages for damaged logs.

- **Humminbird and Garmin logs** (task T19f, A-VALIDER Q58): Humminbird logs (`.DAT` with the folder of `.SON`
  files next to it; 9xx, Helix, Solix, Onix) and Garmin `.RSD` logs (checksums verified) are imported like `.sl2`
  logs: side-scan mosaic in *Imagery* (SideImaging, SideVü), depth tracks in the bathymetry import. A `.dat` file is
  read as a Humminbird log only if its content is one; XYZ `.dat` files are read as before. File filters and
  tooltips name the new formats (English, Russian); new messages for damaged logs (English, Russian).

- **New "Live" imagery source at the top of the list** (task T19b, A-VALIDER Q57 e): a mosaic received from
  HydroBridge for a new session is now ranked first (the other sources move down one rank) instead of last; a
  second replay of the same log is no longer drawn under the first one. Imported sources keep their rule.

- **Very large files: memory kept bounded** (task T17; a tester's XYZ over 2 GB failed after a long wait with "Not
  enough memory: increase the cell size"). Import in blocks above 200 MB now also covers ESRI ASCII grids (custom
  text columns already were); the gap filling of gridded surveys no longer keeps every filled tile in memory until
  the end of the pass (peak 626 MB instead of 228 MB for the 2.1 GB test grid, more for a wider survey), same result
  to the pixel; a whole read reserves memory from the bytes per line measured on the file instead of size ÷ 28.
  Import of a 2.1 GB XYZ (79 million soundings) and of a 4.3 GB custom-column file under Windows x86: peak memory
  228 and 241 MB. Files that can only
  be read in one piece (GeoTIFF, LandXML TIN, tracks) whose reading would exceed about 600 MB (32 bits) or 4 GB
  (64 bits), estimated from the start of the file, are reported at once, before reading, with the choice to leave
  them out. Running out of memory no longer closes OpenCPN on any import or display path (database operations,
  FES2022 tide): import message "Not enough memory to import this file; the database is unchanged…", grid message
  "Not enough memory to build the grid…" (English, Russian). Texts and threshold: A-VALIDER **Q54**.

- **Build: tests with AddressSanitizer and UndefinedBehaviorSanitizer** (CMake option `OPENBATHY_SANITIZE`, GCC and
  Clang; local test environment under WSL: `docs/essais-locaux.md`). First full run (Clang 19): no memory error, no
  leak; one undefined behaviour fixed in the tile codec (left shift of a negative residual, same bytes written).

- **Outlier soundings: automatic filter and manual edits, technical part** (task T20, report of a tester: isolated
  soundings too deep or too shallow along the tracks, from an aerated sounder in bad weather). Not visible yet: the
  filter is **off** and there is no setting nor editing tool in the window until the author chooses (A-VALIDER
  **Q64**). At import of a point cloud (not a grid), each sounding is compared with its neighbours on the same track
  (31-sounding window, local slope removed) and with the local surface of the neighbouring tracks; the threshold
  depends on the depth and opens on steep slopes. Rejected soundings are **kept apart in the database** (never
  deleted) and counted in the survey analysis of the source. Manual edits (a polygon, reject or restore, sources
  by name) are stored as an overlay of the database (`BathyView_edits.json`) and applied again at every import or
  re-import; they always win over the filter; an edit recomputes the grid, the interpolated surface and the merge of
  the area only (same result as a re-import, to the pixel). Measured on a simulated survey with a 500 m deep canyon
  (slope 0.5): 98.0 % of 562 known spikes found (aeration, double echo, surface echo), no false alarm. The survey
  analysis now also gives the number of soundings left out outside the coverage of the vertical reference (until now
  silent when only part of the survey was concerned).
- **Outlier soundings: settings and editing tool** (T20, A-VALIDER Q64). Import window, "Survey type" frame:
  "Discard outlier soundings" (**off by default**; never for a grid), threshold "% of depth" + "m" (10 % and 0.5 m)
  and "Also compare with neighbouring tracks" (on). Data management: new "Rejected" column (filter and edits; total
  per class, detail in the information panel) and **"Edit soundings…"** button: an area is drawn on the chart (click
  for each vertex, double-click to close, Esc to cancel; the chart does not move on clicks while drawing, the wheel
  still zooms), then its soundings are
  rejected or restored for the sources selected in the list, or for all; list of the database edits (date, action,
  sources) with "Delete edit…", which re-reads the affected sources from their original files (the import window
  opens to check their settings; refused if a file is missing). Database tab: **"Rejected soundings"** layer, hidden
  by default: small crosses (red: filter, violet: edit) drawn under the contours, figures and banner, depth at the original datum on hover, at most 100,000 in view
  (banner "zoom in" beyond). Texts in English and Russian.
- **Fix: live data from HydroBridge received but never stored** (Windows, 32-bit build). Delays were counted in a
  32-bit integer, too small for the clock in milliseconds: on about half of the days (the sign of the truncated
  clock changes every 24.9 days, here from 17 December 2026) the first "Direct" gridding pass, the first imagery
  pass (side-scan mosaic) and the first bottom-attribute pass were postponed forever, with nothing in the log; same
  for the tide wait of a HydroBridge journal. Delays are now counted on 64 bits (new `bathyview_time_diffs` test).
  When live data has been waiting for more than a minute without being stored, one line per minute in the OpenCPN
  log says what holds it (database busy, tide, error).
- **Fix: echogram cursor of a live sonar never shown on the chart.** A cursor on a ping of a live sonar (Omniscan,
  Ping 1D; no frame number, `ping` −1 since C2 contract v0.22) was refused when read: a click on a live strip of
  the HydroBridge echogram moved nothing, and "Echogram: nearest ping" only ever showed replayed logs. Accepted now;
  with HydroBridge's search in live sonars and inside a side-scan swath (A-VALIDER Q66, Q67) the right-click entry
  finds the ping under the mosaic.

- **Side-scan contacts** (task T19e, C2 contract v0.24, A-VALIDER Q69): contacts marked in the HydroBridge echogram
  are received with their thumbnail, shown at once and stored in the imagery database (`.pdi`, `contacts` table).
  Chart: round 22 px marker with a white halo, symbol by type (hull, rock, square, dot); proposed orange with a
  dashed edge, accepted green, rejected grey and struck through (hidden unless "Rejected contacts" is ticked);
  label "Wreck · ≈ 2.7 m" from 1:20,000. "Contacts…" (Data tab, or chart right-click, nearest contact selected):
  list, thumbnail, position, note; "Accept", "Reject", "Set back to proposed", "Centre"; "Remove" for a contact
  deleted in HydroBridge that you had accepted or rejected. Choices are kept by UUID in `BathyView_contacts.json`
  next to the database and are never overwritten by an update ("changed since your choice"); nothing is written
  back to HydroBridge. Texts in English and Russian.
- **Export of accepted contacts** (task T19h, A-VALIDER Q71 l): button "Export accepted contacts…" in the "Contacts"
  window; GPX or GeoJSON chosen in the save window, same files as HydroBridge; `_SIMULATION` is always added to the name
  when a contact is simulated.
- **Contact from the chart** (task T19k, C2 contract v0.26, A-VALIDER Q72): chart right-click menu "Contact here in
  HydroBridge…"; the paired HydroBridge page opens its contact window on the nearest side-scan pass, or the browser is
  opened when no page is. BathyView stays read-only.
- **Day, dusk and night colours** (A-VALIDER Q76): BathyView follows the colour scheme of OpenCPN, with no setting.
  Depth colours, imagery and their legends are dimmed by the same calculation (half at dusk, a quarter at night);
  soundings and depth contours become light with a dark edge; the darkest "Seabed type" classes keep a minimum
  brightness; SIMULATION, the other banners and the symbols are dimmed less. Windows take the grey background of
  OpenCPN with readable texts, tide and water level curves a dark background. Display only: databases, exports and
  saved colours are unchanged.
- **"Seabed type" layer** (task T19i, C2 contract v0.27, A-VALIDER Q73): echo classes computed and named in HydroBridge,
  shown in fixed colours (never blended, at any zoom) with a compact legend (details on hover, movable with the mouse, A-VALIDER Q74); the cursor gives the class.
  Names follow HydroBridge; a new classification replaces the previous one. Not a verified seabed type. Tried on
  simulated data only.
- Text on the chart (OpenGL): character images are kept per font size instead of being rebuilt several times per frame.
- **Contact outline** (T19e follow-up, C2 contract v0.25, A-VALIDER Q70 b): an outline drawn in the HydroBridge
  echogram is received with the contact, stored in the database (`outline` column, added when an older database is
  opened) and drawn around the marker from 1:5,000 (thin line in the marker colour, white edge). "Contacts…" shows
  "Outline of n vertices". A new or changed outline counts as "changed since your choice"; contacts without an
  outline keep their choice untouched.

### 0.1.0-beta.16 (unreleased)

- Text files over 2 GB (XYZ, GPX) and archives: file size read in 64 bits on
  Windows (OpenCPN 32-bit), so the import progress is shown again for these
  files. New test: files and databases in folders with accents or Cyrillic
  letters (XYZ, `.pdb`, `.pdi`, netCDF).

### 0.1.0-beta.15 (2026-11-25)

- **External data window** (*Data* tab, *Vertical reference surfaces* box,
  and *Tide* tab): list of the reference files with producer, licence and
  status. The open data (Shom BathyElli ZH and NM, IGN RAF20 and RAC23) are
  downloaded in one click from the producers' own websites: licence shown
  first, SHA-256 fingerprint checked, `.7z` archives unpacked by the plugin
  (LZMA SDK decoder, public domain), files saved in the reference folder,
  database surfaces updated on request. No Python needed. FES2022 and the
  MSS (AVISO account) open their instructions page and are set with *Choose
  the file…*; NOAA VDatum sets the *Countries* folder. The catalogue is
  embedded in the plugin and can be updated from the repository
  (`data/catalog.json`) without a new version.
- **Online tide gauge as tide source** (*Tide* tab, *Online tide gauge:
  observed height*): the water height measured by the nearest REFMAR tide
  gauge (France; or a chosen one), surge included, is added to the depths: now
  (fetched every 5 minutes in the background) or at a chosen past date. The
  tide curve shows the measurements with the prediction of the nearby
  OpenCPN station, named with its tide file (e.g. *OpenCPN prediction
  (HARMONIC)*); the user guide explains that OpenCPN stations keep the datum
  of their file (TICON at Le Conquet: about 0.34 m above the Shom chart
  datum). While measurements are being downloaded, the curve says so.
  Built for other countries' tide gauge networks to be added.
- **NOAA CO-OPS tide gauges** (United States, public domain, water levels
  above MLLW): second online tide gauge network, in the import and in the
  *Tide* tab; in *nearest* mode, the nearest gauge of all networks is used.
- *External data* window: **Convert…** turns the AVISO netCDF files into
  the plugin's formats, without Python: the FES2022b folder into a
  `.pdtide` (a few minutes), the CNES_CLS 2025 mean sea surface into a
  `.pdgrid` (under a minute), then sets them. Built-in reader for netCDF-3
  and netCDF-4 / HDF5 (the parts written by netCDF-C and GDAL for grids:
  deflate, shuffle, fletcher32), no external library. Runs in the background
  with a progress bar; a cancelled conversion resumes where it stopped.
  Same values as the Python scripts, checked on the full AVISO files (no
  difference on the 34 constituents and on the 217 million MSS nodes). The
  scripts stay available. Catalogue version 3.
- *External data* window: new line **Chart datum of another country
  (official grid)**: **Convert…** turns the grid of a hydrographic office
  (VORF, HyVSEPs…; GeoTIFF in longitude / latitude, netCDF, `.gtx`, `.asc`)
  into a `.pdgrid` saved in the *Countries* folder, with its name and what
  its values give (chart datum relative to mean sea level, or above the
  ellipsoid; sign reversal). No more GDAL or Python for these grids.
- Fixed: dashes and check marks of the *External data* window (conversion
  progress, *Check the files* report) showed as garbled characters on
  Windows.
- Fixed: OpenCPN tide stations whose data are in feet (most NOAA stations
  of the `harmonics-dwf` file, some stations of `HARMONIC`) gave heights
  3.28 times too large, both in the tide added to the depths and in the tide
  curve: OpenCPN gives the height in the station's own unit without saying
  which. The plugin now reads the unit of the station in the tide files
  (`.tcd`, `HARMONIC`). Seen at Charleston (NOAA tide gauge and prediction).
- Tide curve: the legend widens to show long names (tide file of the
  prediction); names too long for the window are shortened with "…".
- Known issue: in the United States, the OpenCPN tide stations of
  `harmonics-dwf` predict about 1 ft (0.3 m) lower than the NOAA tide gauges,
  on the East and West coasts alike, with the same shape and timing. Probably
  the datum of these stations in the tide file; under investigation. Prefer
  the online tide gauge for the actual height there.
- *External data* window: **Check the files** checks again the SHA-256
  fingerprints of the installed files (BathyElli files listed one by one in
  the catalogue, now version 2).
- **REFMAR tide gauges** (import, *Observed water levels*, **Tide gauge…**): the
  water levels of the Shom tide gauges (France, Open Licence) are downloaded
  for the survey period, from the gauge closest to the chart centre, and used
  directly to correct the soundings. REFMAR text files downloaded by hand
  are also recognised (best source of each day, metres above chart datum).
- Docs: the RAF20 / RAC23 links of the IGN have moved (old links gave
  "page not found").

### 0.1.0-beta.14 (2026-11-20)

- `.prj` files without a known EPSG code (ESRI WKT exported by QGIS, WKT2)
  are now read parameter by parameter: Mercator (1SP, 2SP, ESRI, Web
  Mercator), transverse Mercator (Gauss-Krüger), Lambert conformal conic and
  stereographic projections, ellipsoid, TOWGS84 (common datums such as
  Pulkovo 1942, ED50, OSGB36, NAD27, NTF when absent). Applies to own
  shorelines (shapefile) and to survey files with a `.prj`. Before, a
  "World Mercator" shoreline was not recognised. Reported by Baikal.
- Own shorelines drawn as **closed polylines** (first point = last point:
  lake and island outlines exported as lines by QGIS) are now taken as
  polygons, so they mask the land like polygons do. Before, only polygon
  shapefiles masked the land.
- A database cell file (`.pdb`, `.pdi`) whose last source is removed is now
  deleted, instead of staying in the list with 0 sources. Empty files left
  by earlier versions are deleted when the database is opened.
- Fixed: the summary of the automatic palette (*Display* tab) stayed in the
  previous language or unit after changing them in OpenCPN.
- **Palette banner**: the contours / soundings line is replaced by a single
  rings icon opening a menu: show contours, palette thresholds or interval
  (round values or typed), show soundings, settings. Major contour, decimals
  and text size stay in the *Display* tab. Suggested by Baikal.
- **Toolbar icon**: new *Icon* setting (*Display* tab): it opens the panel
  (as before) or shows / hides the whole plugin. The panel also opens from
  the chart's right-click menu (*PersonalDepth…*). Suggested by Baikal.
- **Imagery import settings**: background, pixel, equalisation and sonar
  offset are grouped under *Import settings*, with **Re-import selection**
  to apply them to images already in the database (same date and class).

### 0.1.0-beta.13 (2026-11-19)

- **Seabed imagery** (reflectivity, backscatter, side-scan sonar mosaics):
  *Imagery* box of the *Data* tab. GeoTIFF images (dB, 8/16-bit greyscale, palette) are
  imported into an imagery database (`PD_*.pdi` files, in the same folder as
  the bathymetry). This includes the mosaics distributed free of charge by
  Ifremer, Infomar or EMODnet. The original values are kept and read at the
  cursor (e.g. `Imagery -18.4 dB`). Each image is stretched for display
  between its 2 % and 98 % values, measured at import. The uniform
  background around a survey (white 255 or black 0) is detected and
  discarded automatically. Rendering in greyscale, copper or sepia, with
  black and white points, gamma and inversion, changed instantly without
  re-reading the files. *Bathymetry* and *Imagery* switches are separate.
  The two layers overlay, the user chooses which one is on top, and each
  has its own opacity. Contours and soundings always stay above. A 50
  million pixel mosaic imports in about 20 s. The display settings of both
  layers are together in the *Display* tab. The palette banner gets a grey
  imagery bar (black / white bounds in % of the stretch, **A** / **M**
  automatic contrast over the **View** or **All** images, palette and
  inversion on click).
- **Side-scan sonar of recreational sounders** (Lowrance / Simrad / B&G
  `.sl2` / `.sl3` logs, StructureScan / SideImaging channel) imported from the
  *Data* tab (*Imagery* box) as a georeferenced mosaic. Slant range corrected to ground
  range with the depth of each ping. Positions interpolated between GPS fixes,
  heading taken from the smoothed track. Interference from other sounders
  (short streaks on a single ping) removed. Optional sliding equalisation:
  same mean brightness from the centre to the edge of the swath, despite gain
  or range changes, and noise beyond the acoustic range cut. Overlapping lines
  are averaged and weighted by signal strength. Height above the bottom read
  on the image itself (first bottom echo), track smoothed, ping-to-ping
  gain stripes corrected, and each ping resampled on the ground (sharper
  image near the boat: sand ripples become visible). Transducer position
  relative to the GPS antenna: estimated on lines run in opposite directions
  (patch test: the same seabed patch seen both ways is shifted by twice the
  offset), or entered by hand. Mosaic pixel: range / 400,
  between 0.1 and 1 m, widened for very large surveys. An 8 km, 1.1 GB log
  imports in about 40 s.
- **Echo sounder tracks: transducer / GPS antenna offset** (import window,
  *Advanced* section). The logs and GPX files never say whether positions are
  corrected; the offset is estimated on lines run in opposite directions,
  first on the depths (patch test: over a slope that varies along the lines,
  both directions only give the same depth once the offset is applied; the
  value found also includes the lag of the sounder's depth), otherwise on the
  side-scan of the log; or entered by hand. On Baikal's lake survey: about
  6.5 m, found the same on both halves of the survey. Shown in the source
  analysis. When estimated, the *forward* / *starboard* fields are greyed out
  and show the offset obtained (same for the side-scan in the *Imagery* box);
  unticked, they hold the measured values, also used when the estimate fails.
- **Panel reorganised**: the *Palette* and *Contours and soundings* tabs are
  merged into *Display*, which now holds everything about how the data look,
  without scrolling: layers and vertical reference of the depths shown (chart
  datum, LAT, mean sea level, ellipsoid) at the top; palette and thresholds,
  contours and soundings on the left; relief and smoothing, imagery, banner
  and cursor on the right. Short labels, full text in tooltips.
- **Data tab**: the *Database* and *Imagery* tabs are merged (three tabs
  left: Data, Tide, Display). At the top, the database folder (`.pdb` and
  `.pdi`) with a single *Stop* button and status line; on the left, the
  bathymetry files and the coastline; on the right, the imagery and the
  vertical reference surfaces. The panel opens at the size that fits every
  tab without scrolling.
- **Contours and soundings in the palette banner**: a bottom line shows or
  hides the contours and the soundings with a click, and changes the contour
  interval (round values, palette thresholds or a typed value), the major
  contour, the decimals and the text size of the soundings. With the depth
  colours hidden, the line stays alone.
- Depth contours and soundings, when ticked, always stay on top of the
  depth colours and of the imagery, and remain shown when the *Bathymetry*
  colours are switched off (e.g. contours over a reflectivity mosaic).
  The *Database* tab keeps the reference surfaces (MSS, other countries'
  files, update, migration); the datum of the original data is still set at
  import.
- **GeoTIFF grids without GDAL**: built-in reader, so GeoTIFF bathymetry
  (`.tif .tiff`) now imports on every platform, including the Windows
  package. Stripped or tiled files, uncompressed, LZW, Deflate or PackBits,
  integer or floating-point values, BigTIFF (over 4 GB), read block by block
  without loading the whole file. The coordinate system is read from the
  file: geographic, EPSG projected systems, or user-defined Mercator,
  transverse Mercator and Lambert projections; otherwise from a `.tfw` file.
  NoData from the file. Builds with GDAL fall back to it for other variants.
- Grids in degrees (GeoTIFF, ASC, text) are stored at their finer step: the
  east–west step at mid and high latitudes (e.g. 4.0 m instead of 6.4 m at
  51° N for a "5 m" grid). Before, the coarser north–south step was used and
  east–west detail was lost. The database pixels between two grid nodes are
  filled by linear interpolation between the nodes (along rows, then
  columns): no empty rows or columns, and contours without steps. These
  filled pixels are shown like the grid but never taken as soundings.
  Re-import such grids to benefit. Databases holding such grids can no longer
  be fully read by earlier versions.

### 0.1.0-beta.12 (2026-11-17)

- **Echo sounder tracks**: import of GPX files (Garmin and others: track,
  route and waypoints carrying a depth extension, `gpxx:Depth`,
  `gpxtpx:depth`…) and of Lowrance / Simrad / B&G sonar logs `.sl2` / `.sl3`
  (depth under the transducer of each ping; sonar image skipped; primary
  channel, else DownScan, else secondary; pings at the same GPS fix reduced
  to their median). Soundings keep their time: observed water levels apply;
  the import *Z offset* adds the transducer depth. A 1 GB log is read in a
  few seconds on a PC (reading the file dominates, also on a Raspberry Pi).
- **Own shorelines** (*Database* tab, *Coastline* box, *Own*): KML / KMZ
  (Google Earth polygons and lines), generic shapefiles (polygons and
  polylines, 2D/Z/M, `.prj` system) and GeoPackage (`.gpkg`, all feature
  tables, table system), in addition to the OSMSHP / GSHHG basemap. The
  water side is that of the soundings: a polygon around the soundings
  outlines water (a lake and its islands), a polygon without soundings
  outlines land (islands, coast). Large shapefiles are read on demand by
  1° square (the 170 MB *Limite terre-mer* of France: 0.3 s, a few MB).
- **Shoreline as the 0 m contour** (*unreferenced* sources: lakes,
  reservoirs): at import the interpolated surface slopes down to 0 at the
  shoreline instead of stopping at the last sounding line. The shoreline is
  used by the interpolation only: no sounding is added, and the
  interpolation distance D remains the limit.
- **Vertical reference surfaces kept in each `.pdb`**: every database file
  keeps a copy of the surfaces over its area. A `.pdb` copied alone to
  another folder, or shared without `PersonalDepth_datum.sqlite`, brings its
  surfaces back when the database is opened and is shown at the same chart
  datum. Existing databases get their copies at the first opening (quick
  afterwards: nothing is rewritten while the surfaces do not change).
- **Official chart datum of other countries** (*Database* tab, *Vertical
  datum* box, *Countries*): one folder for the official files, recognised
  automatically and used where they exist, LAT FES elsewhere. NOAA VDatum
  regional grids (`mllw.gtx`, MLLW of the United States) are read directly;
  other countries (VORF, HyVSEPs, NLLAT2018…) through `.pdgrid` files of
  quantity `CD/MSL` or `CD/WGS84` (`tools/pdgrid_convert.py --quantity`). The
  box says in plain words whether the chart datum shown is official (✓) or
  approximate (≈ LAT FES). The default display is renamed *Official chart
  datum of the country, like nautical charts*.
- Fixed: with the chart rotated (course up or head up, or rotation keys),
  for some headings the bathymetry switched to a very coarse level (blurred,
  no contours): the screen corners were taken for an antimeridian crossing,
  which falsified the display scale. Reported by Baikal.
- Chart rotated (course up, head up): only the cells of the rotated screen
  and its margin are computed, no longer the whole rectangle around it
  (up to twice as many cells), so the view no longer drops to a coarser
  level after a rebuild; the margin shrinks (down to 10 %) when needed.
- Zooming is more responsive: a database view still being computed is
  stopped as soon as the zoom or position makes it useless, instead of
  chaining outdated views.
- Smoother panning and zooming with depth contours: contours are projected
  once when computed, then placed on screen by the graphics card (a single
  transformation per frame) instead of being reprojected point by point at
  every frame; their labels are placed the same way.
- Zoomed in beyond the resolution of the data, the view keeps a full margin
  around the screen: fewer rebuilds when dragging the chart.
- No more jolt when a new database view arrives (OpenGL): its textures and
  contours are prepared a few milliseconds per frame while the current view
  stays on screen, then it replaces it. While the chart is dragged, soundings
  and contour values are shifted with it and selected again when it stops.
- Diagnostics: `PerfLog=1` in the `[PlugIns/PersonalDepth]` section of
  `opencpn.ini` writes the display timings of the plugin to the OpenCPN log
  every 3 seconds of activity (frames per second, time per frame, textures,
  contours, view rebuilds).
- *Show interpolated areas lighter*: small gaps between soundings of a dense
  survey (up to 2 cells from a measured cell) are no longer lightened, which
  gave a mesh look at large scales.
- Fixed: small lakes, reservoirs and rivers are classed as land by OSMSHP
  and GSHHG, so the land mask erased the whole interpolation of their
  surveys. When most measured soundings of a tile (or of the survey) fall on
  "land", the basemap does not know this water body and is not applied.

### 0.1.0-beta.11 (2026-11-16)

- Fixed: tide station and FES2022 tide area chosen from **all** the visible
  sources of the database. With surveys on both sides of the Atlantic, the
  "centre" fell in mid-ocean (Azores station shown at Le Conquet). The tide
  now uses the sources shown on the chart, or the chart itself, and follows
  the chart when it moves to another area.

### 0.1.0-beta.10 (2026-11-13)

- **Common vertical datum**: the database now stores depths below **mean sea
  level** and links every datum to it with surfaces computed once and kept in
  the database folder (`PersonalDepth_datum.sqlite`): chart datum (Shom ZH
  from BathyElli v2.1 in France, FES2022 lowest astronomical tide elsewhere),
  LAT (FES2022b, 19 years), WGS84 ellipsoid (BathyElli NM in France, mean
  sea surface CNES_CLS 2025 elsewhere).
  - Import: new vertical references *mean sea level* (GEBCO), *LAT*
    (EMODnet), *ellipsoidal heights* worldwide, *not tied* (lakes,
    reservoirs: never converted).
  - Display (*Database* tab, *Vertical datum*): depths at local chart datum
    (default: same values as the charts), LAT, mean sea level or ellipsoid;
    the cursor shows the datum. With the tide: actual water depth.
  - *Update surfaces* recomputes the surfaces after a reference file is
    added or changed and corrects the sources concerned; without reference
    files, chart datum is "undefined" (zero offset) and values are shown as
    imported.
  - **Databases created by earlier versions** (depths at chart datum):
    migration offered when opened, after a copy of the `.pdb` files to
    `backup_before_MSL`; the display at chart datum is unchanged. Import is
    blocked until migration. A migrated database must not be opened with an
    earlier version.
  - New tool `tools/pdgrid_convert.py`: converts the AVISO mean sea surface
    (`mss_cnes_cls_2025.nc`, 1.7 GB) to a compact `.pdgrid` file (124 MB)
    read by tiles (see `docs/external-data.md`).
  - *Clean* bounds are compared at local chart datum.
- **Coastline**: interpolated surfaces no longer cover islands and the coast.
  The land polygons of OpenCPN's basemaps are read directly, OSMSHP
  (OpenStreetMap, `basemap_*.shp`, recommended) or GSHHG (`poly-*-1.dat`),
  best quality present (*Database* tab, *Coastline*). Interpolated pixels on
  land are removed at import; *Apply to sources* does it for sources already
  imported. Measured soundings are always kept. Suggested by ian5142.
- **Import window reorganised**: files and everyday settings always shown;
  coordinates, vertical reference, observed water levels and advanced
  options (offset, NODATA, Z bounds, cache) in collapsible
  sections whose title sums up the current setting; rows that do not apply
  are hidden. No more scrolling on usual screens. Suggested by Baikal.
  *Fixed resolution* sits next to the interpolation settings.
- *Survey type* and *Nature* merged into one *Data type* list (grid,
  single-beam, dense cloud — multibeam and lidar, which were handled the
  same —, chart soundings, lead line, other point cloud).
- Custom text format: the position of the first sounding is written out,
  with a warning when the latitude is polar (latitude / longitude columns
  probably swapped, as in Garmin Quickdraw exports).
- Fixed: OpenCPN crashed on Windows when a date column held dates before
  1970 (e.g. NONNA-10 contributor dates such as 19451231), as soon as the
  preview showed the date; the survey date is now also taken from such
  files. Reported by ian5142.
- Fixed: raising the max distance on a dense point cloud made the stored
  surface coarser (pixel = sounding spacing instead of the fine
  interpolation step), giving a blocky look. Reported by ian5142.
- Continuous integration: the Windows package (OpenCPN 32 bits) is now built
  and tested by GitHub Actions like the others and attached to the release;
  tests also run on Raspberry Pi armhf (light version under emulation); a
  hang now fails the test after 20 minutes. New triangulation test: two real
  cases that froze the old version, and 20,000 random grids, part of them
  checked for the exact Delaunay property.

### 0.1.0-beta.9 (2026-11-12)

- **Interpolation simplified**: the surface between soundings is computed
  once, at the sounding step, and drawn the same at every scale. Before, line
  surveys were interpolated on a coarser grid and recombined at each zoom:
  surface changing with the zoom, streaks along the lines, large blocks at
  the edges, and new holes when the max distance was raised (130 → 150 m).
  Line surveys imported with an earlier version should be re-imported.
- Fixed: the triangulation could loop forever (bug in the C++ port of the
  delaunator library, hull walk), freezing the import; the *Stop* button then
  had no effect and OpenCPN had to be killed. Seen with Garmin Quickdraw
  data and line surveys.
- Natural neighbour: no more straight cut at tile edges (wider margin of
  soundings around each tile, working grid aligned on the tiles).
- Automatic max distance for line surveys: covers the large gaps between
  lines (95 % of them), not only the usual gap.
- IDW takes the nearest soundings in each quarter around the point: no more
  steps between two lines.
  Reports and test data by Baikal.
- Main window in **tabs** (Database, Tide, Palette, Contours and soundings,
  Display); the *Tide curve* button no longer hides under the tide text.
- User guides illustrated with screenshots and animations.
- **Translation files**: the Russian interface now comes from
  `data/lang/PersonalDepth_ru.po` (gettext, English → Russian, French source
  as a comment), editable without rebuilding; a corrected copy in the plugin's
  user folder (`lang` subfolder) takes priority and survives updates. Any
  other language works the same way with a `PersonalDepth_<code>.po` file.
  Entries whose `%d`, `%s`… differ from the English text are ignored.
- Removed the *White outline on values* option: contour values are always
  drawn as solid figures in the line colour.

### 0.1.0-beta.8 (2026-11-10)

- Fixed: soundings and colours of the database were shifted north or south of
  their true position, by up to half a cell (visible along a sounding track,
  especially with large cells). The view rows are now aligned on the database
  cells. Reported by Rasbats (issue #3).
- Fixed: OpenCPN crashed when the plugin was updated or uninstalled (its
  windows were deleted after the plugin was unloaded). The fix is in the code
  that unloads the plugin, so it applies from the next update: updating from
  beta.7 may still crash once (restart OpenCPN, the new version is installed).
- Dense single-beam line surveys (soundings a few decimetres apart along the
  track) are recognised as line surveys again: the gap between lines is now
  measured on a thinned sample. Before, D was only a few metres, so nothing
  was interpolated between lines, and the import was slow with a huge
  database (simulated 10-million-sounding survey: 23 s and 50 MB instead of
  4 min and 490 MB). Line surveys are stored at no finer than 1/100 of the
  line spacing.
- **Max distance** for the interpolation can be set by hand in the import
  window. The analysis of each survey (nature, spacing, D used, interpolated
  cells) is shown in *Data management*.
- Coordinates in **degrees-minutes-seconds with symbols and hemisphere
  letter** (`54° 00' 28.44" N`) are read without a pattern, and recognised by
  the automatic detection (N/S column → Y, E/W column → X).
- **Water levels for soundings without time**: the level of the survey day
  (survey date, or a date YYYYMMDD in the file name) is applied to the whole
  file.
- Option to draw the depth contour values **without the white outline**.
  Suggestions and reports by Baikal.
- **Russian** interface, chosen like French and English from OpenCPN's
  language.
- On-chart texts (banner, cursor readout, soundings) are drawn in full
  Unicode with OpenGL: accents, Cyrillic file names (before: "?????").
- **Single palette folder**: the original palettes are written there as
  `.cpt` files and can be edited or deleted like the user's own; *Restore
  original palettes* writes them back. Only *OpenCPN ENC (S-52)* stays apart.
- **Interpolation methods**: TIN (linear), natural neighbour (discrete
  Sibson) or IDW (inverse distance), chosen at import. The filled area is the
  same for all (limited by D); only the values change. By default: natural
  neighbour for a line survey, TIN otherwise.
- Faster import of large files: soundings are sorted by tile before being
  stored, and tiles leaving memory are written in groups (simulated survey
  of 10 million soundings: 21 s → 16 s, identical result).

### 0.1.0-beta.7 (2026-11-09)

- **Observed water levels** at import: each time-stamped sounding is
  corrected with the level of a staff gauge or tide gauge at its time (text
  files `date time, level`, one file or a folder), with the same format
  window as the soundings (columns, unit m / ft, convention, time zone) and
  a curve window.
- **Time zone** of the dates in the custom text format (soundings and water
  levels), converted to UTC.
- **Banner**: drag it anywhere on the chart; position can be locked;
  **horizontal or vertical** with a button on the banner (the vertical banner
  shows the intermediate thresholds).
- **My palettes**: palettes saved as `.cpt` files in a palette folder, offered
  in the preset list and in the banner menu (GMT palettes copied there too);
  `.cpt` files written by PersonalDepth keep the mode and danger zone.
- **Covered area** of the selected sources in *Data management*.
- **Grid or cloud** recognised at import: regular grids (even in projected
  coordinates with rounding noise, or written in degrees) keep their own
  cell; scattered soundings, survey lines and chart soundings are analysed
  (spacing between neighbours, gaps between lines). The nature can be forced
  and a **survey type** given in simple words (single-beam echo sounder,
  multibeam, lidar, chart soundings, lead line).
- **Interpolation at import** of point clouds (sounding lines, scattered
  soundings): triangulation (TIN) of the soundings, limited to a maximum
  distance worked out from the survey (gaps wider than that stay empty).
  Measured cells always win over interpolated ones, from any source.
  *Display* panel: show or hide the interpolated areas, and show them
  lighter or not. Soundings are never taken from interpolated cells; the
  cursor shows "(interpolated)".
- **Very large text files** (over 200 MB, tens of millions of soundings) are
  read and imported in blocks: memory stays around 300 MB instead of growing
  with the file (fixes "Insufficient memory" with the 32-bit Windows build).
- **Tide on the banner** shortened to the height and a short date and time
  (`04/11/26 12:32` in French, `04 Nov 26 12:32` in English), inside the
  banner in both orientations.
- Fixed: after choosing a palette from the banner, the chart followed the
  mouse as if the button were still pressed (Windows).
- Databases written by this version (interpolated areas) need beta.7 or
  newer; databases from earlier versions are read as before (re-import a
  survey to get its interpolation).

### 0.1.0-beta.6 (2026-11-06)

- **Palette banner on the chart** replaces the legend: minimum depth,
  **A** / **M** button (automatic or manual palette), maximum depth, colour
  bar with the safety depth marked, and a gear that opens the panel. In
  automatic mode, a **View** / **All** button chooses between the displayed
  area and all data. Click a depth to type a palette bound, click the colour
  bar to pick a preset. Placed bottom centre (or top centre, bottom left),
  clear of the scale bar and of OpenCPN's edge panning. The cursor readout
  and the banner can be switched separately.
- **Custom text format** at import (*Columns › Custom format*, *Format…*):
  header lines, separator, decimal mark, choice of the X, Y, Z, date and
  time columns, coloured preview, automatic detection, formats saved in
  `.pdfmt` files. Optional date / time patterns (`yyyy/M/d h:m:s.s`,
  `MMM d, y`…) and degree-minute-second coordinate patterns (`D M S.S X`,
  `DDMM.MX`), with a help window. The survey date is taken from the date
  column.
- **File paths with any characters** (Cyrillic, accents…) on Windows.
- **NAD83 State Plane**: all US zones (metres, US survey feet, feet) in the
  list and by EPSG code; ESRI State Plane `.prj` files recognised.
- **Automatic** coordinate system: `.prj` file, otherwise degrees.
- **OpenCPN ENC (S-52)** palette, using OpenCPN's shallow / safety / deep
  contours.

### 0.1.0-beta.5

- **Sounding lines** (single-beam echo sounder, GPS tracks): the storage
  resolution is now estimated from the spacing of consecutive soundings
  (a few metres) instead of the covered area (often 50–100 m). Re-import the
  sources (*Edit…*) to benefit from it.
- **Fixed resolution** at import (*Edit…* for existing sources).
- Import window: scroll bar on small screens.
- English: spaces restored in the cursor readout and messages; file sizes
  in KB / MB / GB; FES2022 Z0 line translated.

### 0.1.0-beta.4

- **New platforms**: packages for macOS 11+ (Intel and Apple Silicon),
  Debian 12 / 13 and Ubuntu 24.04 (64-bit PC), Raspberry Pi OS 64-bit
  (bookworm, trixie) and 32-bit (bookworm), built automatically by GitHub
  Actions. Not yet tested on real systems: feedback welcome.
- macOS: GLSL shaders enabled (live palette, gridded tide).
- Default folder of the vertical references outside Windows: OpenCPN's
  private data folder.
- Illustrated user guide (English, French) with checks for testers, and
  GitHub forms to report a problem or send a test report.

### 0.1.0-beta.3

- **Language**: the user interface is now available in English as well as French.
  It follows OpenCPN's language (*Options › User › General options › Language*):
  French → French, any other language → English. Changing the language in
  OpenCPN rebuilds the plugin windows immediately.
- **Units**: survey files can be imported in metres or feet (the database
  always stores metres). Soundings, isobaths, legend, palette thresholds, safety
  depth and tide heights follow OpenCPN's units (*Options › Display › Units*:
  metres or feet; fathoms are shown in feet).
- **Survey metadata**: the survey date can be set at import and edited in the
  *Data management* list. *Edit…* also changes the Z unit, coordinate system
  and vertical reference of the selected sources: the original files are
  re-read with the new settings. Import settings are now stored per source.
- **Tide curve**: new *Tide curve…* window (height versus time) for every tide
  point used (OpenCPN station, or up to 9 FES2022 points spread over the data),
  legend with checkboxes, automatic bounds (one tide cycle around the chosen
  time) or user-defined, marker at the current or chosen time.

### 0.1.0-beta.2 / 0.1.0-beta.1

First public test versions (Windows, OpenCPN 5.14 32-bit). beta.2 fixes a
crash of OpenCPN when opening the plugin panel.

## Français

### BathyView 0.1.0 (non publié) — à partir de PersonalDepth_pi

- **Fiche du levé** (tâche T25, A-VALIDER Q86) : nouveau bouton *Fiche…* dans *Gestion des données*, pour un ou plusieurs levés :
  auteur, licence, instrument, méthode, accord de partage (non précisé vaut refus ; sa date est gardée) et remarque, tous facultatifs.
  Rien n'est envoyé. La fiche survit à un réimport, au redécoupage des fichiers et à la conversion d'une source « Direct » ; *Retirer*
  l'efface. Les bases existantes s'ouvrent comme avant. Les exports écrivent la licence, l'instrument, la méthode et l'accord ;
  l'auteur et la remarque seulement si une case est cochée.
- **Export de la surface fusionnée** (tâche T24, A-VALIDER Q85) : la fenêtre d'export peut écrire ce que montre la carte, en GeoTIFF ou
  en XYZ. Zone affichée ou base entière, taille des pixels, une référence verticale pour tous (pixels sans lien laissés vides et
  comptés), numéro du levé de chaque pixel et liste des levés (facultatifs). *Exporter…* marche maintenant sans levé sélectionné.
- **Export de plusieurs levés à la fois** : un fichier par levé sélectionné, dans un dossier ; un levé refusé n'arrête pas les autres.
- Les textes disent maintenant « pixel » et non « case » pour la maille des levés.
- **Trous sur la carte corrigés** : en zoomant sur un levé fin, des pixels d'un levé grossier pouvaient manquer au bord d'un troisième
  levé, de résolution intermédiaire.
- **Export d'un levé en XYZ** (tâche T23, A-VALIDER Q84) : listes *Format* et *Coordonnées* dans la fenêtre d'export. Fichier texte, un
  point par pixel, en degrés WGS84 (par défaut), en mètres Web Mercator ou UTM ; des lignes `#` en tête décrivent le fichier.
- **Export d'un levé en GeoTIFF** (tâche T22, A-VALIDER Q83) : nouveau bouton *Exporter…* dans *Gestion des données*, pour QGIS,
  une sauvegarde ou un partage. Levé entier ou zone affichée ; référence verticale du levé ou une autre (refus, sans fichier
  écrit, là où le lien est inconnu) ; altitudes ou profondeurs ; pixels interpolés exclus sauf demande, alors marqués dans une
  deuxième bande. Aucun chemin local dans le fichier ; `SIMULATION` dans le nom et dans le fichier pour des données simulées.
- **Nouveau paquet Windows 64 bits** (`msvc-64`, wxWidgets 3.4.0) pour OpenCPN 5.15 (développement) et 5.16 ; le paquet 32 bits
  (`msvc-wx32`) reste celui d'OpenCPN 5.14. Chaque OpenCPN n'accepte que le sien. Compilé et essayé automatiquement, et
  essayé dans OpenCPN 5.15 x64 sur un seul PC (bac à sable Windows, carte graphique Intel) : import du paquet et d'un
  fichier XYZ, affichage, fermeture et redémarrage. Le guide dit ce que les deux OpenCPN partagent quand ils sont installés ensemble.
- **Nouveaux paquets** : Ubuntu 24.04 et 26.04 (PC 64 bits et ARM), Debian 13 armhf, et OpenCPN en Flatpak de Flathub (PC
  64 bits et ARM), d'après le travail de serjkrog (sea4friends) pour PersonalDepth_pi. Compilés et essayés automatiquement ;
  seuls les paquets PC du Flatpak et d'Ubuntu 26.04 ont été essayés dans OpenCPN (chargement et dessin OpenGL, rendu logiciel). Les paquets Debian 13 annoncent la version « 13 », attendue par OpenCPN 5.14 de
  trixie-backports, au lieu de « n/a ».
- **Traces de sondeur prises pour une grille** : avec le type de données automatique, certains journaux aux positions
  arrondies au mètre (Lowrance) étaient importés comme une grille, donc sans interpolation entre les sondes. Une trace (GPX,
  `.sl2`, `.sl3`, Humminbird, Garmin) est maintenant toujours un nuage de sondes, sauf si « grille » est choisi. Réimporter
  les sources concernées.
- **Sondes 3D des `.sl3` de StructureScan 3D** (tâche T21, A-VALIDER Q80) : nouvelle case de la fenêtre d'import, décochée et
  montrée seulement si un journal en contient. Valeurs approchées, limitées à ± 45° par défaut et calées au centre sur le
  sondeur.
- **Mode d'emploi**, README, page des contributions et guide des données externes : ils parlent désormais de BathyView, avec
  ses paquets, ses dossiers et sa page de signalement (issues
  d'OpenBathy).
- **Marée des stations d'OpenCPN** : OpenCPN peut donner à une station secondaire une hauteur fausse, parfois de plusieurs
  mètres, quand une autre station vient d'être calculée (défaut d'OpenCPN, 5.14 et 5.15). BathyView demande maintenant la
  hauteur d'une façon qui l'évite, pour l'affichage, la courbe de marée et le direct. Les sessions du direct déjà réduites
  avec une station secondaire gardent leur marée.
- **Journal d'OpenCPN** : sans HydroBridge, `opencpn.log` ne reçoit plus deux lignes toutes les 6 secondes environ : une ligne
  quand la connexion échoue, réussit ou est perdue.
- **Langue de l'affichage** : les noms des palettes livrées et des sondeurs de HydroBridge restaient en français dans toutes
  les langues. Mode d'emploi : sous macOS, le journal est `~/Library/Logs/opencpn.log`.
- **Nouvelle-Zélande** (tâche T18, A-VALIDER Q78) : marée prédite de 16 ports principaux de LINZ et hauteurs mesurées de
  7 marégraphes GeoNet (zéro estimé d'après les prédictions sur ± 7 jours, deux capteurs comparés), dans l'onglet
  *Marée*, en direct et à l'import ; référence verticale *NZVD2016* à l'import avec NZGeoid2016 (fenêtre *Données
  externes*). 273 ports secondaires de LINZ, déduits de leur port principal (table de l'almanach 2026-27).
- Onglet *Marée* sans aucune sonde chargée : la marée du centre de la carte est affichée (stations d'OpenCPN, FES2022,
  marégraphes et ports) au lieu de « En attente de données affichées ».
- Onglet *Marée* : la source s'appelle maintenant « Marégraphe ou port en ligne », sans liste de pays.
- Onglet *Marée* : nouveau choix « Sans marée (lac, rivière) ». Le direct et les journaux de HydroBridge n'utilisent plus une
  station de marée d'OpenCPN à plus de 30 km : la source est rangée sans marée et l'onglet *Direct* donne la distance
  (A-VALIDER Q79 b).
- Marégraphes en ligne : un fichier téléchargé avant la fin de sa période est complété plus tard, au lieu d'être gardé
  avec un trou.
- Parti de PersonalDepth_pi 0.1.0-beta.16 (non publié) dans OpenBathy, avec son historique. Comportement
  inchangé ; nouveau nom et nouveaux identifiants pour s'installer à côté de PersonalDepth : plugin
  `BathyView` (`BathyView_pi`), réglages `/PlugIns/BathyView`, dossier utilisateur `BathyView_pi` (palettes,
  références, traductions `BathyView_<code>.po`), paquet `BathyView-<version>_…`. Aucun réglage repris de
  PersonalDepth : choisir un dossier de base propre. Les bases et fichiers de PersonalDepth restent lisibles
  (formats inchangés).
- Tous les symboles cachés sauf `create_pi` / `destroy_pi` (nouvel essai `bathyview_exports`) : les deux
  plugins peuvent être chargés ensemble.
- Code commun d'OpenBathy (`libs/util`) au lieu des copies propres au plugin : JSON, SHA-256, nombres, zlib,
  archives `.zip` / `.7z`, ouverture des fichiers. Code tiers de `deps/` (SQLite 3.38.2, miniz 3.1.2, SDK
  LZMA 26.06), sans modification. Changements visibles :
  - **sommes de contrôle vérifiées par défaut** : un bloc deflate d'un GeoTIFF, ou une tuile `.pdgrid` /
    `.pdtide`, dont l'adler32 est faux est désormais refusé (messages existants « TIFF : bloc compressé
    illisible », « Tuile .pdgrid / .pdtide corrompue ») au lieu d'être lu avec des valeurs fausses ; chaque
    fichier d'un `.zip` téléchargé est contrôlé (CRC-32) : un fichier abîmé est refusé et n'est pas laissé
    sur le disque, nouveau message « Archive zip : somme de contrôle fausse (nom) » (anglais, russe) ;
  - archives `.zip` de plus de 4 Go (zip64) désormais acceptées ; archives lues en flux (moins de mémoire).
- Plus aucun avertissement de compilation (MSVC x86, GCC, Clang) ; les conversions 64 → 32 bits qui
  pouvaient tronquer sur un système 32 bits (cache de nuage de points, enregistrement de shapefile) donnent
  maintenant une erreur.
- **Direct de HydroBridge** (contrat C2, protocole 2.0, WebSocket `ws://<hôte>:10120/v2`) : nouvel onglet
  **Direct** (réception oui / non — oui par défaut, adresse et port de HydroBridge — `localhost:10120` par défaut,
  état de la connexion, session et nombre de sondes reçues, SIMULATION, affichage des sondes du direct,
  effacement). Sondes du direct dessinées sur la carte en points colorés par la palette (douteuses : cerclées,
  rejetées : grises), profondeurs sous la surface telles que reçues, sans marée ; bandeaux en haut de la carte :
  SIMULATION, GNSS À L'ESTIME, et « HydroBridge : déconnecté » seulement après une perte de connexion (A-VALIDER Q19). Nouvel
  essai toutes les 5 s, rattrapage des sondes manquées (`resume`, `fetch`) ; jusqu'à un million de sondes gardées
  en mémoire ; rien n'est encore écrit dans la base. Lecture seule : BathyView n'envoie que `hello` et `fetch` ;
  un identifiant anonyme de l'installation (UUID tiré au hasard) est envoyé, jamais le nom de l'ordinateur.
  Textes en anglais et en russe (A-VALIDER Q14, Q15).
  La palette automatique tient compte aussi des sondes du direct ; les changements de connexion sont écrits
  dans `opencpn.log`.
- Le paquet contient désormais `third-party-licenses.txt` (avis MIT de miniz, CivetWeb et delaunator-cpp).
- **Direct rangé dans la base** (tâche T07a) : chaque session de HydroBridge devient une **source « Direct »** de
  la base courante (« Direct AAAA-MM-JJ hh:mm », heure UTC du début ; classe « Direct »), gardée après la
  fermeture d'OpenCPN et visible dans *Gestion des données* comme les autres (masquer, supprimer, priorités).
  Chaque sonde est réduite au zéro des cartes par la marée de l'onglet *Marée* (stations OpenCPN, FES2022 ou
  marégraphe) à son heure (hauteurs à chaque minute, interpolées) ; sans aucune marée disponible, la source est
  « non rattachée, sans marée » (nom finissant par « (sans marée) », écrit en orange dans l'onglet *Direct*).
  Mise en grille toutes les 30 s et à la fin de la session, moyenne des sondes de chaque case, sans
  interpolation ; sondes valides seulement (nouvelle case « Inclure les sondes douteuses »), jamais les
  rejetées ; nouveau réglage « Pas de la grille du direct » 2, 5 ou 10 m (5 m par défaut ; la case est le pixel
  de tuile le plus proche du pas), pour les sessions suivantes. Les sessions précédentes restent sur la carte
  par leur surface ; la session en cours montre ses points par-dessus sa surface ; une nouvelle session n'efface
  plus rien de la carte. Une session simulée est rangée aussi (« Direct … SIMULATION ») et le bandeau
  SIMULATION reste affiché tant qu'une source simulée est à l'écran. Onglet *Direct* : ligne « Source : Direct
  2026-12-01 09:12 — 12 345 sondes, grille il y a 12 s, marée : FES2022 ». OpenCPN relancé pendant une
  session : toute la session est redemandée à HydroBridge et la source refaite à l'identique. Textes en anglais
  et en russe (A-VALIDER Q29).
- **Conversion en source normale, import des journaux `.hbj`** (tâche T07b) : nouveau bouton **Convertir en
  source normale…** dans l'onglet *Direct* (dernière session) et dans *Gestion des données* (une source « Direct »
  sélectionnée), grisé pendant la session en cours (« Possible après la fin de la session » écrit à côté) ; rien ne
  s'ouvre tout seul en fin de session. Il ouvre la fenêtre d'import réduite aux réglages utiles (type de données
  — sondeur monofaisceau par défaut —, interpolation, méthode, distance max, résolution, bornes, classe —
  « HydroBridge » par défaut —, date — jour UTC du début de la session). Toutes les sondes de la session sont
  redemandées à HydroBridge s'il sert encore cette session, sinon BathyView demande son journal `.hbj` ; les
  sondes reçues sont gardées dans `<dossier de la base>/HydroBridge/` (36 octets par sonde), la source se modifie
  donc comme tout import. Marée de l'onglet *Marée* à l'heure de chaque sonde (même calcul que le direct) ; la
  conversion attend une marée en préparation, demande avant d'importer sans marée et écarte les sondes sans
  hauteur (nombre affiché à la fin). La nouvelle source « HydroBridge AAAA-MM-JJ hh:mm » (classe « HydroBridge »)
  prend la place de la source « Direct » dans les priorités, et la source « Direct » n'est retirée qu'après
  réussite. Session simulée : confirmation, source toujours marquée SIMULATION. Nouveau format d'import
  **« Journal HydroBridge (*.hbj) »** (avec ses journaux suivants `_2`, `_3`…), mêmes réglages ; les `.hbj`
  s'importent seuls ; le journal d'une session qui a sa source « Direct » dans la base la remplace. Sondes
  rejetées toujours écartées, douteuses selon la case de l'onglet *Direct*. Une session convertie n'est plus
  rangée en « Direct » quand HydroBridge la renvoie. Textes en anglais et en russe (A-VALIDER Q30, Q32).
- **Incertitude horizontale `thu`** (tâche T11b, contrat C2 v0.13) : lue dans les messages `soundings` du direct et
  dans les journaux `.hbj` redemandés à HydroBridge (enregistrements de 56 octets), et gardée avec les sondes du
  direct en mémoire et dans le `.hbj` reconstitué ; affichage et base inchangés.
- **Incertitude verticale `tvu`** (recette 0.9 de HydroBridge, contrat C2 v0.15) : désormais remplie par
  HydroBridge ; gardée aussi avec les sondes du direct en mémoire (elle était déjà lue dans les `.hbj` redemandés) ;
  affichage inchangé.
- **Journaux sonar `.sl2` / `.sl3`** (tâche T14a) : lecture des journaux (profondeurs de l'import des sondes),
  mosaïque de sonar latéral et décalage sonde / antenne déplacés dans la bibliothèque commune `libs/sonar`, dont
  HydroBridge se servira aussi (V2). Comportement inchangé : mêmes sondes, même mosaïque pixel pour pixel, mêmes
  décalages, mêmes messages (anglais, russe) ; vérifié par des empreintes relevées avant le déplacement.
- **Journaux sonar : un seul lecteur** (tâche T14b) : les deux lecteurs des journaux `.sl2` / `.sl3` (profondeurs,
  sonar latéral) sont remplacés par un seul, dans `libs/sonar`. Mêmes sondes et même mosaïque qu'avant (empreintes
  inchangées). Une correction : dans un journal `.sl3`, une trame à entête court (128 octets, certaines voies des
  journaux de version 2, par exemple la voie 9) n'arrête plus l'import du sonar latéral ; l'import des profondeurs
  la passait déjà.
- **Curseur de l'échogramme sur la carte** (tâche T16, contrat C2 v0.20, A-VALIDER Q53) : le client du direct
  s'abonne à `cursor`. Le curseur posé dans l'onglet « Échogramme » de la page de HydroBridge apparaît sur la
  carte : cercle et croix magenta à halo blanc au ping, étiquette « Échogramme 10:01:45 UTC · 12,4 m » (heure du
  journal sans recalage, « position du journal » sans la navigation de HydroBridge, SIMULATION si simulé) ; la
  carte ne se déplace jamais. Nouvelle entrée du menu du clic droit **« Échogramme : ping le plus proche »** (visible
  quand HydroBridge est connecté) : demande à HydroBridge le ping le plus proche du point cliqué (rayon de 24 pixels
  à l'échelle de la carte, de 2 à 2 000 m) ; la page de l'échogramme suit. Sans ping proche, bandeau de 5 s
  (« Échogramme : aucun ping à moins de 60 m »…). Délai de réponse écrit dans opencpn.log. Le client du direct se
  connecte aussi à un HydroBridge au repos qui n'a encore rien enregistré. Textes anglais et russes. Couleurs de
  nuit : inchangées (réservées à une session à part).
- **Couches « Intensité du fond » et « Dureté du fond »** (tâche T14f, contrat C2 v0.19, A-VALIDER Q46 c option
  1) : les sondes portant des attributs de fond (journaux d'écran traités par `hydrobridge sonar --sondes` : `bi`,
  `e1`) donnent deux couches d'**imagerie**, « Intensité du fond » (`bi`, dB) et « Dureté du fond » (10·log10
  `e1`, dB), une par flux (un sondeur, une voie, des réglages : jamais mélangés), moyenne par maille de 2 m,
  étirement 2–98 % par couche, palette de l'imagerie ; texte d'information : « valeurs relatives, à comparer pour
  un même sondeur et une même voie ». Faites à partir des sondes du direct (valides et douteuses ; recalculées en
  entier quand des sondes arrivent, source « Direct » de la session convertie avec elle) et à l'import d'un
  journal `.hbj` (classe « HydroBridge », à la place des couches de la même session). Jamais dans la base de
  bathymétrie. Noms, textes et maille : A-VALIDER **Q51**.
- Import d'imagerie (A-VALIDER Q50 f 2) : un GeoTIFF qui déclare `GDAL_NODATA` (mosaïques de HydroBridge) n'a plus
  de fond uniforme cherché : toutes les autres valeurs sont gardées, comme dans les tuiles reçues en direct.
- **Mosaïque du sonar latéral reçue de HydroBridge** (tâche T14e, contrat C2 v0.18) : le client du direct s'abonne
  à `tiles` ; les tuiles de chaque produit (mosaïque calculée par HydroBridge) sont rangées dans la base
  d'**imagerie** (`.pdi`) comme source « Direct » de la session (marquée SIMULATION si besoin), trous entre les
  nœuds de la grille comblés, statistiques, pyramide et redessin : la source est celle que donnerait l'import du
  même GeoTIFF (vérifié par un essai). Les messages manquants sont redemandés ; une mosaïque recalculée remplace sa
  source. Quand la session est convertie en source normale, ses mosaïques le sont aussi (classe « HydroBridge »).
  Le bandeau SIMULATION suit aussi l'imagerie simulée affichée. Nom et présentation : A-VALIDER **Q50**.
- Sources « Direct » : la pyramide d'une source de profondeurs garde maintenant les cases des passages précédents
  (une tuile parente n'était faite que des tuiles changées au dernier passage).
- **Tuiles Web Mercator** (tâche T14d) : le calcul des tuiles des bases d'imagerie et de sondes (`WebMerc`) est
  déplacé dans la nouvelle bibliothèque commune `libs/geo`, dont HydroBridge se sert aussi. Comportement inchangé
  (même code, vérifié sur des valeurs de référence calculées à part). BathyView lit les mosaïques GeoTIFF écrites
  par HydroBridge comme toute imagerie (vérifié par un essai).
- **macOS : le plugin se charge dans OpenCPN 5.14** (tâche T15 ; PersonalDepth beta.15 ne s'est jamais chargé
  sur le Mac d'un testeur). La bibliothèque macOS (et Linux) est compilée sans les assertions de wxWidgets :
  OpenCPN pour macOS livre un wxWidgets qui n'en a pas (`Symbol not found: _wxTheAssertHandler`). La marée
  d'OpenCPN n'utilise plus de `dynamic_cast` vers une classe d'OpenCPN (`HostApi121`). `metadata.xml` annonce
  désormais l'**API 1.21**, celle que BathyView exige réellement (OpenCPN 5.14) : OpenCPN 5.12 refuse le paquet à
  l'import au lieu d'échouer à son chargement (`symbol not found '__ZTI10HostApi121'`). Nouveaux essais
  `bathyview_symbols` (symboles demandés à OpenCPN : pas de wxWidgets en mode débogage, pas d'information de type
  d'une classe d'OpenCPN, rien hors de l'API 1.21, API annoncée = API exigée ; vérifié en échec sur les anciens
  défauts) et, sous macOS, `bathyview_macos` (architectures, wxWidgets pris dans OpenCPN.app, signature). Pas
  encore d'adresse de téléchargement dans `metadata.xml` : la flèche de téléchargement d'*Options › Plugins* ne
  marche pas, le paquet s'importe à la main.

- **Journaux XTF et EdgeTech JSF** (tâche T19g, A-VALIDER Q61) : les journaux de sonar latéral de levé (`.xtf`,
  `.jsf`) s'importent en mosaïque dans *Imagerie* ; filtres de fichiers et bulle d'aide les citent (anglais, russe).
  Pas d'import en traces (ils donnent la hauteur du poisson au-dessus du fond, pas une profondeur). Messages nouveaux
  pour les journaux abîmés.

- **Journaux Humminbird et Garmin** (tâche T19f, A-VALIDER Q58) : les journaux Humminbird (`.DAT` avec le dossier
  des `.SON` à côté ; 9xx, Helix, Solix, Onix) et Garmin `.RSD` (sommes de contrôle vérifiées) s'importent comme
  les `.sl2` : mosaïque du sonar latéral dans *Imagerie* (SideImaging, SideVü), traces de profondeur dans l'import
  de bathymétrie. Un `.dat` n'est lu comme journal Humminbird que si son contenu en est un ; les `.dat` XYZ sont lus
  comme avant. Filtres de fichiers et bulles d'aide nomment les nouveaux formats (anglais, russe) ; messages
  nouveaux pour les journaux abîmés (anglais, russe).

- **Source d'imagerie « Direct » nouvelle en tête de liste** (tâche T19b, A-VALIDER Q57 e) : une mosaïque reçue
  de HydroBridge pour une session nouvelle est maintenant rangée en premier (les autres sources descendent d'un
  rang), et non plus en dernier ; un deuxième rejeu du même journal ne se dessine plus sous le premier. Les sources
  importées gardent leur règle.

- **Très gros fichiers : mémoire bornée** (tâche T17 ; un XYZ de plus de 2 Go d'un testeur échouait après un long
  délai sur « Mémoire insuffisante : augmenter la taille de cellule »). L'import par blocs au-delà de 200 Mo
  couvre maintenant les grilles ESRI ASCII (les colonnes personnalisées l'étaient déjà) ; le comblement des trous
  d'un levé maillé ne garde plus toutes les tuiles comblées en mémoire jusqu'à la fin de la passe (pointe de
  626 Mo au lieu de 228 Mo pour la grille d'essai de 2,1 Go, davantage pour un levé plus étendu), même résultat au
  pixel près ; une lecture entière réserve la mémoire d'après les octets par ligne mesurés sur le fichier, et non
  plus taille ÷ 28. Import d'un XYZ de 2,1 Go (79 millions de sondes) et d'un fichier de 4,3 Go en colonnes
  personnalisées sous Windows x86 : mémoire de pointe 228 et 241 Mo. Les fichiers lus d'un bloc (GeoTIFF, TIN LandXML, traces) dont la lecture dépasserait
  environ 600 Mo (32 bits) ou 4 Go (64 bits), estimée sur le début du fichier, sont signalés tout de suite, avant
  la lecture, avec le choix de les laisser de côté. Un manque de mémoire ne ferme plus OpenCPN, sur aucun chemin
  d'import ou d'affichage (opérations de la base, marée FES2022) : message de l'import « Mémoire insuffisante pour
  importer ce fichier ; la base n'est pas modifiée… », de la mise en grille « Mémoire insuffisante pour la mise
  en grille… » (anglais, russe). Textes et seuil : A-VALIDER **Q54**.

- **Compilation : essais avec AddressSanitizer et UndefinedBehaviorSanitizer** (option CMake `OPENBATHY_SANITIZE`,
  GCC et Clang ; environnement d'essai local sous WSL : `docs/essais-locaux.md`). Premier passage complet (Clang 19) :
  aucune erreur mémoire, aucune fuite ; un comportement indéfini corrigé dans le codage des tuiles (décalage à gauche
  d'un résidu négatif, mêmes octets écrits).

- **Sondes aberrantes : filtre automatique et éditions manuelles, partie technique** (tâche T20, retour d'un testeur :
  sondes isolées trop profondes ou trop hautes le long des routes, sondeur aéré par mauvais temps). Rien de visible
  encore : le filtre est **arrêté** et la fenêtre n'a ni réglage ni outil d'édition tant que l'auteur n'a pas choisi
  (A-VALIDER **Q64**). À l'import d'un nuage (pas d'une grille), chaque sonde est comparée à ses voisines de la même
  route (fenêtre de 31 sondes, pente locale retirée) et à la surface locale des routes voisines ; le seuil dépend de
  la profondeur et s'ouvre sur les pentes raides. Les sondes rejetées sont **rangées à part dans la base** (jamais
  supprimées) et comptées dans l'analyse de la source. Les éditions manuelles (un polygone, rejeter ou rétablir,
  sources par leur nom) sont rangées en surcouche de la base (`BathyView_edits.json`) et réappliquées à chaque import
  ou réimport ; elles l'emportent toujours sur le filtre ; une édition recalcule la grille, la surface interpolée et
  la fusion de la zone touchée seulement (même résultat qu'un réimport, au pixel près). Mesuré sur un levé simulé
  avec un canyon de 500 m (pente 0,5) : 98,0 % des 562 pics connus retrouvés (aération, double écho, écho de
  surface), aucune fausse alarme. L'analyse de la source donne aussi le nombre de sondes écartées hors de la
  couverture de la référence verticale (jusqu'ici silencieux quand une partie seulement du levé l'était).
- **Sondes aberrantes : réglages et outil d'édition** (T20, A-VALIDER Q64). Fenêtre d'import, cadre « Nature du
  levé » : « Écarter les sondes aberrantes » (**arrêté par défaut** ; jamais pour une grille), seuil « % de la
  profondeur » + « m » (10 % et 0,5 m) et « Comparer aussi aux routes voisines » (cochée). Gestion des données :
  nouvelle colonne « Rejetées » (filtre et éditions ; total par classe, détail dans le panneau d'information) et
  bouton **« Éditer les sondes… »** : une zone est tracée sur la carte (clic par sommet, double-clic pour fermer,
  Échap pour annuler ; la carte ne bouge pas aux clics pendant le tracé, la molette zoome toujours), puis ses sondes sont rejetées ou rétablies pour les
  sources sélectionnées dans la liste, ou pour toutes ; liste des éditions de la base (date, action, sources) avec
  « Supprimer l'édition… », qui relit les sources concernées depuis leurs fichiers d'origine (la fenêtre d'import
  s'ouvre pour vérifier leurs réglages ; refusé si un fichier manque). Onglet de la base : couche **« Sondes
  rejetées »**, masquée par défaut : petites croix (rouges : filtre, violettes : édition) sous les isobathes, les sondes
  chiffrées et le bandeau, profondeur à la référence
  d'origine au survol, au plus 100 000 dans la vue (bandeau « zoomer » au-delà). Textes en anglais et en russe.
- **Correction : direct de HydroBridge reçu mais jamais rangé** (Windows, version 32 bits). Les délais étaient
  comptés sur un entier de 32 bits, trop petit pour l'horloge en millisecondes : environ un jour sur deux (le signe
  de l'horloge tronquée change tous les 24,9 jours, ici depuis le 17 décembre 2026), la première mise en grille
  « Direct », le premier rangement de l'imagerie (mosaïque du sonar latéral) et celui des attributs de fond étaient
  remis sans fin, sans rien au journal ; de même l'attente de la marée d'un journal HydroBridge. Délais comptés sur
  64 bits (nouvel essai `bathyview_time_diffs`). Quand le direct attend depuis plus d'une minute sans être rangé,
  une ligne par minute au journal d'OpenCPN dit ce qui le retient (base occupée, marée, erreur).
- **Correction : curseur de l'échogramme d'un sonar en direct jamais montré sur la carte.** Un curseur posé sur un
  ping d'un sonar en direct (Omniscan, Ping 1D ; pas de numéro de trame, `ping` −1 depuis le contrat C2 v0.22) était
  refusé à la lecture : un clic sur une bande du direct dans l'échogramme de HydroBridge ne déplaçait rien, et
  « Échogramme : ping le plus proche » ne montrait que les journaux relus. Accepté désormais ; avec la recherche de
  HydroBridge dans les sonars en direct et dans la fauchée du latéral (A-VALIDER Q66, Q67), l'entrée du clic droit
  trouve le ping sous la mosaïque.

- **Contacts du sonar latéral** (tâche T19e, contrat C2 v0.24, A-VALIDER Q69) : les contacts repérés dans
  l'échogramme de HydroBridge sont reçus avec leur vignette, montrés tout de suite et rangés dans la base d'imagerie
  (`.pdi`, table `contacts`). Carte : pastille ronde de 22 px à halo blanc, dessin par type (coque, rocher, carré,
  point) ; proposé orange à bord en tirets, validé vert, rejeté gris barré (caché sauf case « Contacts rejetés ») ;
  étiquette « Épave · ≈ 2,7 m » à partir de 1:20 000. « Contacts… » (onglet Données, ou clic droit sur la carte,
  contact le plus proche choisi) : liste, vignette, position, note ; « Valider », « Rejeter », « Remettre à
  proposé », « Centrer » ; « Retirer » pour un contact supprimé dans HydroBridge que vous aviez validé ou rejeté.
  Choix gardés par UUID dans `BathyView_contacts.json` à côté de la base, jamais écrasés par une mise à jour
  (« modifié depuis votre choix ») ; rien n'est écrit chez HydroBridge. Textes en anglais et en russe.
- **Export des contacts validés** (tâche T19h, A-VALIDER Q71 l) : bouton « Exporter les contacts validés… » de la
  fenêtre « Contacts » ; GPX ou GeoJSON choisi dans la fenêtre d'enregistrement, mêmes fichiers que HydroBridge ;
  `_SIMULATION` toujours ajouté au nom si un contact est simulé.
- **Contact depuis la carte** (tâche T19k, contrat C2 v0.26, A-VALIDER Q72) : clic droit sur la carte, « Contact ici dans
  HydroBridge… » ; la page appairée de HydroBridge ouvre sa fenêtre de contact sur le passage du sonar latéral le plus
  proche, ou le navigateur s'ouvre si aucune page ne l'est. BathyView reste en lecture seule.
- **Couleurs de jour, de crépuscule et de nuit** (A-VALIDER Q76) : BathyView suit le mode de couleurs d'OpenCPN, sans
  réglage. Couleurs de profondeur, imagerie et leurs légendes sont assombries par le même calcul (moitié au
  crépuscule, quart la nuit) ; sondes chiffrées et isobathes deviennent claires à bord sombre ; les classes les plus
  sombres de « Nature du fond » gardent une luminosité minimale ; SIMULATION, les autres bandeaux et les symboles sont
  moins assombris. Les fenêtres prennent le fond gris d'OpenCPN avec des textes lisibles, les courbes de marée et de
  niveau d'eau un fond sombre. Affichage seulement : bases, exports et couleurs enregistrées ne changent pas.
- **Couche « Nature du fond »** (tâche T19i, contrat C2 v0.27, A-VALIDER Q73) : classes d'écho calculées et nommées dans
  HydroBridge, en couleurs fixes (jamais mélangées, à tous les zooms), avec une légende compacte (détails au survol, déplaçable à la souris, A-VALIDER Q74) ; le
  curseur donne la classe. Les noms suivent HydroBridge ; un nouveau classement remplace le précédent. Ce n'est pas une
  nature de fond vérifiée. Essayée sur des données simulées seulement.
- Textes sur la carte (OpenGL) : images des caractères gardées par taille de police, au lieu d'être refaites plusieurs
  fois par image.
- **Contour d'un contact** (suite de T19e, contrat C2 v0.25, A-VALIDER Q70 b) : le contour tracé dans l'échogramme
  de HydroBridge est reçu avec le contact, rangé dans la base (colonne `outline`, ajoutée à l'ouverture d'une base
  plus ancienne) et dessiné autour de la pastille à partir de 1:5 000 (trait fin de la couleur de la pastille,
  liseré blanc). « Contacts… » montre « Contour de n sommets ». Un contour nouveau ou changé compte comme « modifié
  depuis votre choix » ; les contacts sans contour gardent leur choix tel quel.

### 0.1.0-beta.16 (non publiée)

- Fichiers texte de plus de 2 Go (XYZ, GPX) et archives : taille du fichier
  lue sur 64 bits sous Windows (OpenCPN 32 bits), d'où la progression de
  l'import de nouveau affichée pour ces fichiers. Nouveau test : fichiers et
  bases dans des dossiers aux noms accentués ou en cyrillique (XYZ, `.pdb`,
  `.pdi`, netCDF).

### 0.1.0-beta.15 (2026-11-25)

- **Fenêtre Données externes** (onglet *Données*, cadre *Surfaces de
  référence verticale*, et onglet *Marée*) : liste des fichiers de référence
  avec producteur, licence et état. Les données libres (BathyElli ZH et NM du
  Shom, RAF20 et RAC23 de l'IGN) se téléchargent d'un clic sur le site même
  des producteurs : licence affichée d'abord, empreinte SHA-256 contrôlée,
  archives `.7z` décompressées par le plugin (décodeur du LZMA SDK, domaine
  public), fichiers rangés dans le dossier des références, surfaces de la
  base mises à jour sur demande. Plus besoin de Python. FES2022 et la MSS
  (compte AVISO) ouvrent leur page d'instructions et se règlent avec
  *Choisir le fichier…* ; NOAA VDatum règle le dossier *Pays*. Le catalogue
  est intégré au plugin et se met à jour depuis le dépôt (`data/catalog.json`)
  sans nouvelle version.
- **Marégraphe en ligne comme source de marée** (onglet *Marée*,
  *Marégraphe en ligne : hauteur observée*) : la hauteur d'eau mesurée par le
  marégraphe REFMAR le plus proche (France ; ou celui choisi), surcote comprise,
  s'ajoute aux profondeurs : maintenant (reprise toutes les 5 minutes en
  tâche de fond) ou à une date passée choisie. La courbe de marée montre les
  mesures avec la prédiction de la station OpenCPN voisine, nommée avec son
  fichier de marées (ex. *Prédiction OpenCPN (HARMONIC)*) ; le guide explique
  que les stations OpenCPN gardent le zéro de leur fichier (TICON à Le
  Conquet : environ 0,34 m au-dessus du ZH du Shom). Pendant le
  téléchargement des mesures, la courbe l'indique. Prévu pour accueillir les
  réseaux de marégraphes d'autres pays.
- **Marégraphes NOAA CO-OPS** (États-Unis, domaine public, hauteurs au-dessus
  du MLLW) : deuxième réseau de marégraphes en ligne, à l'import et dans
  l'onglet *Marée* ; en mode *le plus proche*, le marégraphe le plus proche
  tous réseaux confondus.
- Fenêtre *Données externes* : **Convertir…** transforme les fichiers
  netCDF d'AVISO aux formats du plugin, sans Python : le dossier FES2022b en
  `.pdtide` (quelques minutes), la surface moyenne CNES_CLS 2025 en
  `.pdgrid` (moins d'une minute), puis les règle. Lecteur netCDF-3 et
  netCDF-4 / HDF5 intégré (ce qu'écrivent netCDF-C et GDAL pour des grilles :
  deflate, shuffle, fletcher32), sans bibliothèque externe. Conversion en
  tâche de fond avec barre de progression ; annulée, elle reprend où elle
  s'était arrêtée. Mêmes valeurs que les scripts Python, vérifiées sur les
  fichiers AVISO complets (aucune différence sur les 34 ondes et sur les
  217 millions de nœuds de la MSS). Les scripts restent disponibles.
  Catalogue version 3.
- Fenêtre *Données externes* : nouvelle ligne **Zéro des cartes d'un autre
  pays (grille officielle)** : **Convertir…** transforme la grille d'un
  service hydrographique (VORF, HyVSEPs… ; GeoTIFF en longitude / latitude,
  netCDF, `.gtx`, `.asc`) en un `.pdgrid` rangé dans le dossier *Pays*, avec
  son nom et ce que donnent ses valeurs (zéro des cartes par rapport au
  niveau moyen, ou au-dessus de l'ellipsoïde ; inversion du signe). Plus
  besoin de GDAL ni de Python pour ces grilles.
- Corrigé : les tirets et coches de la fenêtre *Données externes*
  (progression de la conversion, rapport de *Vérifier les fichiers*)
  s'affichaient en caractères illisibles sous Windows.
- Corrigé : les stations de marée d'OpenCPN dont les données sont en pieds
  (la plupart des stations NOAA du fichier `harmonics-dwf`, certaines
  stations de `HARMONIC`) donnaient des hauteurs 3,28 fois trop grandes, dans
  la marée ajoutée aux profondeurs comme dans la courbe de marée : OpenCPN
  rend la hauteur dans l'unité de la station sans dire laquelle. Le plugin lit
  maintenant l'unité de la station dans les fichiers de marées (`.tcd`,
  `HARMONIC`). Vu à Charleston (marégraphe NOAA et prédiction).
- Courbe de marée : la légende s'élargit pour montrer les noms longs
  (fichier de marées de la prédiction) ; un nom trop long pour la fenêtre est
  abrégé par « … ».
- Problème connu : aux États-Unis, les stations de marée `harmonics-dwf`
  d'OpenCPN prédisent environ 0,3 m (1 ft) plus bas que les marégraphes de la
  NOAA, sur les côtes Est comme Ouest, avec la même forme et les mêmes heures.
  Probablement le zéro de ces stations dans le fichier de marées ; en cours
  d'analyse. Préférer là-bas le marégraphe en ligne pour la hauteur réelle.
- Fenêtre *Données externes* : **Vérifier les fichiers** recontrôle les
  empreintes SHA-256 des fichiers installés (fichiers BathyElli listés un à
  un dans le catalogue, désormais version 2).
- **Marégraphes REFMAR** (import, *Hauteurs d'eau observées*, **Marégraphe…**) :
  les hauteurs d'eau des marégraphes du Shom (France, Licence Ouverte) se
  téléchargent pour la période du levé, depuis le marégraphe le plus proche
  du centre de la carte, et corrigent directement les sondes. Les fichiers
  texte REFMAR téléchargés à la main sont aussi reconnus (meilleure source
  de chaque jour, mètres au zéro hydrographique).
- Docs : les liens RAF20 / RAC23 de l'IGN ont changé (les anciens donnaient
  « page introuvable »).

### 0.1.0-beta.14 (2026-11-20)

- Fichiers `.prj` sans code EPSG connu (WKT ESRI exportés par QGIS, WKT2)
  lus paramètre par paramètre : projections Mercator (1SP, 2SP, ESRI, Web
  Mercator), Mercator transverse (Gauss-Krüger), Lambert conique conforme et
  stéréographiques, ellipsoïde, TOWGS84 (datums courants comme Pulkovo 1942,
  ED50, OSGB36, NAD27, NTF s'il manque). S'applique aux traits de côte
  personnels (shapefile) et aux levés accompagnés d'un `.prj`. Avant, un
  trait de côte en « World Mercator » n'était pas reconnu. Signalé par Baikal.
- Traits de côte personnels tracés en **polylignes refermées** (premier point
  = dernier : contours de lac et d'îles exportés en lignes par QGIS)
  désormais pris comme polygones : ils masquent la terre comme des polygones.
  Avant, seuls les shapefiles de polygones masquaient la terre.
- Un fichier de cellule (`.pdb`, `.pdi`) dont la dernière source est retirée
  est maintenant supprimé, au lieu de rester dans la liste avec 0 source. Les
  fichiers vides laissés par les versions précédentes sont supprimés à
  l'ouverture de la base.
- Corrigé : le résumé de la palette automatique (onglet *Affichage*) restait
  dans la langue ou l'unité précédente après leur changement dans OpenCPN.
- **Bandeau de palette** : la ligne isobathes / sondes est remplacée par une
  icône (anneaux) qui ouvre un menu : isobathes, seuils de la palette ou
  intervalle (valeurs rondes ou saisie), sondes, réglages. Isobathe
  maîtresse, décimales et taille du texte restent dans l'onglet *Affichage*.
  Suggestion de Baikal.
- **Icône de la barre d'outils** : nouveau réglage *Icône* (onglet
  *Affichage*) : elle ouvre le panneau (comme avant) ou affiche / masque tout
  le plugin. Le panneau s'ouvre aussi par le clic droit sur la carte
  (*PersonalDepth…*). Suggestion de Baikal.
- **Réglages d'import de l'imagerie** : fond, pixel, égalisation et décalage
  du sonar réunis sous *Réglages d'import*, avec **Réimporter la sélection**
  pour les appliquer aux images déjà dans la base (même date, même classe).

### 0.1.0-beta.13 (2026-11-19)

- **Imagerie du fond** (réflectivité, rétrodiffusion, mosaïques de sonar
  latéral) : cadre *Imagerie* de l'onglet *Données*. Les images GeoTIFF (dB, niveaux de
  gris 8/16 bits, palette) s'importent dans une base d'imagerie (fichiers
  `PD_*.pdi`, dans le même dossier que la bathymétrie). C'est le cas des
  mosaïques diffusées gratuitement par l'Ifremer, Infomar ou EMODnet. Les
  valeurs d'origine sont conservées et lues au curseur (ex. `Imagerie
  -18.4 dB`). Chaque image est étirée pour l'affichage entre ses valeurs à
  2 % et 98 %, mesurées à l'import. Le fond uniforme autour d'un levé (blanc
  255 ou noir 0) est détecté et écarté automatiquement. Rendu en niveaux de
  gris, cuivre ou sépia, avec points noir et blanc, gamma et inversion,
  modifié instantanément sans relire les fichiers. Les interrupteurs
  *Bathymétrie* et *Imagerie* sont séparés. Les deux couches se
  superposent, l'utilisateur choisit celle du dessus et chacune a sa propre
  opacité. Isobathes et sondes restent toujours au-dessus. Une mosaïque de
  50 millions de pixels s'importe en 20 s environ. Les réglages d'affichage
  des deux couches sont réunis dans l'onglet *Affichage*. Le bandeau de
  palette reçoit une rampe grise pour l'imagerie (bornes noir / blanc en %
  de l'étirement, **A** / **M** contraste automatique sur la **Vue** ou
  **Tout**, palette et inversion au clic).
- **Sonar latéral des sondeurs de plaisance** (journaux Lowrance / Simrad /
  B&G `.sl2` / `.sl3`, canal StructureScan / SideImaging) importé depuis
  l'onglet *Données* (cadre *Imagerie*) en mosaïque géoréférencée. Distance oblique ramenée à
  la distance au sol avec la profondeur de chaque ping. Positions interpolées
  entre les points GPS, cap tiré de la route lissée. Parasites des autres
  sondeurs (traits brefs sur un seul ping) retirés. Égalisation glissante
  facultative : même luminosité moyenne du centre au bord de la fauchée,
  malgré les changements de gain ou de portée, et bruit coupé au-delà de la
  portée acoustique. Les lignes qui se recouvrent sont moyennées, pondérées
  par la force du signal. Hauteur au-dessus du fond lue sur l'image même
  (premier écho du fond), route lissée, rayures de gain d'un ping à l'autre
  corrigées, et chaque ping rééchantillonné au sol (image plus nette près du
  bateau : les rides de sable apparaissent). Position de la sonde par rapport
  à l'antenne GPS : estimée sur les lignes parcourues en sens opposés
  (principe du « patch test » : une même tache du fond vue des deux sens est
  décalée de deux fois l'écart), ou saisie. Pixel de la mosaïque : portée / 400, entre 0,1 et
  1 m, élargi pour les levés très étendus. Un journal de 1,1 Go (8 km de
  route) s'importe en 40 s environ.
- **Traces de sondeur : décalage sonde / antenne GPS** (fenêtre d'import,
  section *Avancé*). Journaux et GPX n'indiquent jamais si les positions sont
  corrigées ; le décalage est estimé sur les lignes parcourues en sens
  opposés, d'abord sur les profondeurs (patch test : sur une pente qui varie
  le long des lignes, les deux sens ne donnent la même profondeur qu'une fois
  le décalage appliqué ; la valeur trouvée comprend aussi le retard de la
  profondeur du sondeur), sinon sur le sonar latéral du journal ; ou saisi.
  Levé du lac de Baikal : environ 6,5 m, retrouvé à l'identique sur les deux
  moitiés du levé. Indiqué dans l'analyse de la source. Estimé, les champs
  *avant* / *tribord* sont grisés et montrent le décalage obtenu (de même pour
  le sonar latéral dans le cadre *Imagerie*) ; case décochée, ils portent les
  valeurs mesurées, appliquées aussi quand l'estimation échoue.
- **Panneau réorganisé** : les onglets *Palette* et *Isobathes et sondes*
  rejoignent *Affichage*, qui réunit tout ce qui règle l'aspect des données,
  sans défilement : en haut, couches et référence verticale des profondeurs
  affichées (zéro des cartes, LAT, niveau moyen, ellipsoïde) ; à gauche,
  palette et seuils, isobathes et sondes ; à droite, relief et lissage,
  imagerie, bandeau et curseur. Libellés courts, texte complet en bulle
  d'aide.
- **Onglet Données** : les onglets *Base* et *Imagerie* sont réunis (trois
  onglets : Données, Marée, Affichage). En haut, le dossier de la base
  (`.pdb` et `.pdi`) avec un seul bouton *Arrêter* et une seule ligne d'état ;
  à gauche, les fichiers de bathymétrie et le trait de côte ; à droite,
  l'imagerie et les surfaces de référence verticale. Le panneau s'ouvre à la
  taille qui fait tenir chaque onglet sans défilement.
- **Isobathes et sondes dans le bandeau de palette** : une ligne en bas
  affiche ou masque d'un clic les isobathes et les sondes, et change
  l'intervalle des isobathes (valeurs rondes, seuils de la palette ou valeur
  saisie), l'isobathe maîtresse, les décimales et la taille du texte des
  sondes. Couleurs de profondeur masquées, la ligne reste seule.
- Isobathes et sondes, si elles sont cochées, restent toujours au-dessus des
  couleurs de profondeur et de l'imagerie, et restent affichées quand les
  couleurs *Bathymétrie* sont masquées (ex. isobathes sur une mosaïque de
  réflectivité).
  L'onglet *Base* garde les surfaces de référence (MSS, fichiers des autres
  pays, mise à jour, migration) ; la référence des données d'origine reste
  définie à l'import.
- **Grilles GeoTIFF sans GDAL** : lecteur intégré ; la bathymétrie en
  GeoTIFF (`.tif .tiff`) s'importe maintenant sur toutes les plateformes, y
  compris le paquet Windows. Fichiers en bandes ou en tuiles, sans
  compression, LZW, Deflate ou PackBits, valeurs entières ou réelles, BigTIFF
  (plus de 4 Go), lus bloc par bloc sans charger tout le fichier. Le système
  de coordonnées est lu dans le fichier : géographique, systèmes projetés
  EPSG, ou projections Mercator, Mercator transverse et Lambert définies par
  l'utilisateur ; à défaut, dans un fichier `.tfw`. NoData du fichier. Les
  versions compilées avec GDAL s'en servent pour les autres variantes.
- Grilles en degrés (GeoTIFF, ASC, texte) rangées à leur pas le plus fin :
  le pas est-ouest aux latitudes moyennes et hautes (ex. 4,0 m au lieu de
  6,4 m à 51° N pour une grille « 5 m »). Avant, le pas nord-sud, plus
  grossier, était retenu et le détail est-ouest perdu. Les pixels de la base
  situés entre deux nœuds de la grille sont comblés par interpolation
  linéaire entre les nœuds (le long des lignes, puis des colonnes) : ni ligne
  ni colonne vide, et des isobathes sans marches. Ces pixels comblés
  s'affichent comme la grille mais ne sont jamais pris comme sondes
  chiffrées. Réimporter ces grilles pour en profiter. Une base qui contient
  de telles grilles n'est plus entièrement lisible par les versions
  antérieures.

### 0.1.0-beta.12 (2026-11-17)

- **Traces de sondeur** : import des fichiers GPX (Garmin et autres : traces,
  routes et waypoints portant une profondeur en extension, `gpxx:Depth`,
  `gpxtpx:depth`…) et des journaux sonar Lowrance / Simrad / B&G `.sl2` /
  `.sl3` (profondeur sous le transducteur de chaque ping ; image sonar
  sautée ; canal primaire, sinon DownScan, sinon secondaire ; pings d'une
  même position GPS réduits à leur médiane). Les sondes gardent leur heure :
  les hauteurs d'eau observées s'appliquent ; le *décalage Z* de l'import
  ajoute l'enfoncement du transducteur. Un journal de 1 Go se lit en
  quelques secondes sur PC (la lecture du fichier domine, aussi sur
  Raspberry Pi).
- **Traits de côte personnels** (onglet *Base*, cadre *Trait de côte*,
  *Personnels*) : KML / KMZ (polygones et lignes de Google Earth),
  shapefiles quelconques (polygones et polylignes, 2D/Z/M, système du
  `.prj`) et GeoPackage (`.gpkg`, toutes les tables d'entités, système de la
  table), en plus du fond OSMSHP / GSHHG. Le côté eau est celui des sondes :
  un polygone qui entoure les sondes trace l'eau (un lac et ses îles), un
  polygone sans sondes trace la terre (îles, côte). Les gros shapefiles sont
  lus à la demande par carré de 1° (*Limite terre-mer* de la France,
  170 Mo : 0,3 s, quelques Mo).
- **Rivage = isobathe 0** (sources *non rattachées* : lacs, retenues) : à
  l'import, la surface interpolée descend vers 0 au rivage au lieu de
  s'arrêter à la dernière ligne de sondes. Le rivage ne sert qu'à
  l'interpolation : aucune sonde n'est ajoutée, et la distance D
  d'interpolation reste la limite.
- **Surfaces de référence verticale gardées dans chaque `.pdb`** : chaque
  fichier de base garde une copie des surfaces de son emprise. Un `.pdb`
  copié seul dans un autre dossier, ou partagé sans
  `PersonalDepth_datum.sqlite`, rapporte ses surfaces à l'ouverture de la
  base et s'affiche au même zéro des cartes. Les bases existantes reçoivent
  leurs copies à la première ouverture (rapide ensuite : rien n'est réécrit
  tant que les surfaces ne changent pas).
- **Zéro des cartes officiel des autres pays** (onglet *Base*, cadre
  *Référence verticale*, *Pays*) : un dossier pour les fichiers officiels,
  reconnus tout seuls et utilisés là où ils existent, LAT FES ailleurs. Les
  grilles régionales NOAA VDatum (`mllw.gtx`, MLLW des États-Unis) sont lues
  directement ; les autres pays (VORF, HyVSEPs, NLLAT2018…) par des fichiers
  `.pdgrid` de grandeur `CD/MSL` ou `CD/WGS84` (`tools/pdgrid_convert.py
  --quantity`). Le cadre dit en clair si le zéro affiché est officiel (✓) ou
  approché (≈ LAT FES). L'affichage par défaut s'appelle maintenant *Zéro des
  cartes officiel du pays, comme les cartes marines*.
- Corrigé : carte tournée (route ou cap en haut, ou touches de rotation) :
  pour certains caps, la bathymétrie passait à un niveau très grossier (floue,
  sans isobathes) ; les coins de l'écran étaient pris pour un franchissement
  de l'antiméridien, ce qui faussait l'échelle d'affichage. Signalé par Baikal.
- Carte tournée (route ou cap en haut) : seules les cellules de l'écran
  tourné et de sa marge sont calculées, et non plus tout le rectangle qui
  l'englobe (jusqu'à deux fois plus de cellules) ; la vue ne descend plus à
  un niveau plus grossier à son rechargement ; la marge se réduit (jusqu'à
  10 %) si nécessaire.
- Zoom plus réactif : une vue de la base en cours de calcul est arrêtée dès
  que le zoom ou le déplacement la rend inutile, au lieu d'enchaîner des
  vues périmées.
- Déplacement et zoom plus fluides avec les isobathes : elles sont projetées
  une fois à leur calcul, puis placées à l'écran par la carte graphique (une
  seule transformation par image) au lieu d'être reprojetées point par point
  à chaque image ; leurs valeurs sont placées de la même façon.
- Zoom au-delà de la résolution des données : la vue garde une marge pleine
  autour de l'écran, d'où moins de rechargements en faisant glisser la carte.
- Plus d'à-coup à l'arrivée d'une nouvelle vue de la base (OpenGL) : ses
  textures et ses isobathes sont préparées quelques millisecondes par image
  pendant que la vue actuelle reste affichée, puis elle la remplace. Pendant
  qu'on fait glisser la carte, les sondes et les valeurs d'isobathes suivent
  le mouvement et sont choisies à nouveau à l'arrêt.
- Diagnostic : `PerfLog=1` dans la section `[PlugIns/PersonalDepth]` de
  `opencpn.ini` écrit les temps d'affichage du plugin dans le journal
  d'OpenCPN toutes les 3 s d'activité (images par seconde, temps par image,
  textures, isobathes, recalculs de la vue).
- *Zones interpolées plus claires* : les petits trous entre les sondes d'un
  levé dense (jusqu'à 2 cellules d'une cellule mesurée) ne sont plus
  éclaircis ; aux grandes échelles cela donnait un aspect de grillage.
- Corrigé : petits lacs, retenues et rivières sont rangés en terre par OSMSHP
  et GSHHG ; le masque terre effaçait toute l'interpolation de leurs levés.
  Quand la plupart des sondes mesurées d'une tuile (ou du levé) tombent sur
  la « terre », le fond de carte ne connaît pas ce plan d'eau et n'est pas
  appliqué.

### 0.1.0-beta.11 (2026-11-16)

- Corrigé : station de marée et zone de la marée FES2022 choisies d'après
  **toutes** les sources visibles de la base. Avec des levés des deux côtés
  de l'Atlantique, le « centre » tombait en plein océan (station des Açores
  affichée au Conquet). La marée utilise maintenant les sources affichées à
  l'écran, ou la carte elle-même, et suit la carte quand elle change de zone.

### 0.1.0-beta.10 (2026-11-13)

- **Référence verticale commune** : la base range désormais les profondeurs
  sous le **niveau moyen** et y relie chaque référence par des surfaces
  calculées une fois et gardées dans le dossier de la base
  (`PersonalDepth_datum.sqlite`) : zéro des cartes (ZH du Shom par BathyElli
  v2.1 en France, plus basse mer astronomique FES2022 ailleurs), LAT
  (FES2022b, 19 ans), ellipsoïde WGS84 (BathyElli NM en France, surface
  moyenne océanique CNES_CLS 2025 ailleurs).
  - Import : nouvelles références *niveau moyen* (GEBCO), *LAT* (EMODnet),
    *hauteurs ellipsoïdales* partout, *non rattachée* (lacs, retenues :
    jamais converties).
  - Affichage (onglet *Base*, *Référence verticale*) : profondeurs au zéro
    des cartes local (par défaut : mêmes valeurs que les cartes), au LAT, au
    niveau moyen ou à l'ellipsoïde ; le curseur indique la référence. Avec la
    marée : hauteur d'eau réelle.
  - *Mettre à jour les surfaces* recalcule les surfaces après l'ajout ou le
    changement d'un fichier de référence et corrige les sources concernées ;
    sans fichiers de référence, le zéro des cartes est « non défini » (écart
    nul) et les valeurs s'affichent telles qu'importées.
  - **Bases créées par les versions antérieures** (profondeurs au zéro des
    cartes) : migration proposée à l'ouverture, après copie des fichiers
    `.pdb` dans `backup_before_MSL` ; l'affichage au zéro des cartes est
    inchangé. L'import est bloqué tant que la base n'est pas migrée. Une base
    migrée ne doit plus être ouverte avec une version antérieure.
  - Nouvel outil `tools/pdgrid_convert.py` : convertit la surface moyenne
    océanique d'AVISO (`mss_cnes_cls_2025.nc`, 1,7 Go) en un fichier `.pdgrid`
    compact (124 Mo), lu par tuiles (voir `docs/external-data.md`).
  - Les bornes de *Nettoyer* sont comparées au zéro des cartes local.
- **Trait de côte** : les surfaces interpolées ne couvrent plus les îles ni la
  côte. Les polygones de terre des fonds de carte d'OpenCPN sont lus
  directement, OSMSHP (OpenStreetMap, `basemap_*.shp`, conseillé) ou GSHHG
  (`poly-*-1.dat`), dans la meilleure qualité présente (onglet *Base*, *Trait
  de côte*). Les pixels interpolés sur la terre sont retirés à l'import ;
  *Appliquer aux sources* le fait pour les sources déjà importées. Les sondes
  mesurées sont toujours gardées. Suggéré par ian5142.
- **Fenêtre d'import réorganisée** : fichiers et réglages courants toujours
  visibles ; coordonnées, référence verticale, hauteurs d'eau observées et
  options avancées (décalage, NODATA, bornes de Z, cache)
  dans des sections repliables dont le titre résume le réglage ; lignes
  inutiles masquées. Plus de défilement sur un écran courant. Suggestion de
  Baikal. La *Résolution imposée* est placée avec les réglages d'interpolation.
- *Type de levé* et *Nature* réunis en une seule liste *Type de données*
  (grille, monofaisceau, nuage dense — multifaisceau et lidar, traités de la
  même façon —, sondes de carte, plomb, autre nuage de points).
- Format texte personnalisé : position de la première sonde écrite en
  clair, avec un avertissement si la latitude est polaire (colonnes latitude
  / longitude sans doute inversées, comme dans les exports Garmin
  Quickdraw).
- Corrigé : OpenCPN plantait sous Windows quand une colonne date contenait
  des dates antérieures à 1970 (ex. dates des contributeurs NONNA-10 comme
  19451231), dès que l'aperçu affichait la date ; la date du levé est
  maintenant aussi tirée de ces fichiers. Signalé par ian5142.
- Corrigé : augmenter la distance max sur un nuage dense rendait la surface
  stockée plus grossière (pixel = espacement des sondes au lieu du pas fin de
  l'interpolation), d'où un aspect en blocs. Signalé par ian5142.
- Intégration continue : le paquet Windows (OpenCPN 32 bits) est désormais
  compilé et testé par les Actions GitHub comme les autres, et joint à la
  release ; les tests tournent aussi sur Raspberry Pi armhf (version allégée
  sous émulation) ; un blocage fait échouer le test au bout de 20 minutes.
  Nouveau test de la triangulation : deux cas réels qui bloquaient
  l'ancienne version, et 20 000 grilles aléatoires dont une partie vérifiée
  pour la propriété de Delaunay exacte.

### 0.1.0-beta.9 (2026-11-12)

- **Interpolation simplifiée** : la surface entre les sondes est calculée
  une seule fois, au pas des sondes, et s'affiche à l'identique à toutes les
  échelles. Avant, les levés en lignes étaient interpolés sur une grille plus
  grossière puis recombinés à chaque zoom : surface qui changeait avec le
  zoom, stries le long des lignes, grands pavés en bordure, et nouveaux trous
  en augmentant la distance max (130 → 150 m). Les levés en lignes importés
  avec une version précédente sont à réimporter.
- Corrigé : la triangulation pouvait tourner sans fin (défaut du portage C++
  de la bibliothèque delaunator, parcours de l'enveloppe), figeant l'import ;
  le bouton *Arrêter* restait alors sans effet et il fallait tuer OpenCPN.
  Vu sur des données Garmin Quickdraw et des levés en lignes.
- Voisin naturel : plus de coupure droite au bord des tuiles (marge de sondes
  plus large autour de chaque tuile, grille de travail calée sur les tuiles).
- Distance max automatique des levés en lignes : couvre les grands écarts
  entre lignes (95 % d'entre eux), pas seulement l'écart habituel.
- IDW prend les sondes les plus proches dans chaque quart autour du point :
  plus de marches entre deux lignes.
  Signalements et données de test de Baikal.
- Fenêtre principale en **onglets** (Base, Marée, Palette, Isobathes et
  sondes, Affichage) ; le bouton *Courbe de marée* ne passe plus sous le
  texte de la marée.
- Guides illustrés de captures d'écran et d'animations.
- **Fichiers de traduction** : l'interface russe vient maintenant de
  `data/lang/PersonalDepth_ru.po` (gettext, anglais → russe, texte français en
  commentaire), modifiable sans recompiler ; une copie corrigée dans le
  dossier utilisateur du plugin (sous-dossier `lang`) l'emporte et survit aux
  mises à jour. Toute autre langue fonctionne de même avec un fichier
  `PersonalDepth_<code>.po`. Les entrées dont les `%d`, `%s`… diffèrent de
  l'anglais sont ignorées.
- Option *Contour blanc des valeurs* retirée : les valeurs des isobathes sont
  toujours en chiffres pleins, à la couleur des lignes.

### 0.1.0-beta.8 (2026-11-10)

- Corrigé : les sondes et les couleurs de la base étaient décalées vers le
  nord ou le sud de leur vraie position, jusqu'à une demi-cellule (visible le
  long d'une route de sonde, surtout avec de grandes cellules). Les lignes de
  la vue sont maintenant calées sur les cellules de la base. Signalé par
  Rasbats (issue #3).
- Corrigé : OpenCPN plantait à la mise à jour ou à la désinstallation du
  plugin (fenêtres supprimées après le déchargement du plugin). La correction
  est dans le code d'arrêt du plugin : elle vaut à partir de la mise à jour
  suivante ; passer de la beta.7 à la beta.8 peut encore planter une fois
  (relancer OpenCPN : la nouvelle version est installée).
- Les levés monofaisceaux en lignes très denses (sondes à quelques décimètres
  le long de la route) sont de nouveau reconnus comme levés en lignes :
  l'écart entre lignes est mesuré sur un échantillon éclairci. Avant, D ne
  faisait que quelques mètres : rien n'était interpolé entre les lignes, et
  l'import était lent avec une base énorme (levé simulé de 10 millions de
  sondes : 23 s et 50 Mo au lieu de 4 min et 490 Mo). Les levés en lignes
  sont stockés au plus fin à 1/100 de l'écart entre lignes.
- **Distance max** d'interpolation réglable à la main dans la fenêtre
  d'import. L'analyse de chaque levé (nature, espacement, D utilisée, cases
  interpolées) s'affiche dans *Gestion des données*.
- Coordonnées en **degrés-minutes-secondes avec symboles et lettre
  d'hémisphère** (`54° 00' 28.44" N`) lues sans gabarit, et reconnues par la
  détection automatique (colonne N/S → Y, colonne E/W → X).
- **Hauteurs d'eau pour des sondes sans heure** : la hauteur du jour du levé
  (date du levé, ou date AAAAMMJJ dans le nom du fichier) est appliquée à
  tout le fichier.
- Option pour dessiner les valeurs des isobathes **sans contour blanc**.
  Suggestions et signalements de Baikal.
- Interface en **russe**, choisie comme le français et l'anglais d'après la
  langue d'OpenCPN.
- Textes sur la carte (bandeau, lecture au curseur, sondes) dessinés en
  Unicode complet en OpenGL : accents, noms de fichiers en cyrillique (avant :
  « ????? »).
- **Dossier de palettes unique** : les palettes d'origine y sont écrites en
  `.cpt` et se modifient ou se suppriment comme celles de l'utilisateur ;
  *Restaurer les palettes d'origine* les réécrit. Seule *ENC OpenCPN (S-52)*
  reste à part.
- **Méthodes d'interpolation** : TIN (linéaire), voisin naturel (Sibson
  discret) ou IDW (inverse de la distance), choisies à l'import. La zone
  remplie est la même pour toutes (limitée par D) ; seules les valeurs
  changent. Par défaut : voisin naturel pour un levé en lignes, TIN sinon.
- Import des gros fichiers plus rapide : sondes triées par tuile avant d'être
  rangées, et tuiles sorties de la mémoire écrites par groupes (levé simulé de
  10 millions de sondes : 21 s → 16 s, résultat identique).

### 0.1.0-beta.7 (2026-11-09)

- **Hauteurs d'eau observées** à l'import : chaque sonde horodatée est
  corrigée de la hauteur d'une échelle ou d'un marégraphe à son heure
  (fichiers texte `date heure, hauteur`, un fichier ou un dossier), avec la
  même fenêtre de format que les sondes (colonnes, unité m / ft, convention,
  fuseau horaire) et une fenêtre de courbe.
- **Fuseau horaire** des dates dans le format texte personnalisé (sondes et
  hauteurs d'eau), ramenées en UTC.
- **Bandeau** : déplaçable à la souris n'importe où sur la carte ; position
  verrouillable ; **horizontal ou vertical** par un bouton sur le bandeau (le
  bandeau vertical montre les seuils intermédiaires).
- **Mes palettes** : palettes enregistrées en fichiers `.cpt` dans un dossier
  de palettes, proposées dans la liste des préréglages et dans le menu du
  bandeau (y compris les palettes GMT qui y sont copiées) ; les `.cpt` écrits
  par PersonalDepth gardent le mode et la zone dangereuse.
- **Surface couverte** des sources sélectionnées dans *Gestion des données*.
- **Grille ou nuage** reconnu à l'import : les grilles régulières (même en
  coordonnées projetées avec un bruit d'arrondi, ou écrites en degrés)
  gardent leur maille ; les sondes éparses, profils et sondes de carte sont
  analysés (espacement entre voisins, écart entre profils). La nature peut
  être forcée et un **type de levé** indiqué en termes simples (sondeur
  monofaisceau, multifaisceau, lidar, sondes de carte, plomb).
- **Interpolation à l'import** des nuages (profils, sondes éparses) :
  triangulation (TIN) des sondes, limitée à une distance maximale déduite du
  levé (les trous plus larges restent vides). Les cellules mesurées
  l'emportent toujours sur les interpolées, quelle que soit la source.
  Panneau *Affichage* : afficher ou masquer les zones interpolées, les
  montrer plus claires ou non. Les sondes ne sont jamais prises dans les
  cellules interpolées ; le curseur indique « (interpolé) ».
- **Très gros fichiers texte** (plus de 200 Mo, dizaines de millions de
  sondes) lus et importés par blocs : la mémoire reste vers 300 Mo au lieu de
  croître avec le fichier (corrige « Mémoire insuffisante » avec la version
  Windows 32 bits).
- **Marée sur le bandeau** réduite à la hauteur et à une date et heure
  courtes (`04/11/26 12:32` en français, `04 Nov 26 12:32` en anglais), dans
  le bandeau quelle que soit son orientation.
- Corrigé : après le choix d'une palette depuis le bandeau, la carte suivait
  la souris comme si le bouton restait enfoncé (Windows).
- Les bases écrites par cette version (zones interpolées) demandent la
  beta.7 ou plus récente ; les bases des versions précédentes sont lues comme
  avant (réimporter un levé pour obtenir son interpolation).

### 0.1.0-beta.6 (2026-11-06)

- **Bandeau de palette sur la carte** à la place de la légende : profondeur
  minimale, bouton **A** / **M** (palette automatique ou manuelle),
  profondeur maximale, rampe de couleurs avec la profondeur de sécurité
  repérée, et une roue qui ouvre le panneau. En automatique, un bouton
  **Vue** / **Tout** choisit entre la zone affichée et toutes les données.
  Clic sur une profondeur : saisie d'une borne de la palette ; clic sur les
  couleurs : choix d'un préréglage. Placé en bas au centre (ou en haut au
  centre, en bas à gauche), à l'écart de l'échelle et du défilement de bord
  d'OpenCPN. Lecture au curseur et bandeau s'activent séparément.
- **Format texte personnalisé** à l'import (*Colonnes › Format
  personnalisé*, *Format…*) : lignes d'entête, séparateur, séparateur
  décimal, choix des colonnes X, Y, Z, date et heure, aperçu en couleur,
  détection automatique, formats enregistrés en fichiers `.pdfmt`. Gabarits
  facultatifs de date / heure (`yyyy/M/d h:m:s.s`, `MMM d, y`…) et de
  coordonnées en degrés-minutes-secondes (`D M S.S X`, `DDMM.MX`), avec une
  fenêtre d'aide. La date du levé est prise dans la colonne de date.
- **Chemins de fichiers avec tous caractères** (cyrillique, accents…) sous
  Windows.
- **NAD83 State Plane** : toutes les zones des États-Unis (mètres, pieds US,
  pieds) dans la liste et par code EPSG ; fichiers `.prj` ESRI State Plane
  reconnus.
- Système de coordonnées **automatique** : fichier `.prj`, sinon degrés.
- Palette **ENC OpenCPN (S-52)**, avec les isobathes peu profonde / de
  sécurité / profonde d'OpenCPN.

### 0.1.0-beta.5

- **Lignes de sonde** (sondeur monofaisceau, traces GPS) : la résolution de
  stockage est maintenant estimée d'après l'espacement des sondes
  consécutives (quelques mètres) et non plus la surface couverte (souvent
  50 à 100 m). Réimporter les sources (*Modifier…*) pour en profiter.
- **Résolution imposée** à l'import (*Modifier…* pour les sources existantes).
- Fenêtre d'import : barre de défilement sur les petits écrans.
- Anglais : espaces rétablies dans la lecture curseur et les messages,
  tailles de fichiers en KB / MB / GB, ligne Z0 de FES2022 traduite.

### 0.1.0-beta.4

- **Nouvelles plateformes** : paquets pour macOS 11+ (Intel et Apple
  Silicon), Debian 12 / 13 et Ubuntu 24.04 (PC 64 bits), Raspberry Pi OS
  64 bits (bookworm, trixie) et 32 bits (bookworm), compilés automatiquement
  par GitHub Actions. Pas encore testés sur de vrais systèmes : retours
  bienvenus.
- macOS : shaders GLSL activés (palette en direct, marée maillée).
- Dossier par défaut des références verticales hors Windows : dossier de
  données privé d'OpenCPN.
- Mode d'emploi illustré (anglais, français) avec les points à vérifier par
  les testeurs, et formulaires GitHub pour signaler un problème ou envoyer un
  retour de test.

### 0.1.0-beta.3

- **Langue** : l'interface est maintenant disponible en anglais en plus du
  français. Elle suit la langue d'OpenCPN (*Options › Utilisateur › Options
  générales › Langue*) : français → français, toute autre langue → anglais. Un
  changement de langue dans OpenCPN reconstruit aussitôt les fenêtres du plugin.
- **Unités** : les fichiers de levé peuvent être importés en mètres ou en pieds
  (la base reste en mètres). Sondes, isobathes, légende, seuils de la palette,
  zone dangereuse et hauteurs de marée suivent les unités d'OpenCPN
  (*Options › Affichage › Unités* : mètres ou pieds ; les brasses sont
  affichées en pieds).
- **Métadonnées des levés** : date du levé imposable à l'import et modifiable
  dans la liste de *Gestion des données*. *Modifier…* change aussi l'unité de Z,
  le système de coordonnées et la référence verticale des sources
  sélectionnées : les fichiers d'origine sont relus avec les nouveaux réglages.
  Les réglages d'import sont désormais enregistrés par source.
- **Courbe de marée** : nouvelle fenêtre *Courbe de marée…* (hauteur en
  fonction du temps) pour chaque point de marée utilisé (station OpenCPN, ou
  jusqu'à 9 points FES2022 répartis sur les données), légende à cocher, bornes
  automatiques (un cycle de marée autour de l'instant choisi) ou saisies,
  marqueur de l'instant (direct ou date choisie).

### 0.1.0-beta.2 / 0.1.0-beta.1

Premières versions de test publiques (Windows, OpenCPN 5.14 32 bits). La beta.2
corrige un plantage d'OpenCPN à l'ouverture du panneau du plugin.
