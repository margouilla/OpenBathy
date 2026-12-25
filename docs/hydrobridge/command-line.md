# HydroBridge — command line

*Français : [`ligne-de-commande.md`](ligne-de-commande.md).*

Version of 2026-12-07. The commands live in the same program as the service: `hydrobridge` without a command
starts the service; `hydrobridge <command>` does one job and exits. French and English names are accepted
(`replay` / `rejeu`, `--output` / `--sortie`…). Exit codes: **0** success, **1** failure (message on standard
error), **2** wrong command or option.

```powershell
hydrobridge --help                  # list of commands
hydrobridge replay --help           # details of one command
hydrobridge info <…> --language en  # language: --language, else the configuration's, else the system's
```

A **session** is a folder of `Documents\HydroBridge\` (`~/HydroBridge/` on Linux): one or more raw files
`.hbr.mcap` and the sounding journal `.hbj` (plus `_2.hbj`, `_3.hbj`… when a sounder appeared during the
session). These commands **never modify** the raw files.

## `info` — describe a session

```powershell
hydrobridge info "$env:USERPROFILE\Documents\HydroBridge\2026-11-30_1828_213f4876"
hydrobridge info …\20261130_182825_213f4876_001.hbr.mcap      # a raw file (and the other files of its session)
hydrobridge info …\2026-11-30_1828_213f4876.hbj --json         # a journal, JSON output
```

Raw files: session, HydroBridge version, anonymous installation id, **SIMULATION** if so, start, end and
duration, files (size, *complete* or *cut (abrupt stop)*), connections (transport, messages, first and last time),
recorded vessel settings (depth and position of each sounder relative to the GNSS; heading, attitude and heave
'automatic' or 'do not correct'; `$PASHR` variant of the connections), clock marks, **clock** (T10:
`GNSS (n2k, PGN126992) — computer +2.10 s — jump of -2.00 s at …`, the `/hb/clock` marks run through the clock
model of recipe 0.4, or `computer (no GNSS time received)`), **latencies** set (`n2k/35 0.20 s · sonde0183/SD 0.20 s ·
n2k (navigation) 0.05 s`), **GNSS quality** (T11b, A-VALIDER Q39 f; the session's recipe replays the raw files
without writing a journal): time per `fix` code (`GNSS: autonomous 38 s, RTK fixed 2 min 47 s, RTK float 10 s, dead
reckoning 10 s`), dead-reckoning periods (`receiver dead reckoning gnss0183/GP: … → … (9 s)`, `HydroBridge dead
reckoning (from n2k/10): … → … (6 s)`), discarded positions (`1 jump, 1 frozen position`) and receiver changes
(time, from → to), events. NMEA 2000
connections (T09): encoding, complete messages, incomplete fast-packets, unreadable units, and **devices seen**
(address, model from PGN 126996, simulated, PGNs received). Ping-protocol sonars (T19c, encodings `ping-1d`,
`ping-omniscan450`): channel stream read by the live decoder (`sonar ping (Ping 1D): 243 frames, 0 bad checksums, 0
lost bytes, 0 resynchronisations, 0 cut frames, 0 unknown messages`), pings (`120 echosounder pings, 120 with
profile, 0 without bottom` or `60 side-scan pings (both sides), 0 incomplete`), text announced by the device and
`SIMULATION: the device announces simulated data` (HydroSim). Journals: format, depth reference, recipe, soundings by state,
dead-reckoned, replayed, soundings per stream, extent. A damaged raw file (wrong checksum) is **refused**; a raw
file cut by an abrupt stop is read.

## `replay` — recompute soundings from the raw files

```powershell
hydrobridge replay <session folder>                           # new journal in <session>\rejeu\
hydrobridge replay <session folder> --output D:\tests\r1
hydrobridge replay <session folder> --replace                 # replaces the journal already replayed
```

Raw sentences (NMEA 0183, and NMEA 2000 from gateways: recipe 0.3) go, at their **recorded reception time**, through the service's 'direct' recipe with the
**vessel settings recorded in the raw files** (sounder depth and position, heading, attitude, heave, `$PASHR`
variant: vessel corrections, recipe 0.2); raw files recorded before these settings are replayed without offset or
attitude. The output also counts soundings without heading, attitude or heave, NMEA 2000 messages read (incomplete
fast-packets, unreadable), the Ping-protocol sonars read again (T19c: same 'sonar …' lines as `info`, same frames, bad
checksums, lost bytes and pings as live; their pings do not yield soundings yet, T19d), and warns when `$PASHR` arrived
from a connection with no variant set (heave left out, sentences kept in the raw files). Recipe 0.4 (T10): it
shows the **clock** as `info` does, the recorded **latencies**, and counts soundings dated with the computer time
(no GNSS time), measurements dated at reception (GNSS time disagreeing with the clock, during a jump) and
measurements discarded (instant earlier than the previous one). The clock model is causal: the replay gives
exactly the live soundings. Since T10b it also gives the **offset measured between two paths** of the same
transducer (for example `offset between paths: n2k/35 ahead of sonde0183/SD by 0.18 s (measured at …)`: the DST810
received over NMEA 2000 arrives 0.18 s earlier than over NMEA 0183; C2 contract § 3 bis; information only, to about
0.04 s). Recipe 0.6 (T11): the dead-reckoning settings (`gnss.dr_max_s`, `gnss.k` in `hydrobridge.json`) are read
back from the raw files; receiver choice, position checks (jump, frozen position, weak geometry) and HydroBridge's
own dead reckoning give exactly the live soundings (C2 contract § 2 bis). Recipe 0.7 (T11b): `thu` of each
sounding (C2 contract § 2 bis), and the **GNSS quality** as `info` shows it (time per `fix` code, dead-reckoning
periods, discarded positions, receiver changes). `info --json`: object `gnss` (`fix_s`: code → s;
`dead_reckoning`: `by`, `receiver`, `start_ns`, `end_ns`; `discarded`: `jumps`, `frozen`; `switches`: `t_ns`, `from`,
`to`). Recipe 0.8 (A-VALIDER Q40 a): RTK fixed 0.10 m and `thu` + speed × 0.02 s. Recipe 0.9 (A-VALIDER Q41):
`tvu` of each sounding (C2 contract § 2 bis), `tvu` settings of `hydrobridge.json` read back from the raw files.
Recipe 0.10 (A-VALIDER Q42): Signal K connections (`signalk-delta` channel of the raw files read as live), ignored
sources (`ignore`) read back from the raw files. SocketCAN (T13, A-VALIDER Q43): `n2k-socketcan` channel read like a
NMEA 2000 gateway, on any computer (replay does not open the bus).
The result is a new
`.hbj` journal, same name as the live one,
whose soundings carry the **'replay'** flag (simulated data stay flagged). On a complete session these are the
same soundings as the live ones.

`--pashr <connection>=<variant>` replaces, **for this replay only**, the `$PASHR` variant recorded for that
connection (`novatel`, `sbg` or `sbg_wassp`: direction of heave; repeatable, one connection at a time). `$PASHR`
sentences are always kept in the raw files, even with no variant set during the trip: comparing two replays
(`info`, or BathyView) shows which variant cancels the swell. The replayed journal carries the variant in its
recipe. Also works with `--serve`.

```powershell
hydrobridge replay <session folder> --output <session>\rejeu_novatel --pashr gnss=novatel
```

`--latency <key>=<seconds>` replaces, **for this replay only**, the recorded latency (A-VALIDER Q38 b): key of a
sounder (`n2k/35`, `nmea/SD`: time from the measurement to its reception) or of a connection alone (`n2k`: heading,
attitude, heave and clock marks of that connection, except its sounders); 0 to 5 s (comma or point); repeatable,
one key at a time. The `latencies` line of the output shows those applied; the replayed journal carries them in its
recipe (id different from the live one); `info` always shows the recorded ones. Useful to set a latency from the
offset measured between two paths, then to copy it into the sounder settings for the next trips. Also works with
`--serve`.

```powershell
hydrobridge replay <session folder> --output <session>\rejeu_latency --latency n2k/35=0.05
```

### Review a trip in OpenCPN without the boat: `--serve`

```powershell
hydrobridge replay <session folder> --serve
hydrobridge replay <session folder> --serve --speed 4         # 4 times faster (0.1 to 100)
```

HydroBridge serves the replayed session **like live data**: BathyView (*Live* tab, set to this machine) receives
the soundings and navigation is forwarded to OpenCPN. Network (port 10120) and forwarding (port 10111) come from
the configuration file (`--config` for another one); all raw sentences are forwarded. The service must not run at
the same time (same port). Stops at the end of the session or with **Ctrl+C**. Nothing is written in the session
folder; the served session has its own id and the `replay` state.

**Side-scan mosaics** (T14e): those written by `sonar --mosaic` in the session's `sonar` folder (recipe of the same
session, GeoTIFF fingerprint checked) are announced at start, then sent as tiles to BathyView **once the soundings
have been replayed**, before the end of the session; BathyView stores them in its imagery database (the session's
"Live" source, marked SIMULATION if needed). No option needed.

**Display-log soundings** (T14f): the `.sondes.hbj` logs written by `sonar --soundings` are served the same way, once
the session has been replayed, as extra streams (bottom attributes included).

### Live side-scan mosaic: `--sonar` (T19b)

```powershell
hydrobridge replay <session folder> --serve --sonar <log.sl2>                 # original pace
hydrobridge replay <session folder> --serve --speed 4 --sonar <log.sl2>       # 4 times faster
```

`--sonar <log>` rereads a display log (`.sl2`, `.sl3`, Humminbird `.DAT`, Garmin `.RSD`) or a side-scan sonar log (XTF, EdgeTech JSF) **ping by ping at the pace of the served replay** and builds
its side-scan mosaic **live**: BathyView sees it being drawn during the replay, as during a survey. Each ping goes
out at its GNSS time (log time aligned: the log's "sonar" recipe is reused if `sonar` has already written it,
otherwise the alignment is computed at start, nothing is written) and is placed with **HydroBridge's navigation**
(track from the raw file, heading, roll, pitch, lever arm from the recipe, otherwise from the display or sounder of
the registry). Computation by `libs/sonar` (A-VALIDER Q56): equalisation over the last 150 pings, a ping appears 13
pings after it is received; contrast frozen on the first 300 pings (nothing is sent before: 1 min at 5 pings/s);
changed tiles sent at most once per second. The live mosaic is **provisional**: if `sonar --mosaic` has already
computed this log's mosaic, it is sent at the end and replaces it in BathyView (same product, other version).
Repeatable, one log at a time. Nothing is written in the session folder.

The service (`hydrobridge` with no command) does the same for the last session: a mosaic or soundings computed
during or after the recording are sent as soon as they are written (folder read every 5 s). When it is sent, form and name of the
source in BathyView: A-VALIDER **Q50** (recommendations applied pending the answer).

## `export` — soundings as CSV

```powershell
hydrobridge export <session folder>                           # <journal>.csv next to the journal
hydrobridge export …\rejeu\2026-11-30_1828_213f4876.hbj --output D:\surveys\trip1.csv
hydrobridge export <session folder> --include-rejected
```

Comma, decimal point, one header line, one sounding per line, **sorted by time**; empty field = unknown; rejected
soundings are left out unless `--include-rejected`. **Simulated session**: the file name always ends in
`_SIMULATION` and column `simulated` = 1. An existing file is only replaced with `--replace`.

Columns: `time_utc` (ISO 8601 UTC, µs), `lat`, `lon` (WGS84 degrees), `z_m` (m, positive down), `zref`
(`surface` or datum name), `quality` (`valid`, `doubtful`, `rejected`, `interpolated`), `simulated`,
`dead_reckoning` (1 / 0), `fix`, `tvu_m` (vertical uncertainty, m, 95 %; recipe 0.9), `stream`, `chan`, `f_khz`, `bi_db`, `e1`, `e2`, `thu_m` (horizontal
uncertainty, m, 95 %; A-VALIDER Q40 b).

**Import into BathyView**: *Import* → *Columns*: **Custom format** → *Format…*: 1 header line, comma, decimal
point, **X = column 3**, **Y = column 2**, **Z = column 4**, **date = column 1**; *Z values*: depths positive down;
*Vertical reference*: surface (no tide) until soundings are reduced.

`--start 2026-12-23T14:05 --end 2026-12-23T15:00`: UTC time range (either bound or both), added to the file name.

### `export --product` — research exports

```powershell
hydrobridge export <session folder> --product contacts-geojson            # written in the session folder
hydrobridge export <session folder> --product recipes --output D:\surveys\exports
hydrobridge export <session folder> --product csb --cc0 --start 2026-12-23T14:05
```

Same files as the “Exports” tab of the page. **HydroBridge sends nothing**: it only writes files. File names are the
same in every language.

| Product | File | Time range |
|---|---|---|
| `soundings` (default) | the CSV above | yes |
| `log-soundings` | `<session>_<log>_sondes.csv`, one per sonar log read with `--soundings` | yes |
| `mosaics` | `<session>_<log>_mosaique.tif`, one GeoTIFF per log read with `--mosaic` | no |
| `contacts-gpx` | `<session>_contacts.gpx` | yes |
| `contacts-geojson` | `<session>_contacts.geojson` (RFC 7946): a `Point` per contact and, if it has an outline, a `Polygon` with the same `id` (`part` = `point` / `outline`) | yes |
| `recipes` | `<session>_recettes.json`: how each product was made; no machine path, token or connection address | no |
| `csb` | `<session>_csb.geojson`, or with `--csv` `<session>_csb.csv` and `<session>_csb.json` | yes |

- Except for `soundings`, `--output` is a **folder**. Simulated session: every name ends in `_SIMULATION`.
- An outline that crosses itself keeps its vertices, reordered into a simple polygon; the GPX keeps the drawn order.
- **IHO CSB** (schema 3.1.0, revision 2024-04): valid soundings only, below the water surface; the others are counted.
  Soundings rejected in BathyView are still included. `--cc0` is required: you agree that the data enter the public
  domain (CC0 1.0) if you submit them. Organisation, contact address and prefix are set in the page and kept in
  `hydrobridge.json`, never in the raw files. The file shows where and when the vessel sailed: use `--start` and
  `--end` to leave out the harbour.

## `sonar` — align the time of a display log (T14c), side-scan mosaic (T14d), soundings (T14f)

```powershell
hydrobridge sonar <session folder> D:\surveys\Sonar0001.sl2                 # recipe in <session>\sonar
hydrobridge sonar <session folder> Sonar0001.sl2 Sonar0002.sl3
hydrobridge sonar <session folder> Sonar0001.sl2 --offset -3.5              # known offset, imposed
hydrobridge sonar <session folder> D:\surveys\R00012.DAT                    # Humminbird (folder R00012 next to it)
hydrobridge sonar <session folder> D:\surveys\Sonar001.RSD                  # Garmin
hydrobridge sonar <session folder> D:\surveys\Line001.xtf --mosaique         # XTF (or EdgeTech .jsf)
```

Logs read (T19f): Lowrance, Simrad, B&G (`.sl2`, `.sl3`); **Humminbird** (9xx, Helix, Solix, Onix): give the
`.DAT` file, the folder of the same name (pings `B000.SON` to `B004.SON` and their `.IDX` indexes) must be next to
it; **Garmin** `.RSD` (checksums verified). Recipe, mosaic, soundings and echogram are the same for all; the hash
and size in the recipe of a Humminbird log cover all its files. An incomplete log is reported by « remarque : … »
lines (missing side-scan side, index mismatch, reading stopped before the end of the file and why).

Survey side-scan sonar logs (T19g): **XTF** (`.xtf`) and **EdgeTech JSF** (`.jsf`). Time alignment by the track and
mosaic as for displays; no soundings or bottom attributes (these files give the height of the towfish above the
bottom, not a depth). The lowest-frequency side-scan pair makes the mosaic. Towed fish: the layback is not applied;
the mosaic with HydroBridge's navigation places the sonar at the fixed lever arm of `--levier` (right for a hull-mounted
sonar). These files give the **sensor** position (A-VALIDER Q63 b): track alignment uses the **ship** position when the
file has it (XTF; JSF without the "position interpolated" flag, whose position is the last one received by the
acquisition software); otherwise (JSF with that flag, XTF without ship position) it compares the sensor position with HydroBridge's track
carried to the transducer by the lever arm (`--levier`, otherwise the display of the registry; `--levier` is therefore
also accepted without `--mosaique`); with no known lever arm, alignment is done and the command warns "sensor
positions: alignment offset by the lever arm; give --lever-arm". The alignment lever arm is kept in the recipe
(`options.sensor_lever_arm_m`).

The display records its logs with **its own** clock; the command measures
how far it is from the GNSS time of the session recorded by HydroBridge, so that each ping can later be placed
with HydroBridge's navigation (side-scan mosaic, T14d). The **log and the raw files are never modified**: the
result is written to a **« sonar » recipe** `<session>\sonar\<log>.sonar.json` (`…_SIMULATION.sonar.json` for a
simulated session).

Methods, in order: (1) **depths** of the log against those of a sounder of the raw files (best: the display sends
its own depth on NMEA; a sounder placed elsewhere gives disagreeing windows and is rejected); (2) **track**: log
positions against HydroBridge's navigation; (3) **log time** as is, when the vessel did not move enough and the log
positions are within 10 m of the navigation (warning); (4) otherwise **fallback** to the log's own navigation,
with a warning. `--offset <s>` imposes the offset (GNSS time = log time + s); a warning is shown if the
measurement differs by more than 0.1 s (or its uncertainty).

The offset is measured over 30 s windows; the best line through the windows gives the offset and the **drift** of
the display clock (kept only when it stands out of the noise). **Quality**: 95 % uncertainty at both ends of the
log, and scatter of the windows around the line; a method is accepted with an uncertainty of at most 0.2 s and a
scatter of at most 0.1 s (A-VALIDER Q47). See the French page for the recipe keys. An existing recipe is only
replaced with `--replace`. Exit code 0 even on fallback; 1 if a log cannot be read.

### Side-scan mosaic: `--mosaic` (T14d)

```powershell
hydrobridge sonar <session folder> Sonar0001.sl2 --mosaic                         # lever arm from the registry
hydrobridge sonar <session folder> Sonar0001.sl2 --mosaic --lever-arm "-3.5,-0.4,3.7"
hydrobridge sonar <session folder> Sonar0001.sl2 --mosaic --pixel 0.25 --replace
```

Places every ping of the log's side-scan channel with **HydroBridge's navigation** at the aligned time: track
position (GNSS position point), **compass heading** (otherwise track), **roll and pitch**, **lever arm** of the
display's transducer; flat seabed assumed (ground range from slant range and height, water column dropped), like
BathyView's mosaic. The result is a **GeoTIFF** `<session>\sonar\<log>[_SIMULATION].mosaique.tif`, next to the
recipe: 8-bit grey levels (mosaic stretch mapped to 1–255, 0 = no data), extent in WGS84 degrees (EPSG:4326);
BathyView imports it like any imagery. The recipe gets a `mosaic` object (file, fingerprint, navigation, lever arm
and its source, cell size, placed pings, extent).

- **Alignment**: taken from the recipe already written for this log (checked: same session, same log); without a
  recipe it is done on the way; `--replace` redoes it and replaces recipe and mosaic.
- **Lever arm** (forward, starboard, down; m; from the session's GNSS position point): `--lever-arm "a;s;d"`
  (decimal comma) or `--lever-arm a,s,d` (decimal point); otherwise that of the **registry display** (T14g, see
  below); otherwise that of the registry sounder whose depths aligned the log (the display that sends its depth:
  same transducer); otherwise zero, with a warning (A-VALIDER Q48 d).
- **Cell size**: automatic (range / 400, from 0.1 to 1 m, widened above 25 million pixels); `--pixel <m>` imposes
  it (0.02 to 10 m).
- **Fallback** (alignment impossible, A-VALIDER Q46 g): the log's own navigation, antenna / transducer offset
  estimated on opposite lines as in BathyView, with a warning.

An existing mosaic is only replaced with `--replace`; `--lever-arm` and `--pixel` only go with `--mosaic`. Command
form, lever-arm setting, cell size and file names: A-VALIDER **Q48** (recommendations applied pending the answer).

### Soundings and bottom attributes: `--soundings` (T14f)

```powershell
hydrobridge sonar <session folder> Sonar0001.sl2 --soundings                       # lever arm from the registry
hydrobridge sonar <session folder> Sonar0001.sl2 --mosaic --soundings --lever-arm "-3.5,-0.4,3.7"
hydrobridge sonar <session folder> Sonar0001.sl2 --soundings --replace
```

Makes one sounding from each ping of the log's **primary** and **DownScan** channels: the display's depth, plus the
transducer immersion of the registry sounder that aligned the log, corrected for the lever arm rotated by the
attitude and for heave (same rule as the "direct" recipe); footprint position from **HydroBridge's navigation** at
the aligned time and the lever arm (same setting as `--mosaic`). Each sounding carries the **bottom attributes**
read from the ping's image (`libs/sonar`): `bi` (intensity, dB), `e1` (1st echo), `e2` (2nd echo, only when within
range); DownScan: `bi` only. A slope of the attributes with depth is corrected only when significant (`depth_slope`
step of the recipe). **Relative** values, to be compared for the same sounder and the same channel.

The result is a log `<session>\sonar\<log>[_SIMULATION].sondes.hbj` (contract C2 § 6; one stream per channel,
sensor `<log>/<channel>`), read by `tools/hbj.py` and imported by BathyView, which makes the "Bottom intensity" and
"Bottom hardness" layers from it. The recipe gets a `soundings` object (file, fingerprint, navigation, lever arm,
immersion, method, windows, slope per channel). The service and `replay --serve` send these soundings to BathyView
as streams of the session, with no option.

- **Transducer depth** (T14g): `--draft <m>` (0 to 50, decimal comma or point; with `--soundings` only), otherwise
  that of the registry display, otherwise that of the registry sounder that aligned the log. **Unknown**: depths
  below the transducer, soundings marked doubtful, with a warning.
- **Fallback** (alignment impossible): the log's position, with a warning.
- An existing soundings log is only replaced with `--replace` (new stream ids: BathyView replaces its layers).
  `--mosaic` and `--soundings` can go together; a reused recipe keeps what was already computed.

Command form, names, texts and BathyView layers: A-VALIDER **Q51** (recommendations accepted).

### Registry display: `--display`, `--config` (T14g)

```powershell
hydrobridge sonar <session folder> Sonar0001.sl2 --soundings                          # display linked to the aligning sounder
hydrobridge sonar <session folder> Sonar0001.sl2 --soundings --display "HDS 12" --draft 0.45
```

**Displays** are set in the web page (Settings, "Displays" section): name, sounder through which the display sends
its depth (optional), depth and lever arm of its transducer (empty box: unknown). `sonar` takes the display given by
`--display <name>` (with `--mosaic` or `--soundings`), otherwise the one linked to the aligning sounder, otherwise
the only display in the registry; displays are read from the session's raw registry, otherwise from the
configuration file (`--config <file>`, otherwise this machine's). A display without values takes those of the
aligning sounder. The output says where each value comes from:

```
  registry display: HDS 12 (configuration file)
  soundings: HydroBridge navigation, lever arm forward -3.40 m, starboard -0.40 m, down +3.60 m (registry display HDS 12)
  soundings: transducer depth 0.45 m (option --immersion), below the surface
```

The recipe (version 0.4) keeps the display (`display`), the source of each value and the log's path (`log.path`),
for the "Echogram" page. A-VALIDER **Q52**.

### Seabed classes: `--classes` (T19i)

```powershell
hydrobridge sonar <session folder> Line1.sl3 Line2.sl3 --classes 4
hydrobridge export <session folder> --product classes-tif          # or classes-csv (legend)
```

Sorts the seabed into 2 to 6 classes by echo strength and, for side-scan, texture, in 5 m cells. Logs from the same device, frequency and range are
classified together; others get classes of their own, **not comparable**. A new run replaces the previous result. Names are
given in the web page ("Echogram", "Seabed type").

⚠️ **Echo classes, not verified: this is not a seabed type.** Confirm with a sample or an image. Tried on **simulated logs
only**. Good to know:
- seabeds at very different depths: unreliable classes (67% of cells right from 6 to 20 m);
- uniform seabed: still split; classes a few tenths of a dB apart mean nothing;
- both cases give a warning, using thresholds set on simulated data;
- display setting changed during the survey: reported, never corrected.
