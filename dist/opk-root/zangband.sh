#!/bin/sh
HERE="$(dirname "$0")"
cd "$HERE" || exit 1
export LD_LIBRARY_PATH="$HERE/libs:${LD_LIBRARY_PATH}"
export ANGBAND_PATH="$HERE/lib"
export SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-retrofw}"
export HOME="${HOME:-/home/retrofw}"

# Prefer external SD (/media/RETROFW/.zangband) for saves & prefs so saves stay
# writable and consistent even if internal /home/retrofw trips FAT read-only.
if [ -d /media/RETROFW ] && (: > /media/RETROFW/.zang_rw 2>/dev/null && rm -f /media/RETROFW/.zang_rw 2>/dev/null); then
  SAVE_ROOT="/media/RETROFW/.zangband"
  if [ ! -d "$SAVE_ROOT/save" ] && [ -d "${HOME}/.zangband" ]; then
    mkdir -p "$SAVE_ROOT" 2>/dev/null
    cp -r "${HOME}/.zangband"/* "$SAVE_ROOT"/ 2>/dev/null
    rm -f "$SAVE_ROOT/user/rf_display.cfg" 2>/dev/null
  fi
else
  SAVE_ROOT="${HOME}/.zangband"
fi

mkdir -p "$SAVE_ROOT/save" "$SAVE_ROOT/user" "$SAVE_ROOT/apex" \
         "$SAVE_ROOT/bone" "$SAVE_ROOT/data" 2>/dev/null

LOG="$SAVE_ROOT/launch.log"
if ! (: > "$LOG") 2>/dev/null; then
  LOG="/tmp/zangband.log"
fi

exec ./zangband.bin -msdl \
  -dsave="$SAVE_ROOT/save" \
  -duser="$SAVE_ROOT/user" \
  -dapex="$SAVE_ROOT/apex" \
  -dbone="$SAVE_ROOT/bone" \
  -ddata="$SAVE_ROOT/data" \
  "$@" 2>"$LOG"
