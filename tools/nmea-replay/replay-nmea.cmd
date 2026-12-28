@echo off
rem OpenBathy - outil d'essai : lance replay-nmea.ps1 sur le journal depose sur ce fichier
rem Copyright (C) 2026 Marcaurelio Franzetti - SPDX-License-Identifier: GPL-2.0-or-later
title NMEA 0183 log replay
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0replay-nmea.ps1" "%~1"
echo.
pause
