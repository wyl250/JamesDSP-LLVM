#!/system/bin/sh
MODDIR=${0%/*}
root=${JDSP_ROOT:-}
vendor=$MODDIR/vendor
[ -d "$vendor" ] || vendor=$MODDIR/system/vendor
lib=$vendor/lib64
mounted=false

# Some devices expose a separate soundfx directory inside an audio APEX.
mount_effect() {
    local target=$1 work=$MODDIR/effect_mount$1
    [ -d "$target" ] || return 0
    cmp -s "$lib/soundfx/libjamesdsp.so" "$target/libjamesdsp.so" && return 0
    mkdir -p "$work" || return 1
    cp -af "$target/." "$work/" || return 1
    rm -f "$work/libjamesdsp.so"
    cp "$lib/soundfx/libjamesdsp.so" "$work/" &&
        chcon -R --reference="$target" "$work" &&
        mount -o bind "$work" "$target" && mounted=true
}

# A mount provider must supply the runtime before the effect is loaded.
if ! cmp -s "$lib/libLLVM-23.so" "$root/vendor/lib64/libLLVM-23.so"; then
    echo "LLVM runtime not mounted. Check the KernelSU mount provider." > "$MODDIR/logs/mount.log"
    exit 1
fi
mount_effect "$root/vendor/lib64/soundfx"
for dir in "$root"/apex/*/lib64/soundfx; do mount_effect "$dir"; done

for part in vendor odm system; do
    dir=$MODDIR/$part
    [ -d "$dir/etc" ] || dir=$MODDIR/system/$part
    [ -d "$dir/etc" ] || continue
    for file in $(find "$dir/etc" -type f \( -name "*audio_effects*.xml" -o -name "*audio_effects*.conf" \)); do
        target=$root/$part/${file#"$dir/"}
        if [ -f "$target" ] && ! cmp -s "$file" "$target"; then
            mount -o bind "$file" "$target" && mounted=true
        fi
    done
done
if [ "$mounted" = true ]; then killall -q audioserver; fi
if [ "$(getprop ro.audio.ignore_effects)" = true ]; then resetprop ro.audio.ignore_effects false; fi
