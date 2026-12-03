#!/bin/sh
# The Quest app on a headset over adb (android/README.md).
#   tools/quest.sh install                          the debug APK (android/app/build/outputs/apk/debug/app-debug.apk)
#   tools/quest.sh push <assettocorsa> <car> <track>  a car and a track of your install (and its surfaces.ini) to the app
#   tools/quest.sh run [arguments...]               starts the app: with arguments, they go to its args.txt; without,
#                                                   args.txt is removed (the first car on the first track)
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
  [ $# -eq 4 ] || { echo "usage: tools/quest.sh push <assettocorsa folder> <car> <track>" >&2; exit 2; }
  ac=$2
  adb shell mkdir -p "$DIR/assettocorsa/content/cars" "$DIR/assettocorsa/content/tracks" "$DIR/assettocorsa/system/data"
  adb push "$ac/system/data/surfaces.ini" "$DIR/assettocorsa/system/data/"
  adb push "$ac/content/cars/$3" "$DIR/assettocorsa/content/cars/"
  adb push "$ac/content/tracks/$4" "$DIR/assettocorsa/content/tracks/"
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
log)
  adb shell cat "$DIR/open-ac.log"
  adb logcat -d -s SDL:I | grep "headset:" | tail -20
  ;;
stop)
  adb shell am force-stop $PKG
  ;;
*)
  sed -n '2,10p' "$0" | sed 's/^# \{0,1\}//'
  exit 2
  ;;
esac
