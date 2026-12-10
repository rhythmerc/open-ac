#!/bin/sh
# The Quest app on a headset over adb (android/README.md).
#   tools/quest.sh install                          the debug APK (android/app/build/outputs/apk/debug/app-debug.apk)
#   tools/quest.sh push <assettocorsa> <car or track>...  cars and tracks of your install, or of elsewhere by their
#                                                   folders (.../cars/<car>, .../tracks/<track>), to the headset's
#                                                   open-ac folder (/sdcard/Documents/open-ac), and the install's
#                                                   surfaces.ini, weathers, cloud pictures, fonts, common sound bank,
#                                                   sound levels and drivers (the five the cars name, each with its _B
#                                                   level: docs/formats/assetto_corsa.md "The driver") to the app's
#                                                   storage
#   tools/quest.sh launcher                         opens the launcher, as the app's icon does
#   tools/quest.sh run [arguments...]               starts a drive without the launcher: with arguments, they go to
#                                                   args.txt; without, args.txt is removed (the first car on the
#                                                   first track)
#   tools/quest.sh log                              the app's open-ac.log, then its frame times from logcat
#   tools/quest.sh stop
set -e
cd "$(dirname "$0")/.."
PKG=org.openac.app
DIR=/sdcard/Android/data/$PKG/files
GAME=$DIR/assettocorsa
LIB=/sdcard/Documents/open-ac
case "$1" in
install)
  adb install -r android/app/build/outputs/apk/debug/app-debug.apk
  ;;
push)
  [ $# -ge 3 ] || { echo "usage: tools/quest.sh push <assettocorsa folder> <car or track>..." >&2; exit 2; }
  ac=$2
  shift 2
  # Each name to its folder, all looked up before anything is sent.
  n=$#
  while [ "$n" -gt 0 ]; do
    f=
    for at in "$ac/content/cars/$1" "$ac/content/tracks/$1" "${1%/}"; do [ -z "$f" ] && [ -d "$at" ] && f=$at; done
    case "$f" in
    */cars/* | */tracks/*) ;;
    *) echo "$1: no car or track" >&2; exit 2 ;;
    esac
    shift
    set -- "$@" "$f"
    n=$((n - 1))
  done
  # The game's own files in the app's storage (adb push cannot make folders there: by way of /data/local/tmp, the
  # shell copies them in); the cars and tracks in the open-ac folder, which the app reads by the access the player
  # gives it once.
  tmp=/data/local/tmp/openac-push
  adb shell rm -rf "$tmp"
  adb shell mkdir -p "$tmp/sfx" "$tmp/clouds" "$tmp/driver" "$GAME/content/weather" "$GAME/content/fonts" "$GAME/content/sfx" \
    "$GAME/content/texture/clouds" "$GAME/content/driver" "$GAME/system/data" "$GAME/cfg" "$LIB/cars" "$LIB/tracks"
  adb push "$ac/system/data/surfaces.ini" "$ac/cfg/audio.ini" "$ac/content/fonts" "$ac/content/weather" "$tmp/"
  adb push "$ac/content/sfx/common.bank" "$ac/content/sfx/GUIDs.txt" "$tmp/sfx/"
  for f in "$ac"/content/texture/clouds/cloud*C.dds; do [ -f "$f" ] && adb push "$f" "$tmp/clouds/"; done
  for d in driver driver_no_HANS driver_60 driver_70 driver_80; do
    for f in "$ac/content/driver/$d.kn5" "$ac/content/driver/${d}_B.kn5"; do [ -f "$f" ] && adb push "$f" "$tmp/driver/"; done
  done
  adb shell "cp '$tmp/surfaces.ini' '$GAME/system/data/' &&
    cp '$tmp/audio.ini' '$GAME/cfg/' &&
    cp -r '$tmp/sfx/.' '$GAME/content/sfx/' &&
    cp -r '$tmp/fonts/.' '$GAME/content/fonts/' &&
    cp -r '$tmp/weather/.' '$GAME/content/weather/' &&
    cp -r '$tmp/clouds/.' '$GAME/content/texture/clouds/' &&
    cp -r '$tmp/driver/.' '$GAME/content/driver/' && rm -rf '$tmp'"
  adb shell touch "$LIB/.nomedia" # (the skins' pictures kept out of the headset's gallery)
  for f in "$@"; do
    to=$LIB/$(basename "$(dirname "$f")")
    adb shell rm -rf "$to/$(basename "$f")"
    adb push "$f" "$to/"
  done
  ;;
run)
  shift
  adb shell am force-stop $PKG
  if [ $# -gt 0 ]; then
    tmp=$(mktemp)
    for a in "$@"; do printf '%s\n' "$a" >> "$tmp"; done
    adb push "$tmp" "$DIR/args.txt" > /dev/null
    rm -f "$tmp"
  else
    adb shell rm -f "$DIR/args.txt"
  fi
  adb shell am start -n $PKG/.OpenAcActivity
  ;;
launcher)
  adb shell am force-stop $PKG
  adb shell am start -n $PKG/.LauncherActivity
  ;;
log)
  adb shell cat "$DIR/open-ac.log"
  adb logcat -d -s SDL:I | grep "headset:" | tail -20
  ;;
stop)
  adb shell am force-stop $PKG
  ;;
*)
  sed -n '2,14p' "$0" | sed 's/^# \{0,1\}//'
  exit 2
  ;;
esac
