#!/bin/sh
# The Quest app on a headset over adb (android/README.md).
#   tools/quest.sh install                          the debug APK (android/app/build/outputs/apk/debug/app-debug.apk)
#   tools/quest.sh push <assettocorsa> <car or track>...  cars and tracks of your install, or of elsewhere by their
#                                                   folders (.../cars/<car>, .../tracks/<track>), to the app, and the
#                                                   install's surfaces.ini, weathers, cloud pictures, fonts, common
#                                                   sound bank and sound levels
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
  # adb push cannot make folders in an app's storage: the files go to /data/local/tmp, the shell copies them in.
  tmp=/data/local/tmp/openac-push
  adb shell rm -rf "$tmp"
  adb shell mkdir -p "$tmp" "$DIR/assettocorsa/content/cars" "$DIR/assettocorsa/content/tracks" \
    "$DIR/assettocorsa/content/weather" "$DIR/assettocorsa/content/fonts" "$DIR/assettocorsa/content/sfx" \
    "$DIR/assettocorsa/content/texture/clouds" \
    "$DIR/assettocorsa/system/data" "$DIR/assettocorsa/cfg"
  adb push "$ac/system/data/surfaces.ini" "$tmp/"
  adb push "$ac/cfg/audio.ini" "$tmp/"
  adb shell mkdir -p "$tmp/sfx"
  adb push "$ac/content/sfx/common.bank" "$ac/content/sfx/GUIDs.txt" "$tmp/sfx/"
  adb push "$ac/content/fonts" "$tmp/"
  adb push "$ac/content/weather" "$tmp/"
  adb shell mkdir -p "$tmp/clouds"
  for f in "$ac"/content/texture/clouds/cloud*C.dds; do [ -f "$f" ] && adb push "$f" "$tmp/clouds/"; done
  adb shell "cp '$tmp/surfaces.ini' '$DIR/assettocorsa/system/data/' &&
    cp '$tmp/audio.ini' '$DIR/assettocorsa/cfg/' &&
    cp -r '$tmp/sfx/.' '$DIR/assettocorsa/content/sfx/' &&
    cp -r '$tmp/fonts/.' '$DIR/assettocorsa/content/fonts/' &&
    cp -r '$tmp/weather/.' '$DIR/assettocorsa/content/weather/' &&
    cp -r '$tmp/clouds/.' '$DIR/assettocorsa/content/texture/clouds/' && rm -rf '$tmp'"
  for f in "$@"; do # one at a time: each is on the headset twice for a moment
    name=$(basename "$f")
    to=$DIR/assettocorsa/content/$(basename "$(dirname "$f")")
    adb shell mkdir -p "$tmp"
    adb push "$f" "$tmp/"
    adb shell "rm -rf '$to/$name' && cp -r '$tmp/$name' '$to/' && rm -rf '$tmp'"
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
  sed -n '2,13p' "$0" | sed 's/^# \{0,1\}//'
  exit 2
  ;;
esac
