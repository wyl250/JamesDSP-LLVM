#!/system/bin/sh
SKIPUNZIP=1
root=${JDSP_ROOT:-}
live=$root/data/adb/modules/ainur_jamesdsp
[ "$MODPATH" = "$root/data/adb/modules_update/ainur_jamesdsp" ] || abort "Install from KernelSU Manager"
[ "$(getprop ro.product.cpu.abi)" = arm64-v8a ] || abort "Requires arm64-v8a"

# Query the running effect factory. The OS version alone does not identify the HAL.
factory=android.hardware.audio.effect.IFactory/default
if service check "$factory" 2>/dev/null | grep -q ": found" ||
   service list 2>/dev/null | grep -Fq "$factory:"; then
    backend=aidl
    pid=$(dumpsys --pid "$factory" 2>/dev/null | head -n 1)
    for dep in android.hardware.audio.effect-V2 android.hardware.audio.common-V3 android.media.audio.common.types-V3; do
        [ -f "$root/vendor/lib64/$dep-ndk.so" ] || [ -f "$root/odm/lib64/$dep-ndk.so" ] || abort "Missing $dep-ndk.so"
    done
else
    hal=$(lshal -i -p --neat 2>/dev/null | awk '/android[.]hardware[.]audio[.]effect@.*::IEffectsFactory\/default/ {print; exit}')
    [ -n "$hal" ] || abort "No supported audio effect factory found"
    backend=hidl
    pid=$(echo "$hal" | awk '{print $2}')
fi
case "$pid" in
    ""|*[!0-9]*) pid= ;;
esac
exe=$root/proc/$pid/exe
if [ -z "$pid" ] || [ ! -r "$exe" ]; then
    for bin in "$root"/vendor/bin/hw/android.hardware.audio.service*; do
        [ -f "$bin" ] && exe=$bin && break
    done
fi
if [ -r "$exe" ]; then
    bits=$(od -An -tu1 -j4 -N1 "$exe" | tr -d " ")
    [ "$bits" != 1 ] || abort "The audio effect service is 32-bit"
elif [ "$backend" = hidl ] && [ -d "$root/vendor/lib/soundfx" ] && [ ! -d "$root/vendor/lib64/soundfx" ]; then
    abort "No 64-bit audio effects directory"
fi
ui_print "- JamesDSP LLVM 23 / $backend / arm64"

unzip -o "$ZIPFILE" module.prop JDSP_banner.png service.sh post-fs-data.sh boot-completed.sh uninstall.sh sepolicy.rule common/audio.awk common/files/JamesDSPManager.apk common/files/arm64/libLLVM-23.so "common/files/arm64/$backend/libjamesdsp.so" -d "$MODPATH" >&2 || abort "Incomplete module archive"
payload=$MODPATH/common/files
lib=$MODPATH/system/vendor/lib64
mkdir -p "$lib/soundfx" "$MODPATH/logs" || abort "Cannot create module directories"
mv "$payload/arm64/$backend/libjamesdsp.so" "$lib/soundfx/" &&
    mv "$payload/arm64/libLLVM-23.so" "$lib/" &&
    mv "$payload/JamesDSPManager.apk" "$MODPATH/" || abort "Missing payload"
if [ "$backend" = aidl ]; then touch "$MODPATH/.AIDL"; fi
if [ -n "$pid" ] && [ -r "$root/proc/$pid/status" ]; then
    awk '/^Uid:/{u=$3} /^Gid:/{g=$3} END{if (u>0 && g>0) print u ":" g}' \
        "$root/proc/$pid/status" > "$MODPATH/.audio-owner"
fi

# Existing module configs win over the mounted view on upgrades.
registered=0
for part in vendor odm system; do
    dest=$MODPATH/system
    [ "$part" = system ] || dest=$dest/$part
    for src in "$live/$part" "$live/system/$part" "$root/$part"; do
        [ -d "$src/etc" ] || continue
        find "$src/etc" -type f \( -name "*audio_effects*.xml" -o -name "*audio_effects*.conf" \) > "$MODPATH/common/configs"
        while IFS= read -r file; do
            format=${file##*.}
            [ "$format" = conf ] && [ "$backend" = aidl ] && continue
            target=$dest/${file#"$src/"}
            [ -e "$target" ] && continue
            mkdir -p "${target%/*}" || abort "Cannot stage $file"
            if awk -v backend="$backend" -v format="$format" -f "$MODPATH/common/audio.awk" "$file" > "$target"; then
                registered=$((registered + 1))
            else
                rm -f "$target"
            fi
        done < "$MODPATH/common/configs"
    done
done
[ "$registered" -gt 0 ] || abort "No compatible audio_effects configuration"
ui_print "- Registered JamesDSP in $registered configuration(s)"
rm -rf "$MODPATH/common"

set_perm_recursive "$MODPATH" 0 0 0755 0644 u:object_r:system_file:s0
set_perm_recursive "$MODPATH/system/vendor" 0 0 0755 0644 u:object_r:vendor_file:s0
for part in vendor odm; do
    if [ -d "$MODPATH/system/$part/etc" ]; then
        set_perm_recursive "$MODPATH/system/$part/etc" 0 2000 0755 0644 u:object_r:vendor_configs_file:s0
    fi
done
chmod 0755 "$MODPATH"/*.sh

# Keep the KernelSU meta-overlayfs mirror in sync during upgrades.
mirror=$root/data/adb/modules/meta-overlayfs/mnt/ainur_jamesdsp/vendor/lib64
if [ -d "$mirror/soundfx" ]; then
    for file in libLLVM-23.so soundfx/libjamesdsp.so; do
        tmp="$mirror/$file.jdsp.$$"
        cp "$lib/$file" "$tmp" && cmp -s "$lib/$file" "$tmp" &&
            chmod 0644 "$tmp" && chcon u:object_r:vendor_file:s0 "$tmp" || {
                rm -f "$mirror/libLLVM-23.so.jdsp.$$" "$mirror/soundfx/libjamesdsp.so.jdsp.$$"
                abort "Failed to stage $file"
            }
    done
    for file in libLLVM-23.so soundfx/libjamesdsp.so; do
        mv -f "$mirror/$file.jdsp.$$" "$mirror/$file" || abort "Failed to replace $file"
    done
    rm -f "$mirror/libLLVM-14.so" "$mirror/libc++_shared.so"
fi
ui_print "- Reboot to activate. Existing JamesDSP app data will be kept."
