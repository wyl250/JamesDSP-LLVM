#include "ns-eel.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Single-threaded host. Each invocation starts with fresh VM and random state.
void NSEEL_HOSTSTUB_EnterMutex(void) {}
void NSEEL_HOSTSTUB_LeaveMutex(void) {}

// Compile identical code twice to catch accidental reuse of another VM's bindings.
static int interleave(void)
{
    NSEEL_VMCTX vm[2] = {NSEEL_VM_alloc(), NSEEL_VM_alloc()};
    NSEEL_CODEHANDLE code[2] = {NULL, NULL};
    int result = 2;
    for (int i = 0; i < 2; i++) {
        if (!vm[i]) goto done;
        *NSEEL_VM_regvar(vm[i], "step") = 1 + 2 * i;
        code[i] = NSEEL_code_compile(vm[i],
            "r=rand(1); total+=step; buf[0]+=step; sum=total+buf[0];", 0);
        if (!code[i]) goto done;
    }
    for (int n = 0; n < 4; n++) {
        int i = n % 2;
        NSEEL_code_execute(code[i]);
        printf("r%d=%.9g sum%d=%.9g\n", n, *NSEEL_VM_getvar(vm[i], "r"),
               n, *NSEEL_VM_getvar(vm[i], "sum"));
    }
    result = 0;
done:
    for (int i = 0; i < 2; i++) {
        if (code[i]) NSEEL_code_free(code[i]);
        if (vm[i]) NSEEL_VM_free(vm[i]);
    }
    return result;
}

// runner --compile code  (compile and free without running the script)
// runner samples init code [name=value ...] [output ...]
// Zero samples denotes a plain script, executed once without audio input.
int main(int argc, char **argv)
{
    // Standalone invocations should not populate the user's cache.
    setenv("JDSP_EEL_CACHE_DIR", "", 0);
    if (argc == 2 && !strcmp(argv[1], "--interleave")) {
        NSEEL_start();
        int status = interleave();
        NSEEL_quit();
        return status;
    }
    int compile_only = argc > 1 && !strcmp(argv[1], "--compile");
    if (compile_only ? argc != 3 : argc < 4) return 2;
    int samples = compile_only ? 0 : atoi(argv[1]), result = 2;
    NSEEL_CODEHANDLE init = NULL, code = NULL;
    NSEEL_start();
    NSEEL_VMCTX vm = NSEEL_VM_alloc();
    if (!vm) goto done;
    float *left = NSEEL_VM_regvar(vm, "spl0");
    float *right = NSEEL_VM_regvar(vm, "spl1");
    *NSEEL_VM_regvar(vm, "srate") = 48000;
    int i = 4;
    for (; i < argc; i++) {
        char *eq = strchr(argv[i], '=');
        if (!eq) break;
        *eq = 0;
        *NSEEL_VM_regvar(vm, argv[i]) = strtof(eq + 1, NULL);
    }
    if (!compile_only && *argv[2]) {
        init = NSEEL_code_compile_ex(vm, argv[2], 0, NSEEL_CODE_COMPILE_FLAG_COMMONFUNCS);
        if (!init) goto failed;
        NSEEL_code_execute(init);
    }
    code = NSEEL_code_compile(vm, compile_only ? argv[2] : argv[3], 0);
    if (!code) goto failed;
    if (compile_only) {
        result = 0;
        goto done;
    }
    if (!samples) NSEEL_code_execute(code);
    for (int frame = 1; frame <= samples; frame++) {
        *left = frame;
        *right = -frame;
        NSEEL_code_execute(code);
    }
    for (; i < argc; i++) {
        float *value = NSEEL_VM_getvar(vm, argv[i]);
        if (!value) {
            fprintf(stderr, "missing variable %s\n", argv[i]);
            goto done;
        }
        printf("%s=%.9g\n", argv[i], *value);
    }
    result = 0;
    goto done;
failed: {
        const char *error = NSEEL_code_getcodeerror(vm);
        if (error && *error) {
            fprintf(stderr, "%s\n", error);
            result = 1;  // Distinguish an actual compiler diagnostic from a host error.
        }
    }
done:
    if (code) NSEEL_code_free(code);
    if (init) NSEEL_code_free(init);
    if (vm) NSEEL_VM_free(vm);
    NSEEL_quit();
    return result;
}
