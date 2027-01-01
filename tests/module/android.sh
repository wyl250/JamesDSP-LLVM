#!/bin/sh
# The harness links each Android command name to this script.
case "${0##*/}" in
    getprop)
        case "$1" in
            ro.product.cpu.abi|ro.product.cpu.abilist*) echo "$TEST_ABI" ;;
            ro.build.version.sdk) echo "$API" ;;
            ro.boot.product.hardware.sku|ro.boot.hardware.sku) echo demo ;;
            sys.boot_completed) echo 1 ;;
        esac ;;
    service)
        if [ "$1" = list ]; then
            case "$TEST_HAL" in
                aidl|list) echo "0 android.hardware.audio.effect.IFactory/default: [android.hardware.audio.effect.IFactory]" ;;
            esac
            exit 0
        fi
        [ "$*" = "check android.hardware.audio.effect.IFactory/default" ] || exit 1
        if [ "$TEST_HAL" = aidl ]; then
            echo "Service $2: found"
        else
            echo "Service $2: not found"
        fi ;;
    lshal)
        [ "$TEST_HAL" = hidl ] || exit 1
        pid=
        if [ -f "$JDSP_ROOT/proc/123/exe" ]; then pid=123; fi
        echo "android.hardware.audio.effect@7.0::IEffectsFactory/default $pid" ;;
    dumpsys)
        [ "$*" = "--pid android.hardware.audio.effect.IFactory/default" ] || exit 1
        [ -e "$JDSP_ROOT/proc/123/exe" ] || exit 1
        echo 123 ;;
    chcon)
        case "$*" in
            *meta-overlayfs*soundfx*) [ ! -f "$JDSP_ROOT/fail-label" ] || exit 1 ;;
        esac ;;
    chown) echo "$*" >> "$JDSP_ROOT/chown.log" ;;
    pm|cmd)
        if [ "${0##*/}" = cmd ]; then
            [ "$1" = package ] || exit 1
            shift
        fi
        printf "%s\n" "$*" >> "$JDSP_ROOT/pm.log"
        case "$1" in
            path|list)
                [ -f "$JDSP_ROOT/data/app/james.dsp/base.apk" ] || exit 1
                [ ! -f "$JDSP_ROOT/other-user" ] || exit 1
                if [ "$1" = path ]; then
                    echo "package:/data/app/james.dsp/base.apk"
                else
                    echo "package:james.dsp"
                fi ;;
            install)
                # Reproduce the two independent failures seen on Android 17.
                if [ -f /proc/self/fd/1 ] || [ -f /proc/self/fd/2 ]; then
                    echo "cmd: Failure calling service package: Failed transaction (2147483646)" >&2
                    exit 2
                fi
                [ "$*" = "install --user 0 -S $5" ] || { echo "Unknown option: $*" >&2; exit 1; }
                apk=$JDSP_ROOT/tmp/stream.apk
                cat > "$apk" || exit 1
                [ -s "$apk" ] && [ "$(wc -c < "$apk")" -eq "$5" ] || exit 1
                [ ! -f "$JDSP_ROOT/reject-install" ] || exit 1
                if [ -f "$JDSP_ROOT/data/app/james.dsp/base.apk" ]; then
                    echo "Failure [INSTALL_FAILED_UPDATE_INCOMPATIBLE: signatures do not match]" >&2
                    exit 1
                fi
                mkdir -p "$JDSP_ROOT/data/app/james.dsp" &&
                    mv "$apk" "$JDSP_ROOT/data/app/james.dsp/base.apk" || exit 1
                echo Success ;;
            *) exit 1 ;;
        esac ;;
    *) exit 1 ;;
esac
