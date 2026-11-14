#!/bin/bash
# Build altrace (an OpenAL32.dll that logs a game's EFX calls and passes everything to OpenAL Soft) and record a
# run with it: audio-capture.sh's arguments, and the log lands beside the recording as <out>.altrace.log.
#
#   tools/dev/altrace/run.sh retail-exe 0 ../.cache/audio/trace-retail.wav "DM-Deck?NumPlay=1" -nohomedir
#   (AUDIO_WALK, AUDIO_EXEC and UT3_DISPLAY as for audio-capture.sh)
#
# The DLL exports what OpenAL Soft exports: every function is forwarded by the linker except the few it logs.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd); REPO=$(cd "$HERE/../../.." && pwd); W=$(dirname "$REPO")
source "$W/env.sh" > /dev/null 2>&1
SOFT=${AUDIO_SOFT_OAL:-/home/ion/WorkUnreal/engine-ut2004/build-windows/_deps/openalmingw-src/bin/Win32/soft_oal.dll}
OUT=$W/.cache/altrace; mkdir -p "$OUT"
# the export list of OpenAL Soft, as forwarders; the logged ones are the DLL's own
OWN='^(alGetProcAddress|alSourcei|alSourcef|alSource3i|alEffectf|alEffecti|alFilterf|alFilteri|alAuxiliaryEffectSlotf|alAuxiliaryEffectSloti)$'
{ echo "LIBRARY OpenAL32"; echo "EXPORTS"
  llvm-objdump -p "$SOFT" | awk '/Export Table/,0' | grep -E '^\s+[0-9]+\s+0x[0-9a-f]+\s+\S+' | awk '{print $3}' | grep -Ev "$OWN" | sed 's/.*/  & = soft_oal.&/'
  echo "$OWN" | tr -d '^$()' | tr '|' '\n' | sed 's/^/  /'; } > "$OUT/altrace.def"
X=$UT3_XWIN
clang-cl --target=i686-pc-windows-msvc /nologo /O1 /MT /imsvc "$X/crt/include" /imsvc "$X/sdk/include/ucrt" /imsvc "$X/sdk/include/um" /imsvc "$X/sdk/include/shared" \
  /c "$HERE/altrace.c" /Fo"$OUT/altrace.obj"
lld-link /nologo /dll /out:"$OUT/OpenAL32.dll" /def:"$OUT/altrace.def" "$OUT/altrace.obj" \
  /libpath:"$X/crt/lib/x86" /libpath:"$X/sdk/lib/ucrt/x86" /libpath:"$X/sdk/lib/um/x86" /manifest:no
TREE=$W/run/$1
cp "$SOFT" "$TREE/Binaries/soft_oal.dll"; rm -f "$TREE/Binaries/altrace.log"
AUDIO_SOFT_OAL=$OUT/OpenAL32.dll "$REPO/tools/dev/audio-capture.sh" "$@" || true
rm -f "$TREE/Binaries/soft_oal.dll"
WAV=$(mkdir -p "$(dirname "$3")" && cd "$(dirname "$3")" && pwd)/$(basename "$3")
mv "$TREE/Binaries/altrace.log" "${WAV%.wav}.altrace.log" && echo "${WAV%.wav}.altrace.log: $(wc -l < "${WAV%.wav}.altrace.log") lines"
