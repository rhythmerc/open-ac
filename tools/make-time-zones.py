#!/usr/bin/env python3
"""Writes src/openac/light/time_zones_table.inc: every IANA time zone (the tz database's, public domain, as this
Python has it) with its offset from UTC on 20 March at noon UTC, in minutes: the offset Custom Shaders Patch's sun is
placed with (measured: docs/LIGHTING.md "The sun's place"). Run again when the tz database changes:

    python3 tools/make-time-zones.py
"""
import datetime, os, zoneinfo

YEAR = 2026
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "openac", "light", "time_zones_table.inc")

at = datetime.datetime(YEAR, 3, 20, 12, tzinfo=datetime.timezone.utc)
rows = []
for name in sorted(zoneinfo.available_timezones()):
    off = at.astimezone(zoneinfo.ZoneInfo(name)).utcoffset()
    rows.append(f'    {{"{name}", {int(off.total_seconds() // 60)}}},\n')
with open(OUT, "w") as f:
    f.write(f"// Made by tools/make-time-zones.py: each IANA time zone's offset from UTC on 20 March {YEAR} (minutes).\n")
    f.writelines(rows)
print(f"{len(rows)} zones -> {os.path.normpath(OUT)}")
