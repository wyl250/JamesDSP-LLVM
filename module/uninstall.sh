#!/system/bin/sh
# User presets, app data and the app itself belong to the user.
root=${JDSP_ROOT:-}
cache=$root/data/vendor/audio/jamesdsp-eel
if [ -d "$cache" ] && [ ! -L "$cache" ]; then
    rm -f "$cache"/*.o
    rmdir "$cache" 2>/dev/null || true
fi
