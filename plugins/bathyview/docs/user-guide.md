# BathyView — User guide

[🇫🇷 Version française](guide-utilisateur.md) · [README](../README.md) · [What's new](../CHANGELOG.md)

> ⚠️ Beta software — **not for navigation**. Always use official charts.

BathyView (provisional name) is the successor of the PersonalDepth plugin. Some screenshots still show the name PersonalDepth.

BathyView displays your own high-resolution bathymetric surveys (XYZ point
clouds, grids, TIN) in OpenCPN, as a coloured and shaded surface with the
exact soundings. The surveys are imported once into a local database; the
palette, the depth thresholds, the safety depth and the shading then change
instantly, without regenerating anything.

> 🧪 **Testers** — boxes like this one list what to check in each section.
> Everything works, or something is wrong? [Tell us](https://github.com/margouilla/OpenBathy/issues/new)
> — see [§11](#11-reporting-a-problem) for what to include.

**Contents**
1. [Installation](#1-installation)
2. [First try in 5 minutes (sample data)](#2-first-try-in-5-minutes-sample-data)
3. [The main panel](#3-the-main-panel)
4. [Importing a survey](#4-importing-a-survey)
5. [Data management](#5-data-management)
6. [Palette and depth thresholds](#6-palette-and-depth-thresholds)
7. [Depth contours, soundings and display](#7-depth-contours-soundings-and-display)
8. [Tide](#8-tide)
9. [Seabed imagery](#9-seabed-imagery)
10. [Units and language](#10-units-and-language)
11. [Reporting a problem](#11-reporting-a-problem)
12. [FAQ and known limitations](#12-faq-and-known-limitations)

---

## 1. Installation

You need **OpenCPN 5.14 or newer**, with OpenGL enabled (*Options › Display ›
Advanced › Use accelerated graphics (OpenGL)*).

1. Get the file for your system. BathyView has no public release yet: use the file or the link you received, or a file from
   the [automatic builds](https://github.com/margouilla/OpenBathy/actions/workflows/build.yml?query=branch%3Amain+is%3Asuccess) (GitHub account needed): open
   the most recent one, then *Artifacts*, `bathyview-…`. GitHub adds a `.zip` around it: unzip it once, but do not unpack the
   `.tar.gz` file inside.

   | System | File `BathyView-<version>_…` |
   |---|---|
   | Windows, OpenCPN 5.14 (32-bit) | `msvc-wx32-10.tar.gz` |
   | Windows, OpenCPN 5.15 and later (64-bit) | `msvc-64-10.tar.gz` |
   | macOS 11 or newer, Intel and Apple Silicon | `darwin-wx32-10-universal.tar.gz` |
   | Ubuntu 24.04 (OpenCPN PPA) — 64-bit PC | `ubuntu-x86_64-24.04-x86_64.tar.gz` |
   | Ubuntu 24.04 (OpenCPN PPA) — ARM 64-bit | `ubuntu-arm64-24.04-arm64.tar.gz` |
   | Ubuntu 26.04 (OpenCPN PPA) — 64-bit PC | `ubuntu-x86_64-26.04-x86_64.tar.gz` |
   | Ubuntu 26.04 (OpenCPN PPA) — ARM 64-bit | `ubuntu-arm64-26.04-arm64.tar.gz` |
   | OpenCPN Flatpak (Flathub) — 64-bit PC | `flatpak-x86_64-25.08-x86_64.tar.gz` |
   | OpenCPN Flatpak (Flathub) — ARM 64-bit | `flatpak-aarch64-25.08-aarch64.tar.gz` |
   | Debian 12 — 64-bit PC | `debian-x86_64-12-x86_64.tar.gz` |
   | Debian 13 (OpenCPN from trixie-backports) — 64-bit PC | `debian-x86_64-13-x86_64.tar.gz` |
   | Raspberry Pi OS 64-bit bookworm, Debian 12 ARM 64-bit | `debian-arm64-12-arm64.tar.gz` |
   | Raspberry Pi OS 64-bit trixie, Debian 13 ARM 64-bit | `debian-arm64-13-arm64.tar.gz` |
   | Raspberry Pi OS 32-bit bookworm, Debian 12 armhf | `debian-armhf-12-armhf.tar.gz` |
   | Debian 13 armhf (OpenCPN from trixie-backports) | `debian-armhf-13-armhf.tar.gz` |

   Of the Ubuntu, Flatpak and Debian 13 armhf packages, only the 64-bit PC ones for Flatpak and Ubuntu 26.04 were tried in
   OpenCPN (loading and OpenGL drawing, software rendering).

   The 64-bit Windows package was tried in OpenCPN 5.15 (development) on one PC
   (Windows Sandbox, Intel graphics): import of the package and of an XYZ file, display, closing and restarting.
   OpenCPN 5.14 (32-bit) and 5.15 (64-bit) for Windows each accept only their own package. Installed side by side for the same
   Windows user, they share their settings (`C:\ProgramData\opencpn`) and their imported plugins
   (`%LOCALAPPDATA%\opencpn\plugins`): only one of the two BathyView packages can be there at a time, and starting the other
   OpenCPN may block the plugins of the first one until they are imported again. This was read in OpenCPN's source code, not
   tried. Safest: only one of the two OpenCPN per computer.
2. In OpenCPN: *Options › Plugins › Import plugin…*, select the file.
3. Tick **Enable** next to BathyView, then *OK*.
4. Click the BathyView icon in the toolbar: the main panel opens. The
   panel also opens from the chart's right-click menu (*BathyView…*); the
   icon can instead show / hide the whole plugin (*Display* tab, *Banner and
   cursor* box, *Icon*).

![Plugin enabled in OpenCPN's plugin manager](images/en/01-plugin-manager.png)

> 🧪 **Testers — check:**
> - the import is accepted (no "incompatible plugin" message);
> - the toolbar icon appears and opens the panel without crash;
> - your system, OpenCPN version and file name, to put in your test report.

## 2. First try in 5 minutes (sample data)

Ready-made database files for the Iroise Sea (Litto3D® Finistère 2014, 1 m
resolution, shown at chart datum) let you see the rendering without importing
anything. They were made for PersonalDepth and BathyView reads them as they are.

1. Download the `.pdb` files **and `PersonalDepth_datum.sqlite`** of the
   [data-litto3d-finistere-samples](https://github.com/margouilla/PersonalDepth_pi/releases/tag/data-litto3d-finistere-samples)
   release and put them **in one empty folder** (e.g. `Documents/BathyView/base`).
2. In the BathyView panel, *Data* tab, *Database folder* box: click **…** and
   choose this folder. The `.pdb` files appear in the list.
3. Select the files and click **Centre**: the chart moves to the Iroise Sea.
4. Zoom in: the colour surface appears, then the exact soundings at large
   scales.

![Sample data rendered in OpenCPN](images/en/02-sample-rendering.png)

> 🧪 **Testers — check:**
> - the coloured, shaded surface is displayed (not a uniform colour);
> - panning and zooming stay fluid; soundings appear at large scale;
> - moving the cursor over the data shows the depth next to the cursor
>   (and in the panel, *Cursor: …*).

### The palette banner

At the bottom of the chart, a banner shows the colour palette:

```
 -10       [A][View]       80 m   ⚙
 ▇▇▇▇▇▇▇▇▇▇▇▇▇▇|▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇
```

| Click on | Effect |
|---|---|
| **A** / **M** | Automatic palette (thresholds computed from the depths) or manual palette |
| **View** / **All** (automatic only) | Thresholds computed from the displayed area or from all the data |
| Minimum or maximum depth | Type a palette bound. Automatic: imposed bound (empty = computed); manual: thresholds stretched over the new range |
| Colour bar | Choose a colour preset |
| Small colour bar (next to ⚙) | Switch the banner between **horizontal** and **vertical**; the vertical banner also shows the intermediate thresholds |
| ⚙ | Open the main panel |
| Rings (next to the small colour bar) | Contours and soundings menu: *Depth contours* (show), *Palette thresholds* or *Interval* (round values, *Other interval…*), *Soundings* (show), *Contour and sounding settings…* (*Display* tab) |

The rings appear as soon as depths are loaded (bright when contours or
soundings are shown). With the depth colours hidden, they stay alone with
the orientation and gear icons (below the imagery, if any). The major
contour, decimals and text size are set in the *Display* tab. The mark on the colour
bar is the safety depth. **Drag the banner** with the
mouse to put it anywhere on the chart (the position is kept). In *Display*
you can hide it, choose a fixed position (bottom centre, top centre, bottom
left, free) and **lock its position**.

<img src="images/en/11-banner_horizontal.png" alt="Horizontal banner" height="50"> <img src="images/en/11-banner_vertical.png" alt="Vertical banner" height="220">

![Banner: minimum bound, A / M, View / All, contours and soundings menu, presets](images/gif/g1-banner.gif)

> 🧪 **Testers — check:** every click on the banner works (including the
> contours / soundings rings menu), the chart does not move when clicking on or
> dragging the banner, and the locked banner cannot be dragged.

## 3. The main panel

The panel is divided into three tabs:

| Tab | Content |
|---|---|
| **Data** | At the top: database folder (bathymetry `.pdb` and imagery `.pdi`), *Stop* and status line of the running operation. On the left: list of `.pdb` files (tick to show or hide), **Data management (import)…**, *All* / *None*, *Centre*, then *Coastline* (§ 5). On the right: imported images, *Import…* and imagery import settings (§ 9), then *Vertical reference surfaces* (§ 5) |
| **Tide** | Tide source and moment, information line, **Tide curve…** (§ 8) |
| **Live** | Live data from HydroBridge, live soundings, "Live" source of the session (§ 9a) |
| **Display** | Every appearance setting, without scrolling: at the top, layers shown and vertical reference of the depths (§ 5); on the left, palette and thresholds (§ 6), contours and soundings (§ 7); on the right, relief and smoothing, imagery (§ 9), banner and cursor (§ 7). |

The *Cursor: …* line (depth under the cursor) stays visible below the tabs,
whatever the open tab. The last open tab is remembered.

![Data tab](images/en/03-tab-database.png)

When opened, the panel takes the size that fits every tab without scrolling
(within the screen).

Every change is applied immediately on the chart. The panel can stay open
while you use OpenCPN; closing it keeps the display.

The database is split into **`.pdb` files**, one per geographic cell
(0.25° × 0.25° by default). Unticking a file hides its area, which is handy to
compare with the official chart.

> 🧪 **Testers — check:** ticking / unticking a `.pdb` file hides / shows its
> area; *Stop* interrupts a running operation.

## 4. Importing a survey

*Data* tab › **Data management (import)…** › **Import…**

![Import window](images/en/04-import.png)

The window always shows the files and the everyday settings; less frequent
settings are in **collapsible sections** whose title sums up the current
setting (e.g. *▸ Coordinates: World — WGS84 — longitude / latitude*). Click a
title to open the section. Rows that do not apply to the chosen setting (UTM
zone, vertical reference files…) are hidden.

**Files** — *Add files…* or *Add a folder…* (all bathymetry files of the
folder and its sub-folders). Supported: XYZ text (`.xyz .txt .csv .dat`, any
separator, headers skipped), ESRI ASCII grids (`.asc`), LandXML TIN
(`.xml`), GPX echo sounder tracks (`.gpx`) and Lowrance / Simrad / B&G sonar
logs (`.sl2 .sl3`), GeoTIFF grids (`.tif .tiff`, built-in reader: the
coordinate system is read from the file); BAG on builds with GDAL.

**3D soundings (StructureScan 3D)** — if a `.sl3` file in the list contains the
unit's 3D soundings, the box *3D swath soundings (approximate)* appears under
the files. Unticked: one line of soundings under the boat, as for the other
logs. Ticked: all the soundings on both sides of the boat. **These values are
approximate**: in the logs tested, the seabed appears too shallow towards the
edges. *Angle kept* limits the swath (45° by default, twice as wide as the
depth). *Mounting angle* levels a flat seabed that appears to slope from one
side to the other. *Swap port and starboard* is for a transducer mounted
backwards. The soundings are matched at the centre to the sounder depth; this
shift is written in the source information, in *Data management*. Only version
1 `.sl3` files are read.

**Echo sounder tracks** — GPX: track, route and waypoints carrying a depth
(Garmin `gpxx:Depth` extension, `gpxtpx:depth`…, in metres) and their time.
SL2 / SL3: only the depth under the transducer of each ping is read (the
sonar image is skipped), on the primary channel (else DownScan, else
secondary); pings at the same GPS fix are reduced to their median.
Coordinates are always WGS84 and depths metres (column, Z direction and Z
unit settings are ignored). The **Z offset** adds the transducer depth;
**observed water levels** correct each sounding at its time. For a lake,
choose the *not tied* vertical reference.

**Transducer / GPS offset of tracks** (*Advanced* section). Logs record the
position of the GPS antenna (often in the display at the helm), not of the
transducer (often on the transom), and the files never say whether this is
corrected. On a slope, a sounding is then shifted along the track: the two
directions of a survey disagree, which gives steps between lines and jagged
contours. *Tracks: estimate transducer / GPS offset* works it out on lines
run in opposite directions: first on the depths (a slope that varies along
the lines is needed: basin, shoal, drop-off; on a uniform slope the offset
cannot be told apart from a water level change), otherwise on the side-scan
of the log. The value found on the depths also includes the lag of the
sounder's depth reading (smoothing), which shifts soundings in the same way.
With the box ticked, the *forward* and *starboard* fields are greyed out and
show the offset obtained at the last import (the source's own when editing
its settings). With the box unticked, enter the offset measured on the boat
(*forward*, negative when the transducer is aft; *starboard*); these entered
values also apply when the estimate fails. The offset used is shown in the
source analysis (*Data management*).

**Everyday settings** (always shown)

| Setting | Meaning |
|---|---|
| Columns | `X Y Z` (lon lat z / East North z), `Y X Z`, or **Custom format** (see below) |
| Z values | Direction: *Automatic*, *Depths positive down*, or *Heights* (bottom negative, e.g. Litto3D); unit: metres or feet (the database always stores metres) |
| Data type | *Automatic*, **grid** (regular step, already processed: never interpolated), *single-beam echosounder* (tracks, profiles), *dense cloud* (multibeam, lidar), *chart soundings*, *lead-line soundings*, *point cloud (other)*. Forces the result of the survey analysis and sets the maximum interpolation distance (see below) |
| Interpolate between soundings | Point clouds only: surface computed between the soundings at import, with the method chosen next to it: *automatic method* (natural neighbour for a line survey, otherwise TIN), *TIN (linear)*, *natural neighbour (Sibson)* or *IDW (inverse distance)* (see below). *Max distance*: sets D by hand, in metres |
| Fixed resolution | Horizontal step of the database for this survey (soundings and interpolated surface). Unticked: given by the survey analysis, usually the best choice. A resolution coarser than the sounding spacing merges several soundings per pixel and gives a blocky look |

**Collapsible sections**

| Section | Content |
|---|---|
| Coordinates | Coordinate system of X, Y (catalogue, UTM zone, EPSG code or PROJ string), neighbouring `.prj` file taking priority (see below) |
| Vertical reference | Datum of the file's Z values: chart datum, mean sea level, LAT, ellipsoid, IGN69… (see below) |
| Observed water levels | Corrects each time-stamped sounding with the water level of a gauge at its time (see below); opens by itself when the correction is on |
| Advanced | *Offset* (constant added to the depths, in the Z unit); *NODATA* (values to ignore, e.g. `-9999 9999`, in addition to the grid header NODATA); *Z bounds* (keep only depths between Z1 and Z2, e.g. −200 to 200 m removes fill values); *Binary cache* (`.pdpc` next to the source for a faster re-import) |

At the bottom: *Fixed survey date* and *Class*.

**Grid or point cloud** — each file is analysed at import (the result is
shown in *Data management*, line *Analysis*, with the distance D used and
the number of interpolated pixels):
- a **grid** (regular nodes, already processed: Litto3D, NONNA, EMODnet,
  `.asc`…) is recognised even in projected coordinates with rounding noise or
  written in degrees; it is stored at its own step, **without
  interpolation**;
- a **point cloud** (sounding lines, scattered soundings, chart soundings,
  multibeam or lidar points) has no defined step: the analysis measures the
  spacing between neighbours and, for a **line survey**, the gap between the
  lines.

**Interpolation** — for a point cloud, a surface is triangulated (TIN)
between the soundings, filling the pixels without a sounding, but **never
across a gap wider than the maximum distance D**: for a line survey, D covers
the large gaps between lines (1.25 × the gap exceeded by only 5 % of the
intervals between lines); otherwise twice the sounding spacing (three times
for multibeam and lidar; for chart soundings and lead line, at least the
usual large gaps between soundings, capped at 1,000 m / 500 m). Interpolated
pixels are marked as such in the database: a **measured** pixel always wins,
whatever the source and the priority rule; the *Display* panel can hide or
lighten them (§ 7); soundings are never taken from them and the cursor shows
*(interpolated)*. Set *Data type* to the real kind of survey if the
automatic result is not right (e.g. old lead-line survey), or set *Max
distance*: a larger value fills more gaps, never fewer.

The surface is computed once, at the sounding step (at most D / 128), and is
drawn **the same at every scale**: no hole or streak that appears or
disappears when zooming.

**Interpolation method** — the filled area is the same for all methods (the
triangles with no side longer than D); only the values change:
- **TIN (linear)**: a plane in each triangle. The fastest; between parallel
  lines, the long thin triangles can leave streaks along the lines.
- **Natural neighbour (Sibson)**: a weighted mix of the surrounding soundings
  (discrete Sibson method), smoother, without triangle edges.
- **IDW (inverse distance)**: mean of the 3 nearest soundings in each quarter
  around the point (12 at most) within D,
  weighted by the inverse square distance; smooth, but forms "dimples" around
  isolated or outlying soundings.

The *automatic method* takes the natural neighbour for a line survey (no
triangle streaks between the lines) and TIN otherwise. The method used is
shown with the analysis in *Data management*. To change
it, re-import the survey.

<img src="images/en/14-interpolation_LignesSeules.png" alt="Line survey without interpolation" width="49%"> <img src="images/en/14-interpolation_LignesInterpoles.png" alt="Same survey interpolated" width="49%">

*Lake Okeechobee (NOAA): lines only, then interpolated between the lines.*

> 🧪 **Testers — check:** a single-beam survey in lines gives a continuous
> surface between the lines but not across wide gaps; a grid file is not
> interpolated (the analysis says "grid"); import time and database size.

**Custom format** (*Columns* › *Custom format*, button **Format…**) — for
text files that are not plain X Y Z: GNSS / RTK exports, sounder logs, CSV
with headers… The window opens by itself each time text point files are
added (files or folder), with a preview of the first added file, and shows the first lines of the file in colour:

- *Header lines to skip*, *Column separator* (automatic, spaces, comma,
  semicolon, tab), *Decimal mark* (period or comma);
- the column holding **X** (longitude / East), **Y** (latitude / North),
  **Z** (depth), and optionally the **date** (or date and time) and the
  **time**. Below the preview, the position of the first sounding is written
  out (e.g. *53.7532° N, 81.3522° E*): when latitude and longitude are both
  below 90° (common, e.g. a Garmin Quickdraw export in "latitude, longitude"),
  the order cannot be guessed; check this position, and a warning flags a
  polar latitude that betrays swapped columns; *Date order* for dates like 03/04/2021; under the date, the
  **time zone** of the file (fixed offset from UTC, e.g. UTC+08:00, no
  daylight saving change; dates are converted to UTC);
- optional **patterns** under the columns, as in hydrographic software:
  date / time with `y M d h m s z AP` (e.g. `yyyy/M/d`, `d/M/y h:m:s.s`,
  `MMM d, y`, `yyyyMMddhhmmss`), X and Y coordinates (each its own pattern)
  in degrees / minutes / seconds with `D M S X` (e.g. `D M S.S X`, `DDMM.MX`
  for NMEA). Empty = automatic recognition: decimal number, or degrees-
  minutes-seconds with symbols and hemisphere letter (`54° 00' 28.44" N`,
  the N/S column going to Y and the E/W column to X). *Format help…*
  lists the fields and examples;
- under **Z**: the direction of the values (depths positive down, heights
  positive up, or automatic) and their unit (metres or feet) — the same
  settings as in the import window;
- *Automatic detection* guesses everything from the file (column names of the
  header such as `latitude`, `lon`, `depth` are recognised); red cells are
  values that cannot be read for their role;
- *Save format… / Load format…* keep a format in a `.pdfmt` file for the
  next surveys of the same kind.

When a date column is set, the **survey date** of the source is the first
date of the file (unless a fixed survey date is given).

**Observed water levels** — for a survey whose soundings are measured from
the water surface (single-beam sounder on a lake, a river…), each sounding
can be corrected with the water level read on a staff gauge or a tide gauge
at the time of the sounding. The water level files are text files with one
level per line, in the Z unit:

```
[TIME],[DEPTH]
2026-11-01 05:00:00,0.35
2026-11-01 06:00:00,0.41
```

(a date alone, `2026-11-01,0.35`, is fine for daily values). Choose a
**file** or a **folder**: all the `.txt`, `.csv`, `.dat` files of the
folder form a single series (one gauge, successive periods). The **Format…**
window (the same as for soundings) opens on the first file: header lines,
separator, date / time / level columns and patterns, **unit** of the levels
(metres or feet), **time zone**, and the convention. The level at
the time of each sounding is interpolated between the two levels around it;
outside the series, the end value is kept for one time step (1 hour to
1 day), further away the sounding is discarded and counted in the import
summary. By default **depth = sounding − level** (level above the datum);
*depth = sounding + level* is the other convention. **Curve…** shows the
water level series in UTC (mouse wheel to zoom on time, double-click for the
whole period).

**Tide gauge…** — the water levels of an online tide gauge are downloaded
without leaving the import; in France, those of the Shom tide gauges (REFMAR
network, Open Licence). Choose the
gauge (sorted by distance from the chart centre, search box) and the period
of the soundings (dates inclusive, UTC), then **Download**. The files (one per
month) are saved in `REFMAR` inside the reference folder and the path is set
automatically: levels in metres above chart datum, *depth = sounding −
level*, best source of each day (validated 10-min, otherwise raw). REFMAR
files downloaded by hand from data.shom.fr are also recognised as they are.
See [external-data.md](external-data.md#6-observed-water-levels-of-online-tide-gauges-refmar-noaa).

The soundings should carry their date and time: use the **custom format**
with a date column (and time). Soundings and levels are compared in UTC: set
the **time zone** of each format to the one of its file. **Soundings without
a time** (simple `lon lat depth` file): the level of the **survey day** is
applied to the whole file, taken at noon in the time zone of the water levels;
the day comes from *Survey date* or, failing that, from a date `YYYYMMDD` in
the file name.

![Water-level file format](images/en/12-water-level-format.png)

![Observed water-level curve](images/en/13-water-level-curve.png)

> 🧪 **Testers — check:** a survey with water levels gives the expected
> corrected depths; the curve matches your gauge.

![Custom text format](images/en/10-text-format.png)

**Coordinate system (X, Y)** — choose from the list: *Automatic* (the `.prj`
file next to the data, otherwise longitude / latitude in degrees), WGS84, UTM,
Lambert-93, CC42–CC50, many national systems, **NAD83 State Plane** (all US
zones, in metres, US survey feet or feet — e.g. for USACE surveys), or
*Other* with an EPSG code / PROJ string. *Use the neighbouring .prj file*
takes priority when the file has one (ESRI State Plane `.prj` files are
recognised; without a known EPSG code, the projection is read from the
`.prj` itself: Mercator, transverse Mercator — including Gauss-Krüger —,
Lambert conformal conic, stereographic, with their ellipsoid). Projected coordinates (UTM, Mercator…) cannot be identified
from the numbers alone: without a `.prj` file, choose the system.

**Vertical reference of Z** — state which datum the depths of the file refer
to. The database then stores them below **mean sea level** (see
[Vertical datum of the database](#vertical-datum-of-the-database)):

| Choice | For | Files needed |
|---|---|---|
| *Local chart datum* | Charts, Shom surveys, echo sounder corrected for the tide (ZH in France, Chart Datum elsewhere) | None (BathyElli in France, FES2022 elsewhere, to link it to mean sea level) |
| *Mean sea level (MSL)* | GEBCO, ocean models | None |
| *Lowest astronomical tide (LAT)* | EMODnet | FES2022 atlas (*Tide* tab) |
| *Ellipsoidal heights* | GNSS / RTK / PPK survey without geoid | BathyElli NM in France, otherwise the MSS (`.pdgrid`) |
| *IGN69 / IGN78C → CD* | French land heights (e.g. Litto3D) | BathyElli + RAF20 / RAC23 folder |
| *Other land datum* or *offset grid* | Your own grids | Your files |
| *Not tied* | Lake, reservoir, non-tidal water | None: depths kept as they are |

To get these files: *Data* tab, **External data…** (§ 5); details in
[external-data.md](external-data.md).

**Fixed survey date** — otherwise the date is read from the file name
(`YYYYMMDD`), failing that the file date. It is used by the "most recent"
priority rule. **Class** — free label to group sources (e.g. `LITTO3D`,
`My surveys`); empty = deduced from the file name.

Click **Import**. Progress is shown at the bottom of the window; *Stop*
cancels the file in progress (files already finished stay in the database).
Files already in the database are detected: you can import only the new ones
or re-import everything (replace).

> 🧪 **Testers — check:**
> - import of one of your own files (format, size, coordinate system);
> - import time and memory use for big files (please note the file size and
>   number of soundings);
> - a file in **feet** shows the right depths after import.

## 5. Data management

![Data management window](images/en/05-data-management.png)

The list shows the sources grouped by class, with: survey date, resolution,
number of soundings, rank, Z min / max, vertical reference, coordinate system,
Z unit and import date. The tick box of a source (or a class) includes it or
not in the merge. The bottom pane gives the details of the selection,
including the **covered area** (area of the database cells holding soundings,
in km² and NM²; for several sources, the sum).

| Action | Effect |
|---|---|
| **Priority** | Rule used where surveys overlap: *Best resolution, then most recent* (default), *Shoalest sounding*, *Most recent survey*, *List order (manual rank)*. No averaging: each pixel takes the value of one source |
| ▲ ▼ | Rank order, for the *manual rank* rule |
| **Edit…** (or double-click) | Survey date and class (instant); Z unit, coordinate system, vertical reference (the original files are re-read) |
| **Record…** | Author, licence, instrument, method and sharing agreement of the selected surveys (see below) |
| **Remove** | Removes the sources from the database (original files untouched) |
| **Clean…** | Deletes the soundings outside Z1 – Z2 (e.g. fill values) |
| **Export…** | Writes the selected surveys (one file per survey), or the surface shown on the chart, as a GeoTIFF or XYZ (see below) |
| **Centre** | Centres the chart on the selection |
| **Classify selection** | Gives a class to the selected sources |
| **Re-split…** | Changes the size of the geographic cells of the `.pdb` files (smaller cells = smaller files) |

> 🧪 **Testers — check:** changing the priority rule changes the display
> where two surveys overlap; *Edit…* of the date or class is immediate.

### Survey record

**Record…** notes who made a survey, with what, how, under which licence, and whether its author agrees to it being shared. All fields
are optional; an empty field stays "unknown", BathyView guesses nothing. **Nothing is sent**: it is only a note in the database.
Changing a record recomputes nothing.

| Field | Good to know |
|---|---|
| **Licence** | *Other…* opens a free text, written in the exported files |
| **Instrument** | If HydroBridge or the file format gives it, it is suggested below; **Use** copies it into the field. `.sl2` and `.sl3` logs do not say whether they come from Lowrance, Simrad or B&G |
| **Sharing** | *Not stated* counts as no. The agreement is never deduced from the licence; its date is kept, and it can be withdrawn |

With several surveys selected, only the fields you edit are changed; setting sharing to *Yes* asks for a confirmation.

The record follows the survey when it is imported again, when the files are split again and when a "Live" source is converted.
*Remove* erases the record with the survey. Records are kept in `BathyView_surveys.json`, in the database folder. A `.pdb` file copied
alone carries the licence, instrument, method and agreement, but neither the author nor the note; it does contain the original path
of the imported files.

> 🧪 **Testers — to check:** fill in a record, import the survey again, close and reopen OpenCPN: the record is still there.

### Export a survey as GeoTIFF or XYZ

Select **one** survey, then **Export…**: the file opens in QGIS and other mapping software.

| Setting | Effect |
|---|---|
| **Format** | *GeoTIFF*: image, the most compact. *XYZ*: text, one point per pixel (not the original soundings), much larger: about 350 MB for 10 million points |
| **Coordinates** | XYZ: WGS84 in degrees (longitude, latitude), Web Mercator or UTM in metres. The UTM zone is that of the middle of the survey; it is not offered for a survey that is too wide. GeoTIFF: always Web Mercator |
| **Area** | Whole survey, or the area shown on the chart; always at the resolution of the survey |
| **Vertical reference** | That of the survey (original values, within 1 or 2 mm on small pixels), or another one: the export is then refused if the link is missing in part of the area. A lake only has its own. A survey converted at import (IGN69…) is at chart datum |
| **Values** | Elevations (seabed negative, like GEBCO) or depths positive down; always in metres |
| **Include interpolated pixels** | Unticked: only measured pixels are written. Ticked: a second band (GeoTIFF) or a fourth column (XYZ) marks each pixel (0 measured, 1 interpolated) |

Each pixel holds the shoalest sounding (the mean for a live source), placed at the pixel centre. The GeoTIFF is in Web Mercator
(EPSG:3857), not resampled; QGIS shows pixels larger than on the ground (1.5 times at 48° latitude). The file gives the name and
date of the survey, the direction of the values and the reference, never the path of the original files: in QGIS, *Layer
properties › Information*. The date can be that of the imported file, if nothing else was known.
An XYZ starts with `#` lines giving the same information; their number is written on the first one, for software that asks how many
lines to skip. BathyView skips them by itself; to read back an XYZ in metres, choose at import the coordinate system given in these lines.
The licence, instrument, method and sharing agreement of the *Survey record* are written in it, or `unknown` if not filled in. The author
and the note are written only if **Write the author and the note** is ticked: they may contain personal data. **Before sharing**,
read the reminder at the bottom of the window: it gives the known licence and agreement, and blocks nothing.

To read back into BathyView a file exported as elevations, choose *Heights (positive up)* at import if much of the survey dries: the
automatic direction follows the majority of the values.

> 🧪 **Testers — check:** in QGIS, the survey is in the right place, with the values read at the cursor in BathyView
> (same reference, opposite sign for elevations).

### Export several surveys

With several surveys selected (Shift or Ctrl + click, or a whole class), **Selected surveys** writes one file per survey in the chosen
folder, named after the survey; two surveys with the same name give "name" and "name (2)". The settings apply to all; in UTM, each file
has its own zone. A survey outside the area shown is left out. A survey with no link to the chosen reference is not exported; the others
are, and the reason is given at the end. If the export is stopped, the files already written are kept.

### Export the merged surface

In the same window, **Merged surface (chart)** writes what the chart shows: in each pixel, the value of the priority survey among the
visible ones, according to the priority rule. It is the only choice when no survey is selected. A hidden survey or file is
not exported.

| Setting | Effect |
|---|---|
| **Surveys of the area** | Those that can enter the file, with their licence and sharing agreement. **Before sharing**, check the licence of each one: the file has no single licence |
| **Area** | Area shown, or whole database; a warning is given if the file can exceed 1 GB |
| **Pixel size** | By default, that of the finest survey of the area. A coarser survey is repeated on these small pixels: the file grows without gaining accuracy |
| **Vertical reference** | The same for the whole file: chart datum by default. A pixel with no link to it stays empty, and their number is given at the end. Lakes are not exported |
| **Write which survey each pixel comes from** | Adds the survey number, in the last band (GeoTIFF) or the last column (XYZ), and the list of surveys with their name, date and number of pixels. Unticked: neither numbers nor names, only the number of surveys per licence |

> 🧪 **Testers — check:** in QGIS, the file shows the same surface as the chart, with no gap at the limit between two surveys.

### Vertical datum of the database

Every source keeps its original datum, but the database stores all depths
**below mean sea level** (MSL). It links them to the other datums with
surfaces computed once and kept in the database folder
(`PersonalDepth_datum.sqlite`):

| Datum | Surface used |
|---|---|
| Official chart datum | France: Shom ZH (BathyElli v2.1 NM − ZH); other countries: official file put in the *Countries* folder (NOAA VDatum MLLW in the United States…); elsewhere: FES2022 lowest astronomical tide (LAT); without these files: "undefined", zero offset |
| LAT | FES2022 lowest astronomical tide over 19 years |
| WGS84 ellipsoid | France: BathyElli v2.1 NM; elsewhere: mean sea surface (MSS CNES_CLS 2025) |

Each `.pdb` file also keeps a copy of the surfaces over its area: a `.pdb`
copied alone to another folder (or shared without
`PersonalDepth_datum.sqlite`) brings its surfaces, taken back when the
database is opened, and is shown at the same chart datum.

The datum of the depths shown is chosen in the **Display** tab, *Vertical
reference of depths* box; the datum of the original data is still set at
import (§ 4). The surfaces used are set in the **Data** tab, *Vertical
reference surfaces* box.

- **Depths** (*Display* tab): datum of the depths shown (colours, soundings, contours,
  cursor). Default: *official chart datum of the country*, so values match the charts (ENC,
  RNC) and a source imported at chart datum shows exactly its original
  values. With the tide, the display is always the actual water depth (chart
  datum + tide).
- **MSS** (*Data* tab, like the following settings): mean sea surface file (`.pdgrid`), for GNSS heights and the
  display at the ellipsoid outside France.
- **Countries**: folder of the official files of other countries (NOAA
  VDatum grids of the United States…), recognised automatically; changing
  the folder recomputes the surfaces. See
  [external-data.md](external-data.md#5-official-chart-datum-of-other-countries).
- The information line gives the datum shown, the surface used (e.g. *CD
  BathyElli v2.1*, *MLLW NOAA VDatum*, *LAT FES2022b*, *undefined*), says in
  plain words whether the datum is **official** (✓) or **approximate** (≈ LAT
  FES, may differ by a few decimetres), and lists the reference files found.
- **External data…**: list of the reference files, with their producer,
  licence and status (✓ installed). The open files (BathyElli ZH and NM,
  RAF20, RAC23) are downloaded in one click, or all at once with *Everything
  missing (France)*: the plugin shows the licence, downloads from the
  producer's website, checks the SHA-256 fingerprint, unpacks into the
  reference folder and offers to update the surfaces; *Check the files*
  checks again the fingerprints of the installed files. For the FES2022 atlas
  and the MSS (AVISO account), *Open the page* explains how to download
  them, then *Convert…* turns AVISO's netCDF files into the plugin's format
  and sets them (a few minutes for FES2022, under a minute for the MSS, no
  Python; a cancelled conversion resumes where it stopped); an already
  converted file is set with *Choose the file…*. For NOAA VDatum, *Choose
  the folder…* sets
  the *Countries* folder; the official chart datum grid of another country
  (VORF, HyVSEPs… as GeoTIFF, netCDF, `.gtx` or `.asc`) is converted with
  *Convert…* and saved in that folder. *Update the list* fetches the up-to-date catalogue
  from the plugin repository.
- **Update surfaces**: after adding or changing BathyElli, the FES2022 atlas
  or the MSS, recomputes the surfaces and corrects the sources concerned. The
  chart-datum display of a source imported at chart datum does not change.
- **Migrate database…** (databases created by PersonalDepth before version 0.1.0-beta.10, at
  chart datum): when such a database is opened, BathyView offers to
  convert it to mean sea level. The `.pdb` files are first copied to
  `backup_before_MSL` (in the database folder). Without migration the
  database is still displayed as it is, but import is blocked. A migrated
  database must no longer be opened with an earlier version of the plugin.

![External data window](images/en/16-external-data.png)

![Conversion of an AVISO file in progress](images/en/17-conversion.png)

**Clean** (Z1 – Z2 bounds) compares depths at local chart datum, like the
charts.

> 🧪 **Testers — check:** after migration, depths at chart datum are the same
> as before; *Mean sea level* increases them by the height of MSL above chart
> datum (about 4 m at Brest); a GEBCO file imported at *mean sea level* is
> shown at chart datum.

### Coastline

Between two sounding lines, the interpolated surface may bridge an island or
a headland. The *Coastline* box of the **Data** tab prevents it:

- **Folder**: folder of the basemaps downloaded by OpenCPN's chart
  downloader, **OSMSHP** (OpenStreetMap land polygons, `basemap_*.shp`,
  recommended: accurate to a few metres) or **GSHHG** (`poly-*-1.dat`,
  coarser: coastline sometimes offset by a hundred metres, small islands
  missing). A folder holding both is fine: OSMSHP is preferred, in its best
  quality present (`full`, then `high`…).
- **No interpolated surface on land**: at import, interpolated pixels on land
  are removed. Measured soundings are always kept (intertidal surveys,
  Litto3D).
- **Own**: the user's shorelines, in addition to the basemap (or alone):
  KML / KMZ drawn in Google Earth, shapefiles (polygons or polylines, system
  read from the `.prj`, including a custom Mercator or Lambert exported by
  QGIS; a closed polyline — first point = last point — counts as a polygon)
  and GeoPackage (`.gpkg`). Several files: separate
  them with `;` or add them with *…*. The **water side** of the polygons is
  that of the soundings: a polygon around the soundings outlines water (a
  lake outline, its islands drawn inside), a polygon without soundings
  outlines land (islands, coast). Lines are used as shoreline for the 0 m
  contour below.
- **Unreferenced water bodies: shoreline = 0 m contour for interpolation**:
  for sources imported with the *not tied* reference (lake, reservoir), the
  interpolated surface slopes down to 0 m at the shoreline instead of
  stopping at the last sounding line. No sounding is added to the database:
  the shoreline is only used by the computation, and only within the
  distance D of the soundings.
- **Apply to sources**: removes the interpolation on land from the sources
  already imported. To get it back, re-import the source. The 0 m contour is
  applied at import only (re-import the source to use it).

**Water bodies missing from the basemap**: small lakes, reservoirs and rivers
are classed as land by OSMSHP and GSHHG. When most measured soundings of a
survey fall on "land", the basemap is not applied to that survey (noted in
the source information): draw the outline of the water body in KML to get a
mask back.

See [external-data.md](external-data.md) to download these basemaps and to
prepare a shoreline from OpenStreetMap.

> 🧪 **Testers — check:** a line survey around an island no longer covers it;
> soundings measured on the foreshore are still shown; a small-lake survey
> keeps its interpolation; with a KML outline of the lake, the surface slopes
> down to 0 at the edge.

## 6. Palette and depth thresholds

**Display** tab, *Palette and depth thresholds* box (on the left).

![Display tab](images/en/06-palette.png)

![Palette changed live](images/gif/g2-palette-live.gif)

- **Presets**: *TimeZero PBG (blues)*, *Nautical chart (steps)*, *OpenCPN
  ENC (S-52)* (the depth colours of OpenCPN's vector charts, with the
  shallow / safety / deep contours set in *Options › Charts › Vector
  Charts*), *Rainbow*, *Draught safety*, *Greyscale*. Any change makes it
  *(custom)*.
- **Continuous gradient** or **Steps**.
- **Table**: one line per threshold (depth, colour). Edit a depth directly,
  double-click a colour to change it; *+ threshold* / *− threshold*.
- **Import .cpt… / Export .cpt…**: GMT palettes.
- **Palette folder**: all palettes are `.cpt` files of a single folder
  (*Palette folder…* to choose it), the original palettes included: they are
  written there the first time, and can then be edited, renamed or deleted
  like any other. Only *OpenCPN ENC (S-52)* stays apart, since it follows
  OpenCPN's depth contour settings. *Save palette…* stores the displayed
  palette (thresholds, colours, steps or gradient, danger zone) in the folder;
  GMT `.cpt` palettes copied there are offered too. *Restore original
  palettes* writes the shipped palettes back (files of the same name are
  replaced). The list is the same in the panel and in the menu of the
  banner's colour bar.
- **Automatic**: N thresholds spread between the minimum and maximum depth of
  *all data* or of the *displayed area* (recomputed when the chart moves),
  with *round values*, and optional *fixed min* / *fixed max* (e.g. fixed min
  0 m: the palette covers the sea bottom only). Editing a threshold by hand
  turns automatic mode off.
- **Danger zone if depth < X**: overlay of the areas shallower than your
  draught plus a margin; the red safety contour follows it.

Depths are positive downwards; negative values are above the datum shown
(drying areas, land).

> 🧪 **Testers — check:** every palette change is instant on the chart
> (no reload); the danger zone matches the depth you set.

## 7. Depth contours, soundings and display

![Depth contours and soundings](images/en/07-contours-soundings.png)

**Display** tab, *Contours and soundings* box (below the palette). Labels
are short; every setting has its tooltip.

**Depth contours** — *Contours* (show) and their colour; levels at a
*Regular interval* or on the *Palette thresholds*; *Values* on lines (solid
figures, in the line colour); *Interval*; *Major* every N units (thick
line); *Line smoothing* (display only). No line is drawn in the gaps of the
survey. The safety contour (red) follows the danger zone of the palette.

**Soundings** — *Soundings* (show): exact soundings (shoalest per screen
cell), never taken from interpolated areas; *Spacing* (minimum gap between
two soundings on screen); *Decimals*; *Text size* (soundings and contour
values).

**Relief, banner and cursor** (right-hand column of the *Display* tab, see
the screenshot in § 6)


![Interpolated areas: hide, lighten, cursor](images/gif/g3-interpolation.gif)

| Setting | Effect |
|---|---|
| Opacity | Transparency of the colour surface over the chart |
| Shading | Relief shading and its strength |
| Exaggeration | Vertical exaggeration: accentuates the relief of the shading |
| Soften | Smooths the shading only (colours, contours and soundings keep the true depths) |
| Smoothing | Interpolation: smooth colours between grid cells |
| Interpolated areas of the database | Show the surface interpolated at import between soundings; *lighter* lightens its colours |
| Banner | Palette banner on the chart and where it sits; *Lock* its position |
| Cursor readout | Depth and source next to the cursor |
| Icon | Toolbar icon: *opens this panel* (default) or *shows / hides BathyView* (bathymetry, imagery and banner with one click; the panel then opens from the chart's right-click menu, *BathyView…*, the banner's gear or *Options › Plugins › Preferences*) |

**Day, dusk, night** — BathyView follows the colour scheme of OpenCPN (*F5*
key), with no setting. Layers and legends are dimmed together: a colour of the
banner is always the colour of the chart. Soundings and contours become light
with a dark edge; SIMULATION stays red. Only the display changes: the palette
table is dimmed like the chart, but the day colour appears when you edit it,
and it is the one saved. Messages, file and colour choosers keep the system
colours. On macOS, and when the system already uses dark colours, OpenCPN does
not change the background of windows, and neither does BathyView.

> 🧪 **Testers — check:** contours and soundings are readable and do not
> overlap too much, by day and by night; the cursor readout gives the same value as the sounding
> under the cursor.

## 8. Tide

![Tide tab](images/en/08-tide.png)

![Tide slider ±12 h](images/gif/g4-tide.gif)

Without tide, depths are shown in the chosen datum (*Display* tab, local
chart datum by default). The *Tide* section adds the water height of a given
moment above chart datum, pixel by pixel:

- **Source**: *OpenCPN tide stations* (single height from the nearest
  station; OpenCPN tide data must be enabled) or *Gridded FES2022* (height
  varies over the area; needs the converted atlas, see **External data…**
  and [external-data.md](external-data.md)), or *Online tide gauge or
  port* (see below), or *No tide (lake, river)*: no tide at all, neither
  on screen nor for live data from HydroBridge.
- **Moment**: *None — depths at chart datum*, *Current water height
  (computer clock)*, or *Chosen date and time* with the ±12 h slider in
  15-minute steps.
- The information line gives the height used, the station or the FES2022
  range over the area.

**Online tide gauge** (France: Shom REFMAR network; United States: NOAA
CO-OPS) — the water height
**measured** by a tide gauge, surge included, instead of a prediction:
- *nearest*: the gauge nearest to the centre of the displayed area, all
  networks together; unticked, the one picked with **Choose…** (network,
  list sorted by distance, search box);
- *Current water height*: the latest measurement, fetched again every
  5 minutes in the background (the information line gives the time of the
  measurement; it is kept for 30 minutes at most; while downloading, the
  tide curve shows "Downloading the measurements…");
- *Chosen date and time*: the measurement at that moment, in the past only
  (no measurement in the future: use FES2022 or the OpenCPN stations);
- like a station, one height for the whole area: valid near the gauge
  (beyond 30 km, the information line says so);
- recent measurements are raw, not yet validated by the Shom; an Internet
  connection is needed; the downloaded measurements stay in the reference
  folder (`REFMAR`) and are also used by the import.
- New Zealand: *GeoNet* network (measured, zero of the gauge estimated) and
  *LINZ* network (predicted tide of the standard ports, future dates
  allowed); see [external-data.md](external-data.md).

![Choosing an online tide gauge](images/en/18-tide-gauge-choice.png)

**Tide curve…** opens a separate window: water height against time for each
tide point used (the OpenCPN station, or up to 9 FES2022 points — NW, N, NE,
W, Centre, E, SW, S, SE — spread over your data; with a tide gauge, its
measurements and the prediction of the nearby OpenCPN station, named with
its tide file, e.g. *OpenCPN prediction (HARMONIC)*, to see the surge).

![Tide curve: tide gauge measurements and OpenCPN station prediction](images/en/19-tide-curve-gauge.png)

The prediction is the astronomical tide alone, while the gauge measures the
actual level (surge or set-down from wind and pressure, seasonal changes,
sea level rise since the period of the station's datum): a gap between the
two curves is normal. **Known issue (under investigation):** on the US
coasts, East and West, the predictions of OpenCPN's `harmonics-dwf` stations
are about 1 ft below the NOAA measurements everywhere, with the same shape
and timing. Such a uniform gap points to the datum of these stations in the
tide file rather than to the weather; until it is cleared up, prefer the
online tide gauge for the actual height in the United States.

**Datum of OpenCPN stations** — each station of OpenCPN's tide files
(`HARMONIC`, `.tcd`, or an added set such as HARMONIC V10) has its own datum
and mean level, which may differ from chart datum by a few decimetres.
Example: at Le Conquet, the TICON station shipped with OpenCPN is referred to
TICON's "LAT", about 0.34 m above the Shom chart datum: its heights are too
low by that much (depths shown too shallow). In France, prefer *Gridded
FES2022* (referred to the Shom chart datum through BathyElli) for a
prediction, and the *online tide gauge* for the actual height.

![Tide curve window](images/en/09-tide-curve.png)

- Click a point in the legend to show or hide its curve.
- *Automatic bounds*: one tide cycle (24 h 50) around the chosen moment;
  editing a bound (dates, heights) switches to manual bounds.
- The red line is the chosen moment (live in *Current water height* mode).

> 🧪 **Testers — check:** the station tide height matches OpenCPN's own tide
> window; the red line of the tide curve follows the moment chosen in the
> panel.

## 9. Seabed imagery

BathyView displays **seabed imagery**: reflectivity, backscatter or
side-scan sonar mosaics, for instance the mosaics that Ifremer, Infomar or
EMODnet distribute free of charge. The images are imported once into an
imagery database (`PD_*.pdi` files, in the same folder as the bathymetry
`.pdb` files). The original values (dB, grey levels) are kept, as the
depths are for the bathymetry.

**Importing.** Click *Import…* and choose one or more GeoTIFF files (`.tif`,
`.tiff`: dB in floating point, 8- or 16-bit grey levels, palette). The
coordinate system is read from the file. Mosaics often have a uniform white
(255) or black (0) background around the survey. This background is detected
automatically and discarded. If needed, choose *none* or a *value:* in
*Background outside the survey at import*. A 50 million pixel mosaic imports
in about 20 s.

**Side-scan sonar of recreational sounders.** *Import…* also takes
Lowrance / Simrad / B&G logs (`.sl2`, `.sl3`) recorded with a side-scan
transducer (StructureScan, SideImaging). The sonar lines are assembled into a
mosaic:

- the height above the bottom is read on the image itself (first bottom
  echo), or else taken from the depth of the log;
- the slant range is converted to ground range and each ping is resampled on
  the ground; the water column is left out;
- positions are interpolated between GPS fixes and the track is smoothed;
  the heading comes from the track (the log rarely has a compass);
- stripes (one ping brighter or darker than its neighbours) are corrected;
- short streaks on a single ping (interference from other sounders) are
  removed;
- *Equalise* (on by default) gives the same mean brightness from the centre
  to the edge of the swath, despite gain or range changes made during the
  survey, and cuts the noise beyond the acoustic range;
- where lines overlap, the strong-signal part of each line wins over the
  weak edges of its neighbours.

**Transducer / GPS offset.** The log gives the position of the GPS antenna,
often built into the display at the helm, while the transducer is usually
on the transom: the two directions of a line are then offset from each
other and the mosaic is blurred where lines overlap. *Estimate transducer /
GPS offset* works it out from lines run in opposite directions (as in the
hydrographers' patch test: the same seabed patch seen both ways is shifted
by twice the offset). It needs reciprocal lines over a recognisable seabed
(rocks, ripples, weed beds). With the box ticked, the *forward* and
*starboard* fields are greyed out and show the offset obtained on the last
imported log. With the box unticked, enter the measured offset: transducer
*forward* of the antenna (negative when it is aft) and to *starboard*
(negative to port); these values also apply when the estimate fails. An estimate to the nearest
half-metre, measured on the boat, is enough. The offset used is shown in the
image information.

**Import settings.** The background outside the survey, the pixel, the
equalisation and the transducer / GPS offset are only applied at import. To
apply them to an image already in the database, select it and click
**Re-import selection**: the original file is read again and the new image
replaces the old one (same date, same class). Palette, contrast and gamma
are set in the *Display* tab and apply at once.

*Sonar: pixel (m)* sets the mosaic step; 0 = automatic (range / 400,
between 0.1 and 1 m). For a very large survey the step is widened to keep
memory use reasonable (noted in the image information). Logs without a
side-scan channel (2D sonar and DownScan only) are refused with a message.
The depths of the same logs are imported as bathymetry from *Data
management*.

![Side-scan mosaic from a recreational sounder (copper palette)](images/en/15-sidescan-mosaic.png)

*Mosaic assembled from a `.sl3` log (copper palette, automatic contrast over
the displayed area); bathymetry hidden, so the banner keeps only the imagery
bar.*

The imported images and the import settings are in the *Data* tab,
*Imagery* box; the display settings of both layers are together in the
*Display* tab.

**Layers** (*Display* tab). The *Bathymetry* and *Imagery* switches show or hide each layer.
*Imagery below / above bathymetry* chooses the top layer. Its opacity sets
how much of the layer underneath shows through. Contours, soundings, the
palette banner and the cursor readout always stay on top; contours and
soundings (when ticked) stay shown with the *Bathymetry* colours switched
off, e.g. to read depths over a mosaic.

**Rendering** (*Display* tab, *Imagery* box). Each image is stretched for display between its 2 % and 98 %
values, measured at import, so that images in different units can be shown
together. The settings below act on this stretch and apply at once, without
re-reading anything:

- *Palette*: greyscale, copper or sepia; *Invert* shows strong reflectivity
  dark.
- *Black at (%)* and *White at (%)*: contrast, as a percentage of the
  stretch.
- *Gamma*: above 1 brightens the mid-tones, below 1 darkens them.
- *Opacity* and *Smoothing* (interpolation between pixels).

*Automatic contrast* (like the automatic palette of the bathymetry) sets
black and white at the 2 % and 98 % values of the *displayed area*, or at the
import stretch of each image (*all images*); moving a bound switches back to
manual.

**Banner.** When imagery is shown, the palette banner gets a second, grey
bar below the depth colours (or alone if the bathymetry is hidden): black
and white bounds in % of the stretch (click to type them), **A** / **M**
automatic or manual contrast, **View** / **All**, and a click on the grey bar
opens the palette (greyscale, copper, sepia) and *Invert*.

The cursor readout shows the original value and the image, e.g.
`Imagery -18.4 dB [BS_mosaic.tif]`, after the depth when both layers are
shown.

The list shows the imported images, whether they are shown, their value
range, pixel size and date. *Show / hide*, *Zoom* (or double-click) and
*Remove* act on the selection. Removing an image never touches the original
file.

> 🧪 **Testers — check:** a `.sl2` / `.sl3` log with side-scan gives a
> mosaic that lines up with the chart (piers, moorings, banks); please send
> the sounder model and a screenshot.

> 🧪 **Testers — check:** import a reflectivity mosaic; its white or black
> background disappears; the cursor shows dB or grey levels; the order and
> opacity of the two layers change the overlay at once.

## 9a. Live data from HydroBridge

[HydroBridge](../../../apps/hydrobridge/README.md) acquires soundings on board; BathyView receives them live over
the boat network (**Live** tab) and stores them in its database.

**Live tab**

| Setting | Role |
|---|---|
| *Receive live data from HydroBridge* | ticked by default; nothing changes when HydroBridge cannot be reached |
| *HydroBridge address*, *Port* | `localhost` and `10120` by default (HydroBridge on the same computer) |
| *Show live soundings* | points of the current session, coloured by the palette (doubtful ringed, rejected grey), depths **below the surface**, no tide |
| *Include doubtful soundings* | unticked by default: only valid soundings go into the database; rejected ones never |
| *Live grid step* | 2, 5 or 10 m (5 m by default); applies to the next sessions |
| *Clear live soundings* | removes the points from the chart (the database source stays) |

The *Source* line sums up the current session, for example:
"Source: Live 2026-12-01 09:12 — 12,345 soundings, gridded 12 s ago, tide: FES2022".
It is written in **orange** when the source has no tide or a gridding failed.

**One source per session.** Each HydroBridge session becomes a source of the current database, named
"Live YYYY-MM-DD hh:mm" (UTC start time), class "Live". It is managed in *Data management* like any source
(hide, delete, priorities) and stays after OpenCPN is closed. A database must be open (*Data* tab); otherwise
the *Source* line says so and the soundings are only drawn.

**Tide.** HydroBridge sends depths below the surface. Each sounding is reduced to chart datum by the tide of the
*Tide* tab (§ 8: OpenCPN stations, FES2022 or tide gauge), **at the time of the sounding** (height computed
every minute and interpolated), even when the tide is not applied to the display. When no tide is available at
the start of the session (*No tide (lake, river)* chosen, nearest OpenCPN station more than 30 km away, OpenCPN tide data off,
no FES2022 atlas, no tide gauge), the source is stored **not
tied, no tide** (like a lake): its name ends with "(no tide)". With a tide gauge, soundings newer than the last
published measurement wait for the next one ("soundings waiting for the tide").

**Gridding.** Every 30 s and at the end of the session, the new soundings are added to the source: mean of the
soundings of each pixel, **no interpolation** (measured pixels only). The chart shows previous sessions as
surfaces (palette, hillshade, contours) and the current session as its points over its surface. A new session
clears nothing.

**Simulation.** A HydroSim session is stored too, named "Live … SIMULATION"; the **SIMULATION** banner stays
on the chart as long as a simulated source is displayed.

**OpenCPN restarted during a session**: BathyView asks HydroBridge for the whole session again and rebuilds the
source identically.

**Convert to a normal source.** A finished session becomes, when you decide it, an ordinary source of the
database: **Convert to a normal source…** button of the *Live* tab (last session) or of *Data management* (one
"Live" source selected). It is greyed out during the current session; nothing opens by itself at the end of a
session. The import window opens, reduced to the useful settings: data type (single-beam sounder by default),
interpolation, method, max distance, resolution, bounds, class ("HydroBridge" by default), date (UTC day of the
start of the session). All the soundings of the session are then asked again from HydroBridge if it still serves
it (it is its last session); otherwise BathyView asks for its `.hbj` log (session folder, or output of
`hydrobridge replay`). The received soundings are kept in `<database folder>/HydroBridge/`: the source can later
be changed like any import (*Edit…*). The tide is the one of the *Tide* tab at the time of each sounding, as
during the session; if it is still being prepared, the conversion waits for it; if there is none, BathyView
offers to import without tide; soundings without a height (after the last measurement of a tide gauge) are left
out and their number is shown at the end. The new source "HydroBridge YYYY-MM-DD hh:mm" takes the place of the
"Live" source in the priorities, and the "Live" source is removed — only if the conversion succeeded. A
simulated session asks for a confirmation and stays marked SIMULATION.

**Importing a `.hbj` log** (session from another computer, `hydrobridge replay`): *Data management › Import…*,
type "HydroBridge log (*.hbj)"; same settings as the conversion. The following logs of a session (`…_2.hbj`,
`…_3.hbj`) are read with the first one. `.hbj` logs are imported on their own (not mixed with other files). The
log of a session that already has its "Live" source in the database replaces it, like a conversion. Rejected
soundings are always left out, doubtful ones according to the *Include doubtful soundings* box.

> 🧪 **Testers — please check:** a session (HydroSim) creates its source in *Data management*; the *Source*
> line moves on every 30 s; with the FES2022 tide or a station, depths of the source are at chart datum (compare
> with a sounding of the chart); tide off: "(no tide)" source in orange; a second session leaves the first on
> the chart.

**Echogram cursor** (display logs read back by `hydrobridge sonar`, "Echogram" tab of HydroBridge's web page). The
cursor placed in the echogram is shown on the chart: magenta circle and cross at the ping, with the (aligned GNSS)
time and the depth; "SIMULATION" for a simulated log. The chart does not move. The other way round: right-click
on the chart, **Echogram: nearest ping** (shown while BathyView is connected to HydroBridge); HydroBridge looks
for the nearest ping in the logs read back for the session (within 24 pixels of the chart), places the cursor on
it, and the echogram page follows. Without a ping close enough, a banner says so for 5 s. The cursor is removed
from the page ("Remove the cursor").

**Contact from the chart** (side scan). Right-click on the chart, **Contact here in HydroBridge…**: the HydroBridge page
opens its contact window on the side-scan pass nearest to the point ("Other pass" to change it); measure and save
there, and the contact comes back to the chart. When no page is open, BathyView opens the browser; that browser must be
paired with HydroBridge to save.

**Search for objects** (HydroBridge page, "Echogram" tab) suggests places where a strong echo is followed by a shadow.
⚠️ It is a spotting aid: **no suggestion does not mean no danger**; objects may be missed (small, without a shadow, seen
on a single ping).

**Seabed type** (HydroBridge page, "Echogram" tab, "Classify seabed…"). HydroBridge sorts the seabed into 2 to 6 classes by
echo strength and, for side-scan sonar, texture (ripples, boulders); you name them in the page. BathyView shows the layer, its legend and the class under the cursor. The legend
only shows colours and names; hover over it for the device, the undetermined share and the full caution, and drag it to
move it. A new
classification replaces the previous one; ticking a log without classifying does not change the chart.

⚠️ **These are echo classes, not a verified seabed type**: confirm with a sample or an image before anchoring or dredging.
Nothing was tried on real seabeds, only on simulated data. Classes are unreliable when the depth varies a lot, and a uniform
seabed is split anyway: look at the "Echo (dB)" column of the page; a few tenths of a dB mean nothing.
HydroBridge warns in both cases, using thresholds set on simulated data: no warning is no guarantee.

## 10. Units and language

- **Units** follow OpenCPN: *Options › Display › Units* (metres or feet;
  fathoms are shown in feet). Soundings, contours, legend, thresholds, danger
  zone and tide heights switch together.
- **Language** follows OpenCPN: *Options › User › General options ›
  Language*. French gives French, Russian gives Russian, any other language
  gives English, unless a translation file exists for it (below). Class
  names and labels stored in the database keep the language they were
  created in.
- **Translation files** — translations other than English are text files
  `BathyView_<code>.po` (gettext format, editable in a text editor or in
  Poedit): `msgid` = English text, `msgstr` = translation, and the original
  French text as a comment. The plugin ships `BathyView_ru.po` in
  `data/lang` of its folder. To correct a translation or add one (e.g.
  `BathyView_de.po` for German), put the file in the `lang` subfolder of
  the plugin's user folder (the one that holds the `palettes` folder; on
  Windows `%LOCALAPPDATA%\opencpn\plugins\BathyView_pi\lang`): it is read
  after the shipped file, its entries win, and plugin updates leave it alone.
  Only the changed entries are needed. Restart OpenCPN to apply it. A
  translation whose `%d`, `%s`, `%.2f`… differ from the English text is
  ignored (noted in OpenCPN's log).

> 🧪 **Testers — check:** switching OpenCPN between metres and feet updates
> the whole display; English or Russian texts that are wrong or still in
> French (please quote them).

## 11. Reporting a problem

[Open an issue](https://github.com/margouilla/OpenBathy/issues/new) in the OpenBathy repository (free GitHub account needed; issues are
public) or use the
[Cruisers Forum thread](https://www.cruisersforum.com/forums/f134/plugin-dev-dynamic-bathymetry-and-topography-grid-overlay-302721.html).
Please include:

1. your **system** and **OpenCPN version** (*About* window, ? button of the toolbar), and the **name of
   the file** you installed;
2. what you did, what you expected, what happened;
3. a **screenshot** if it is a display problem;
4. the end of the **OpenCPN log** (lines with `BathyView` and the last
   lines before a crash). It contains folder names: check it before posting:

   | System | Log file |
   |---|---|
   | Windows | `C:\ProgramData\opencpn\opencpn.log` |
   | Linux, Raspberry Pi | `~/.opencpn/opencpn.log` |
   | macOS | `~/Library/Logs/opencpn.log` |

## 12. FAQ and known limitations

**The whole surface is one colour.** The data probably contain fill values
(e.g. −9999 or 999). Use *Data management › Clean…* with bounds such as
−200 / 200 m, or re-import with *NODATA* and *Z bounds*.

**Nothing is displayed.** Check that OpenGL is enabled, that the `.pdb` files
are ticked, and that you are zoomed on the data area (*Centre*).

**The import is slow.** Large grids (hundreds of millions of soundings) take
minutes; the import can be stopped and resumed (*import only the new files*).
On a Raspberry Pi, prefer importing on a PC and copying the `.pdb` files.

**Known limitations**
- Linux, Raspberry Pi and macOS packages are new and still being tested.
- Not compatible with Android (OpenGL ES).
- Mercator chart projection assumed; antimeridian not handled.
- Older datums (NTF, ED50, OSGB36…): mean Helmert parameters (~1–2 m).
- United States: the OpenCPN tide stations of `harmonics-dwf` predict about
  1 ft lower than the NOAA tide gauges, on every coast (datum of the stations
  under investigation, see § 8).
- Interpolation is done at import: re-import a survey to apply a new survey
  type, nature or max distance. Line surveys imported by PersonalDepth before beta.9 should be
  re-imported (interpolated surface computed differently).
- Text files over 200 MB (XYZ, CSV, custom columns, ESRI ASCII grids) are
  imported in blocks: memory stays at a few hundred MB whatever their size
  (tested beyond 4 GB). Other formats (GeoTIFF, LandXML TIN, tracks) are read
  in one piece: if reading them would exceed the available memory (estimated
  before reading: about 600 MB with the 32-bit OpenCPN for Windows), BathyView
  warns at once and offers to leave them out; split them, or save them as XYZ
  text. Running out of memory during an import stops the import with a
  message, without closing OpenCPN or changing the database. A very dense
  survey makes a large database: a *Fixed resolution* (e.g. 0.5 m) reduces it
  a lot.
