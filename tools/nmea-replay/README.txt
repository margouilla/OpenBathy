NMEA 0183 log replay (Windows 10 / 11, nothing to install)

1. Start HydroBridge. Its first connection "nmea" listens on UDP port 10110.
2. In OpenCPN, untick any connection that uses UDP port 10110.
3. Drop your log file onto replay-nmea.cmd.
   If Windows shows a warning, choose "Run" (or "More info", then "Run anyway").

The log is sent at normal speed to 127.0.0.1, port 10110. Ctrl+C stops it.
The window shows the depth sentences found and the sounder key to enter in
HydroBridge (Settings > Sounders), for example nmea/YD.

Accepted: NMEA 0183 sentences, one per line, alone or after a time or other
columns, including the text and CSV files of the OpenCPN VDR plugin.
The log must contain GPS time (RMC, GGA, GLL or ZDA).
NMEA 2000 logs are not supported.

Another address or port, from a command window:
  powershell -ExecutionPolicy Bypass -File replay-nmea.ps1 log.txt -Address 192.168.1.10 -Port 10110

Copyright (C) 2026 Marcaurelio Franzetti - GPL v2 or later
