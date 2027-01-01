#!/system/bin/sh
# KernelSU native-only upgrade. Preserve the installed UI and existing XML.
SKIPUNZIP=1
live=/data/adb/modules/ainur_jamesdsp
[ "$MODPATH" = /data/adb/modules_update/ainur_jamesdsp ] || abort "Install as a KernelSU update"
[ "$(getprop ro.product.cpu.abi)" = arm64-v8a ] || abort "Requires arm64-v8a"
[ -f "$live/.AIDL" ] || abort "Existing JamesDSP AIDL module required"

ui_print "- Keeping installed JamesDSP app and audio configuration"
unzip -o "$ZIPFILE" module.prop JDSP_banner.png service.sh post-fs-data.sh aml.sh "system/vendor/lib64/*" -d "$MODPATH" >&2 || abort "Extraction failed"
mkdir -p "$MODPATH/logs" || abort "Cannot create logs"
for part in system vendor odm; do
    if [ -d "$live/$part/etc" ]; then
        dest="$MODPATH/system"
        [ "$part" = system ] || dest="$dest/$part"
        mkdir -p "$dest" && cp -R "$live/$part/etc" "$dest/" || abort "Cannot preserve $part/etc"
    fi
done
for item in .AIDL .apkorig .apkpbone JamesDSPManager.apk sepolicy.rule uninstall.sh; do
    if [ -f "$live/$item" ]; then
        cp -p "$live/$item" "$MODPATH/" || abort "Cannot preserve $item"
    fi
done
lib="$MODPATH/system/vendor/lib64"
set_perm_recursive "$MODPATH" 0 0 0755 0644
set_perm_recursive "$MODPATH/system/vendor" 0 0 0755 0644 u:object_r:vendor_file:s0
for part in vendor odm; do
    if [ -d "$MODPATH/system/$part/etc" ]; then
        set_perm_recursive "$MODPATH/system/$part/etc" 0 2000 0755 0644 u:object_r:vendor_configs_file:s0
    fi
done

# Refresh only the existing JamesDSP mirror. Never patch DT_NEEDED at boot.
mirror=/data/adb/modules/meta-overlayfs/mnt/ainur_jamesdsp/vendor/lib64
if [ -d "$mirror/soundfx" ]; then
    ui_print "- Refreshing JamesDSP native libraries in meta-overlayfs"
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
    rm -f "$mirror/libLLVM-14.so" "$mirror/libc++_shared.so" || abort "Stale JamesDSP NDK library"
fi
ui_print "- AIDL arm64 / platform libc++ / EEL JIT LLVM 23.1.8"
