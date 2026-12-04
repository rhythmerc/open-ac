#!/bin/sh
# The Quest app on a headset over adb (android/README.md).
#   tools/quest.sh install                          the debug APK (android/app/build/outputs/apk/debug/app-debug.apk)
#   tools/quest.sh push <assettocorsa> <car> <track>  a car and a track of your install (and its surfaces.ini,
#                                                   weathers, cloud pictures, fonts, common sound bank and sound
#                                                   levels) to the app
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
  # adb push cannot make folders in an app's storage: the files go to /data/local/tmp, the shell copies them in.
  tmp=/data/local/tmp/openac-push
  adb shell rm -rf "$tmp"
  adb shell mkdir -p "$tmp/cars" "$tmp/tracks" "$DIR/assettocorsa/content/cars" "$DIR/assettocorsa/content/tracks" \
    "$DIR/assettocorsa/content/weather" "$DIR/assettocorsa/content/fonts" "$DIR/assettocorsa/content/sfx" \
    "$DIR/assettocorsa/content/texture/clouds" \
    "$DIR/assettocorsa/system/data" "$DIR/assettocorsa/cfg"
  adb push "$ac/system/data/surfaces.ini" "$tmp/"
  adb push "$ac/cfg/audio.ini" "$tmp/"
  adb shell mkdir -p "$tmp/sfx"
  adb push "$ac/content/sfx/common.bank" "$ac/content/sfx/GUIDs.txt" "$tmp/sfx/"
  adb push "$ac/content/fonts" "$tmp/"
  adb push "$ac/content/cars/$3" "$tmp/cars/"
  adb push "$ac/content/tracks/$4" "$tmp/tracks/"
  adb push "$ac/content/weather" "$tmp/"
  adb shell mkdir -p "$tmp/clouds"
  for f in "$ac"/content/texture/clouds/cloud*C.dds; do [ -f "$f" ] && adb push "$f" "$tmp/clouds/"; done
  adb shell "rm -rf '$DIR/assettocorsa/content/cars/$3' '$DIR/assettocorsa/content/tracks/$4' &&
    cp '$tmp/surfaces.ini' '$DIR/assettocorsa/system/data/' &&
    cp '$tmp/audio.ini' '$DIR/assettocorsa/cfg/' &&
    cp -r '$tmp/sfx/.' '$DIR/assettocorsa/content/sfx/' &&
    cp -r '$tmp/fonts/.' '$DIR/assettocorsa/content/fonts/' &&
    cp -r '$tmp/cars/$3' '$DIR/assettocorsa/content/cars/' &&
    cp -r '$tmp/tracks/$4' '$DIR/assettocorsa/content/tracks/' &&
    cp -r '$tmp/weather/.' '$DIR/assettocorsa/content/weather/' &&
    cp -r '$tmp/clouds/.' '$DIR/assettocorsa/content/texture/clouds/' && rm -rf '$tmp'"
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
