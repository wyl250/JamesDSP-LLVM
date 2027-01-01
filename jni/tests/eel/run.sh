#!/usr/bin/env bash
# bash run.sh [reference checkout]   # build and compare both runners with LLVM 23
# JIT_OBJS="/tmp/build/backend.o" bash run.sh   # reuse an existing backend
# REF_ONLY=1 runs the interpreter alone. OUT selects the build directory.
# BUILD_ONLY=1 skips execution. EEL_CASE selects cases by name substring.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
ref=$(realpath "${1:?Pass the reference checkout path}")/Main/libjamesdsp/jni
out=${OUT:-$(mktemp -d "${TMPDIR:-/tmp}/eel-host.XXXXXXXX")}
mkdir -p "$out"
TMPDIR=$(realpath "$out")
export TMPDIR
echo "Host runners in $TMPDIR"
source "$here/build-backend.sh"

build() (
    local target=$1 src=$2/jamesdsp/jdsp/Effects/eel2
    local dir=$TMPDIR/$target flags=(-std=gnu11) link=("$llvm_bin/clang") extra=()
    if [[ $target == jit ]]; then
        [[ -z ${EEL_GENERATED:-} ]] || flags+=(-I "$(realpath "$EEL_GENERATED")")
        flags+=(${JIT_CPPFLAGS:-} ${JIT_CFLAGS:-})
        link=("$llvm_bin/clang++" -rdynamic)
        if [[ -n ${JIT_OBJS:-} ]]; then
            extra=($JIT_OBJS)
        else
            build_backend "$dir"
            extra=("$dir/backend.o")
        fi
        extra+=("${llvm_libs[@]}")
    else
        # The unmodified reference passes uint64_t * to dr_flac instead of drflac_uint64 *.
        flags+=(-Wno-error=incompatible-pointer-types)
    fi
    mkdir -p "$dir"
    local sources=("$src"/{cpthread,fft,s_str,y.tab,nseel-compiler,nseel-ram}.c
                   "$src"/numericSys/{,*/}*.c "$here/runner.c")
    local objects=("${sources[@]##*/}")
    (cd "$dir" && printf '%s\0' "${sources[@]}" |
        xargs -0 -n1 -P "${JOBS:-6}" "$llvm_bin/clang" "${flags[@]}" -iquote "$src" -c)
    local built=("${objects[@]/#/$dir/}")
    "${link[@]}" "${built[@]/%.c/.o}" "${extra[@]}" -lm -pthread -o "$dir/runner"
)

build ref "$ref"
runners=("$TMPDIR/ref/runner")
if [[ ${REF_ONLY:-0} != 1 ]]; then
    build jit "$here/../.."
    runners+=("$TMPDIR/jit/runner")
fi
if [[ ${BUILD_ONLY:-0} != 1 ]]; then
    python3 "$here/check.py" "${runners[@]}"
    if [[ ${REF_ONLY:-0} != 1 && -z ${EEL_CASE:-} ]]; then
        python3 "$here/check_objects.py" "$TMPDIR/jit/runner"
    fi
fi
