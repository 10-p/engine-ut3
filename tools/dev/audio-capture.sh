#!/bin/bash
# Record what a build plays: the game runs with OpenAL Soft's wave writer as its audio device, which mixes as any
# other device does and writes the result to a file instead of a sound card. Nothing is heard and no sound server
# is touched. Compare two recordings with audio-compare.py.
#
#   tools/dev/audio-capture.sh <run-tree> <seconds> <out.wav> [url] [switches...]
#   tools/dev/audio-capture.sh ut3-retail-linux 40 ../.cache/audio/linux-frontend.wav
#   AUDIO_EXEC=pin.txt tools/dev/audio-capture.sh ut3-retail-ref 40 ../.cache/audio/win-deck.wav \
#       "DM-Deck?SpectatorOnly=1?NumPlay=0" -exec=pin.txt
#   tools/dev/audio-capture.sh retail-exe 40 ../.cache/audio/retail-deck.wav "DM-Deck?SpectatorOnly=1?NumPlay=0" -nohomedir
#   AUDIO_WALK=fire.walk tools/dev/audio-capture.sh ut3-retail-linux 0 ../.cache/audio/linux-fire.wav "DM-Deck?NumPlay=1"
#
# AUDIO_WALK names a walk (ui-walk.sh) to play instead of letting the game run for <seconds>: keys and clicks at
# fixed times, for the sounds a player makes. The recording then ends with the walk, so two sides are compared
# over their ends (audio-compare.py --tail).
# A Linux tree (Binaries/UT3) uses the system's OpenAL Soft. A Windows tree runs under wine and needs OpenAL Soft's
# Win32 DLL (AUDIO_SOFT_OAL, default the one engine-ut2004's Windows build fetched): it is copied beside the exe as
# OpenAL32.dll for the run. A tree that has something there already (retail's: a link to Creative's router, which
# plays through DirectSound) gets it back afterwards, and so does the device name in the tree's UTEngine.ini.
# The recording is stereo, 44100 Hz, 16 bits, without HRTF, on every side, so that sides can be compared.
# UT3_DISPLAY: the display the game draws on (default the private X server, :97).
set -u
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
[ $# -ge 3 ] || { sed -n '2,21p' "$0"; exit 2; }
NAME=$1; TREE=$W/run/$1; SECS=$2; OUTWAV=$(mkdir -p "$(dirname "$3")" && cd "$(dirname "$3")" && pwd)/$(basename "$3"); shift 3
URL=(); case ${1:-} in -*|"") ;; *) URL=("$1"); shift ;; esac
[ -d "$TREE/Binaries" ] || { echo "no run tree $TREE"; exit 2; }
[ -n "${AUDIO_EXEC:-}" ] && cp "$AUDIO_EXEC" "$TREE/Binaries/"
export DISPLAY=${UT3_DISPLAY:-:97}; unset WAYLAND_DISPLAY
[ "$DISPLAY" = ":0" ] || "$W/bin/xvfb-up.sh" "$DISPLAY"
CONF=${OUTWAV%.wav}.alsoft.conf; LOG=${OUTWAV%.wav}.log
rm -f "$OUTWAV"
# (UT3_MOVIES=1: with movies; any switch containing "nomovie" leaves the engine without a movie player)
NOMOVIES=(-nomoviestartup); [ "${UT3_MOVIES:-0}" = 1 ] && NOMOVIES=()
ARGS=("${URL[@]}" -windowed -unattended -nopause "${NOMOVIES[@]}" "$@")
export ALSOFT_DRIVERS=wave ALSOFT_LOGLEVEL=2
# the game for <seconds>, or a walk with the sound on
play() {
  if [ -n "${AUDIO_WALK:-}" ]; then
    UT3_SOUND=1 "$W/bin/capped" 6G 600 -- "$REPO/tools/dev/ui-walk.sh" "$NAME" "${OUTWAV%.wav}.walk" "$AUDIO_WALK" "${URL[@]}" "$@" > "$LOG" 2>&1
  else
    ( cd "$TREE/Binaries" && "$W/bin/capped" 6G $((SECS + 60)) -- timeout -s TERM "$SECS" "${GAME[@]}" "${ARGS[@]}" > "$LOG" 2>&1 )
  fi
}

if [ -x "$TREE/Binaries/UT3" ] && [ ! -e "$TREE/Binaries/UT3.exe" ]; then
  printf '[general]\ndrivers = wave\nchannels = stereo\nfrequency = 44100\nsample-type = int16\nstereo-encoding = basic\n[wave]\nfile = %s\n' "$OUTWAV" > "$CONF"
  export ALSOFT_CONF=$CONF HOME=$W/.native-home
  GAME=(./UT3); play "$@"
else
  SOFT=${AUDIO_SOFT_OAL:-/home/ion/WorkUnreal/engine-ut2004/build-windows/_deps/openalmingw-src/bin/Win32/soft_oal.dll}
  [ -f "$SOFT" ] || { echo "no OpenAL Soft DLL at $SOFT (AUDIO_SOFT_OAL)"; exit 2; }
  DLL=$TREE/Binaries/OpenAL32.dll; KEPT=$TREE/Binaries/OpenAL32.dll.kept
  # (a link is moved aside, never written through)
  [ -e "$DLL" ] || [ -L "$DLL" ] && mv "$DLL" "$KEPT"
  cp "$SOFT" "$DLL"
  printf '[general]\ndrivers = wave\nchannels = stereo\nfrequency = 44100\nsample-type = int16\nstereo-encoding = basic\n[wave]\nfile = Z:%s\n' "$OUTWAV" > "$CONF"
  export ALSOFT_CONF="Z:$CONF" HOME=$W/.wine-home WINEPREFIX=${UT3_WINEPREFIX:-$W/.wine-prefix} WINEDEBUG=-all
  export WINEDLLOVERRIDES="mscoree,mshtml=;winedbg.exe=d;d3dx9_35,d3dx10_35=n,b;openal32=n"
  # Retail's exe gives up when the device its ini names is not there (ours takes the default): name OpenAL Soft's.
  INI=$TREE/UTGame/Config/UTEngine.ini; NAMED=0
  if [ -f "$INI" ] && [ ! -L "$INI" ] && grep -q '^DeviceName=Generic Software' "$INI"; then
    sed -i 's/^DeviceName=Generic Software/DeviceName=OpenAL Soft/' "$INI"; NAMED=1
  fi
  GAME=(wine UT3.exe); play "$@"
  /usr/lib/x86_64-linux-gnu/wine/wineserver -k 2>/dev/null
  [ $NAMED = 1 ] && sed -i 's/^DeviceName=OpenAL Soft/DeviceName=Generic Software/' "$INI"
  rm -f "$DLL"; [ -e "$KEPT" ] || [ -L "$KEPT" ] && mv "$KEPT" "$DLL"
fi
cp "$TREE/UTGame/Logs/Launch.log" "${OUTWAV%.wav}.Launch.log" 2>/dev/null
[ -s "$OUTWAV" ] || { echo "nothing was recorded: see $LOG"; exit 1; }
python3 "$REPO/tools/dev/audio-compare.py" "$OUTWAV"
