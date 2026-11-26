#!/usr/bin/env bash
# The game on the Android emulator: the AVD ut3-emu (Android 11, x86_64, which runs ARM apps through its translator),
# with everything kept inside the work folder (<work>/.android). Every command goes through bin/capped.
#
#   tools/dev/android-emu.sh start [seconds]          boot the emulator, headless, host GPU (default: 4 hours)
#   tools/dev/android-emu.sh push <run tree>          the game folder to /sdcard/UT3 (Engine, UTGame's Config,
#                                                     CookedPC, Localization and Movies; no logs or caches)
#   tools/dev/android-emu.sh install <apk> [opts]     install (replacing) the app; --abi <abi> picks one of its ABIs
#   tools/dev/android-emu.sh internal                 /sdcard/UT3 copied into the app's internal storage, which the
#                                                     launcher then prefers (shared storage is slow to look files up in)
#   tools/dev/android-emu.sh run <seconds> <out dir> [engine command line...]
#                                                     start the game through the launcher, keep logcat and the
#                                                     game's log in <out dir>, a screenshot at the end, then stop it
#   tools/dev/android-emu.sh shot <file.png>          a screenshot now
#   tools/dev/android-emu.sh stop                     stop the app and the emulator
#
# The ABI an app runs as is the one its APK holds (an APK with arm64-v8a only runs translated). An install with --abi
# pins the app to that ABI: an APK without it is then refused ("Error deriving application ABI") until the app is
# uninstalled, which removes the internal copy too (internal makes it again).
set -u
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
work=$(cd "$repo/.." && pwd)
sdk=${ANDROID_SDK_ROOT:-/usr/lib/android-sdk}
export ANDROID_SDK_ROOT=$sdk
export ANDROID_USER_HOME=$work/.android ANDROID_EMULATOR_HOME=$work/.android ANDROID_AVD_HOME=$work/.android/avd
port=${UT3_EMU_PORT:-5570}
serial=emulator-$port
adb=("$sdk/platform-tools/adb" -s "$serial")
pkg=com.ut3.android
device_root=/sdcard/UT3

die() { echo "android-emu: $*" >&2; exit 1; }

wait_boot() {
    "${adb[@]}" wait-for-device || return 1
    for _ in $(seq 1 180); do
        [ "$("${adb[@]}" shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" = 1 ] && return 0
        sleep 2
    done
    return 1
}

case "${1:-}" in
start)
    secs=${2:-14400}
    "${adb[@]}" get-state >/dev/null 2>&1 && { echo "already running: $serial"; exit 0; }
    # (headless; the host's GPU through the emulator's GLES translator: SwiftShader, the other choice, draws wrong)
    "$work/bin/capped" 10G "$secs" -- "$sdk/emulator/emulator" -avd ut3-emu -port "$port" -gpu host -no-window \
        -no-audio -no-boot-anim -no-snapshot -no-metrics > "$work/.cache/scratch/emulator-$port.log" 2>&1 &
    wait_boot || die "the emulator did not boot (log: .cache/scratch/emulator-$port.log)"
    "${adb[@]}" shell settings put global window_animation_scale 0
    "${adb[@]}" shell settings put global transition_animation_scale 0
    echo "booted: $serial"
    ;;
push)
    tree=${2:?run tree}
    [ -f "$tree/UTGame/CookedPC/Engine.u" ] || [ -L "$tree/UTGame/CookedPC/Engine.u" ] || die "$tree is no game folder"
    "${adb[@]}" shell "mkdir -p $device_root/Binaries" || exit 1
    parts=(Engine UTGame/Config UTGame/CookedPC UTGame/Localization)
    [ -d "$tree/UTGame/Movies" ] && parts+=(UTGame/Movies)
    # Only the files missing there or with another size or time: overwriting through shared storage's FUSE layer
    # runs at tens of kilobytes a second, new files at megabytes.
    scratch=$work/.cache/scratch/android-push.$$
    export LC_ALL=C
    "${adb[@]}" shell "cd $device_root && find ${parts[*]} -type f -exec stat -c '%s %Y %n' {} + 2>/dev/null" \
        | tr -d '\r' | sort > "$scratch.have"
    (cd "$tree" && find -L "${parts[@]}" -type f -exec stat -L -c '%s %Y %n' {} +) | sort > "$scratch.want"
    comm -13 "$scratch.have" "$scratch.want" | cut -d' ' -f3- > "$scratch.todo"
    echo "$(wc -l < "$scratch.todo") of $(wc -l < "$scratch.want") files to send"
    head -n 5 "$scratch.todo"
    # (each with adb push, the run trees' links followed here: one tar stream through adb exec-in stalled on the
    # retail folder, twice, and adb's own file transfer is faster)
    failed=0
    while IFS= read -r rel; do
        timeout 600 "${adb[@]}" push "$(readlink -f "$tree/$rel")" "$device_root/$rel" >/dev/null 2>&1 \
            || { echo "not sent: $rel"; failed=1; }
    done < "$scratch.todo"
    [ "$failed" = 0 ] || { rm -f "$scratch".*; die "push failed"; }
    rm -f "$scratch".*
    "${adb[@]}" shell "du -sh $device_root" | tr -d '\r'
    ;;
internal)
    # The game folder of /sdcard/UT3 copied into the app's internal storage, as the launcher's "Copy to internal
    # storage" makes it (ext4: shared storage is a FUSE file system on which each file lookup is slow). Needs the
    # app installed and the emulator's root shell.
    "${adb[@]}" root >/dev/null && sleep 2 && "${adb[@]}" wait-for-device
    dir=/data/data/$pkg/files/UT3
    uid=$("${adb[@]}" shell stat -c %u /data/data/$pkg | tr -d '\r')
    [ -n "$uid" ] || die "the app is not installed"
    "${adb[@]}" shell "rm -rf $dir && mkdir -p $dir && cp -r $device_root/. $dir/ && chown -R $uid:$uid /data/data/$pkg/files && restorecon -R /data/data/$pkg/files && du -sh $dir" | tr -d '\r'
    ;;
install)
    apk=${2:?apk}; shift 2
    # (further options go to adb install: --abi armeabi-v7a runs a multi-ABI APK as that ABI)
    "${adb[@]}" install -r -g "$@" "$apk" || exit 1
    # (All files access, which the launcher would ask the user for: the game folder is /sdcard/UT3)
    "${adb[@]}" shell appops set --uid "$pkg" MANAGE_EXTERNAL_STORAGE allow
    ;;
run)
    secs=${2:?seconds}; out=${3:?out dir}; shift 3
    mkdir -p "$out"
    "${adb[@]}" shell am force-stop "$pkg"
    "${adb[@]}" logcat -c
    "${adb[@]}" logcat -v time > "$out/logcat.txt" 2>&1 &
    logpid=$!
    # (UT3_EMU_STORAGE=internal|external: which game folder, the launcher's last choice without it)
    "${adb[@]}" shell am start -n "$pkg/.MainActivity" --es "$pkg.ARGS" "'$*'" \
        ${UT3_EMU_STORAGE:+--es $pkg.STORAGE_MODE $UT3_EMU_STORAGE} >/dev/null
    # (the launcher's countdown starts the game after ten seconds)
    sleep "$((secs + 10))"
    "${adb[@]}" exec-out screencap -p > "$out/end.png"
    "${adb[@]}" shell am force-stop "$pkg"
    sleep 1
    kill "$logpid" 2>/dev/null
    "${adb[@]}" pull "$device_root/UTGame/Logs/Launch.log" "$out/Launch.log" >/dev/null 2>&1
    grep -E "[VDIWEF]/(UT3|UT3-stdio|UT3Bridge|DEBUG|libc|AndroidRuntime|SDL) *\(" "$out/logcat.txt" > "$out/game.txt"
    echo "$out: $(wc -l < "$out/game.txt") game lines, $(grep -c "Fatal signal\|=== Critical\|appError" "$out/game.txt") crash lines"
    ;;
shot)
    "${adb[@]}" exec-out screencap -p > "${2:?file}"
    ;;
stop)
    "${adb[@]}" shell am force-stop "$pkg" 2>/dev/null
    "${adb[@]}" emu kill 2>/dev/null
    ;;
*)
    sed -n '2,15p' "$0"; exit 2
    ;;
esac
