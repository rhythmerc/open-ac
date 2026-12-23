#!/bin/sh
# SDL for the Quest app (android/README.md): SDL's development branch at the commit the engine pins for VR builds
# (engine/revisited-engine/cmake/Dependencies.cmake, GT3R_SDL_TAG under GT3R_XR), with the engine's patches for those
# builds (its cmake/patches: multiview render passes among them), into android/third_party/SDL-xr. That one tree gives
# both SDL's Java glue (org.libsdl.app) and the native library, so the two always match.
set -e
cd "$(dirname "$0")"
engine=../engine/revisited-engine
COMMIT=$(sed -n '/if(GT3R_XR)/,/endif()/s/.*set(GT3R_SDL_TAG \([0-9a-f]\{40\}\)).*/\1/p' "$engine/cmake/Dependencies.cmake")
if [ -z "$COMMIT" ]; then
  echo "Could not read SDL's commit from $engine/cmake/Dependencies.cmake (git submodule update --init?)" >&2
  exit 1
fi
if [ ! -d third_party/SDL-xr ]; then
  git init -q third_party/SDL-xr
  git -C third_party/SDL-xr fetch -q --depth 1 https://github.com/libsdl-org/SDL.git "$COMMIT"
  git -C third_party/SDL-xr checkout -q FETCH_HEAD
fi
patches="sdl-main-vulkan-amd-fullscreen.patch sdl-haptic-infinite.patch sdl-main-gpu-multiview.patch
         sdl-main-gpu-xr-foveation.patch sdl-main-gpu-render-area.patch sdl-main-gpu-timing.patch
         sdl-main-gpu-track-buffers.patch sdl-main-gpu-pipeline-cache.patch"
# The patches build on each other: when any has changed, all again on the commit as it is.
stamp=$(for patch in $patches; do cat "$engine/cmake/patches/$patch"; done | sha256sum | cut -d' ' -f1)
if [ "$(cat third_party/SDL-xr/.git/engine-patches 2>/dev/null)" != "$stamp" ]; then
  git -C third_party/SDL-xr checkout -q "$COMMIT" -- .
  for patch in $patches; do
    git -C third_party/SDL-xr apply --ignore-whitespace "$(pwd)/$engine/cmake/patches/$patch"
  done
  echo "$stamp" > third_party/SDL-xr/.git/engine-patches
fi
echo "SDL at $COMMIT with the engine's patches: android/third_party/SDL-xr"
