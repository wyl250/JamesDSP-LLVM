#!/system/bin/sh
MODDIR=${0%/*}
pkg=james.dsp
apk=$MODDIR/JamesDSPManager.apk
log=$MODDIR/logs/manager.log

# Never replace another signer or an existing user installation.
if pm path --user 0 "$pkg" 2>/dev/null | grep -q "^package:"; then
    touch "$MODDIR/.manager-installed"
    exit 0
fi
[ -f "$MODDIR/.manager-installed" ] && exit 0
size=$(wc -c < "$apk") || exit 1
# Capture the result through a pipe. Binder may reject a module log file as stdout.
# With -S, Android reads stdin without a trailing dash (rejected on Android 17).
if result=$(pm install --user 0 -S "$size" < "$apk" 2>&1); then
    printf '%s\n' "$result" > "$log"
    touch "$MODDIR/.manager-installed"
else
    printf '%s\n' "$result" > "$log"
    echo "Manager install failed. Extract common/files/JamesDSPManager.apk from the ZIP and install it manually." >> "$log"
    exit 1
fi
