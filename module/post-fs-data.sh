#!/system/bin/sh
root=${JDSP_ROOT:-}
cache=$root/data/vendor/audio/jamesdsp-eel
owner=1041:1005
if [ -s "${0%/*}/.audio-owner" ]; then read -r owner < "${0%/*}/.audio-owner"; fi

# Provision just the JIT cache. Unavailable storage only disables disk reuse.
if [ -d "$root/data/vendor/audio" ] && [ ! -L "$cache" ]; then
    mkdir -p "$cache" && chmod 0700 "$cache" && chown "$owner" "$cache" &&
        chcon u:object_r:vendor_audio_data_file:s0 "$cache"
fi

# Retire only legacy JamesDSP hooks that delete the manager when the module goes away.
for hook in "$root/data/adb/service.d/jdsp_app_handle.sh" "$root/data/adb/service.d/ainur_jamesdsp-uninstall.sh"; do
    if [ -f "$hook" ] && grep -q "ainur_jamesdsp" "$hook" &&
       grep -q "james[.]dsp" "$hook" && grep -q "uninstall " "$hook"; then
        rm -f "$hook"
    fi
done
