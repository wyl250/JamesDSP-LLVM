#include "../jdsp_header.h"
#include "eel2/jit_debug.h"
#include <stdlib.h>
#include <string.h>

void NSEEL_HOSTSTUB_EnterMutex(void) { }
void NSEEL_HOSTSTUB_LeaveMutex(void) { }

static void LiveProgRelease(LiveProg *pg)
{
	// Join VM workers before freeing the common functions on which they depend.
	NSEEL_VM_freevars(pg->vm);
	NSEEL_code_free(pg->codehandleProcess);
	NSEEL_code_free(pg->codehandleInit);
	NSEEL_VM_free(pg->vm);
}

void LiveProgConstructor(JamesDSPLib *jdsp)
{
	jdsp->eel = (LiveProg){0};
	jdsp->liveprogEnabled = 0;
	jdsp->liveprogReady = pthread_mutex_init(&jdsp->liveprogLoadMutex, NULL) == 0;
	JIT_TRACE("debug2 instance=%p constructed ready=%d", (void *)jdsp, jdsp->liveprogReady);
}

void LiveProgDestructor(JamesDSPLib *jdsp)
{
	if (!jdsp->liveprogReady)
		return;
	pthread_mutex_lock(&jdsp->liveprogLoadMutex);
	jdsp_lock(jdsp);
	LiveProg retired = jdsp->eel;
	jdsp->eel = (LiveProg){0};
	jdsp->liveprogEnabled = 0;
	jdsp_unlock(jdsp);
	LiveProgRelease(&retired);
	pthread_mutex_unlock(&jdsp->liveprogLoadMutex);
	pthread_mutex_destroy(&jdsp->liveprogLoadMutex);
	jdsp->liveprogReady = 0;
}

void LiveProgEnable(JamesDSPLib *jdsp)
{
	jdsp_lock(jdsp);
	if (jdsp->eel.vmFs)
		*jdsp->eel.vmFs = jdsp->fs;
	jdsp->liveprogEnabled = 1;
	jdsp_unlock(jdsp);
}

void LiveProgDisable(JamesDSPLib *jdsp)
{
	jdsp_lock(jdsp);
	jdsp->liveprogEnabled = 0;
	jdsp_unlock(jdsp);
}

static int LiveProgBuildCandidate(LiveProg *pg, float fs, const char *init, const char *sample)
{
	JIT_TRACE("candidate rate=%.0f init=%zu sample=%zu", (double)fs, strlen(init), strlen(sample));
	pg->vm = NSEEL_VM_alloc();
	if (!pg->vm)
		return -1;
	pg->vmFs = NSEEL_VM_regvar(pg->vm, "srate");
	pg->input1 = NSEEL_VM_regvar(pg->vm, "spl0");
	pg->input2 = NSEEL_VM_regvar(pg->vm, "spl1");
	if (!pg->vmFs || !pg->input1 || !pg->input2)
		return -1;
	*pg->vmFs = fs;
	pg->codehandleInit = NSEEL_code_compile_ex(pg->vm, init, 0, NSEEL_CODE_COMPILE_FLAG_COMMONFUNCS);
	if (!pg->codehandleInit) {
		JIT_TRACE("@init compile failed: %.180s", NSEEL_code_getcodeerror(pg->vm) ?: "unknown");
		return -1;
	}
	JIT_TRACE("@init executing");
	// @init may compile additional functions needed by @sample.
	NSEEL_code_execute(pg->codehandleInit);
	JIT_TRACE("@init done, compiling @sample");
	pg->codehandleProcess = NSEEL_code_compile(pg->vm, sample, 0);
	if (!pg->codehandleProcess) {
		JIT_TRACE("@sample compile failed: %.180s", NSEEL_code_getcodeerror(pg->vm) ?: "unknown");
		return -3;
	}
	pg->compileSucessfully = 1;
	return 1;
}

int LiveProgLoadCode(JamesDSPLib *jdsp, char *codeTextInit, char *codeTextProcess)
{
	if (!jdsp->liveprogReady)
		return -1;
	LiveProg candidate = {0};
	pthread_mutex_lock(&jdsp->liveprogLoadMutex);
	int result = LiveProgBuildCandidate(&candidate, jdsp->fs, codeTextInit, codeTextProcess);
	if (result == 1)
	{
		jdsp_lock(jdsp);
		LiveProg retired = jdsp->eel;
		jdsp->eel = candidate;
		JIT_TRACE("instance=%p published enabled=%d", (void *)jdsp, jdsp->liveprogEnabled);
		jdsp_unlock(jdsp);
		LiveProgRelease(&retired);
	}
	else
		LiveProgRelease(&candidate);
	pthread_mutex_unlock(&jdsp->liveprogLoadMutex);
	return result;
}

const char* checkErrorCode(int errCode)
{
	switch (errCode)
	{
	case 0:
		return "@init section not found";
	case -1:
		return "Syntax error at @init section";
	case -2:
		return "@sample section not found";
	case -3:
		return "Syntax error at @sample section";
	default:
		return "No syntax errors detected";
	}
}

int LiveProgStringParser(JamesDSPLib *jdsp, char *eelCode)
{
	char *init = strstr(eelCode, "@init");
	if (!init)
		return 0;
	char *sample = strstr(eelCode, "@sample");
	if (!sample)
		return -2;
	if (!init[5])
		return -1;
	if (!sample[7])
		return -3;

	// Keep the original one-character separators and accept either section order.
	char *first = init < sample ? init + 6 : sample + 8;
	char *end = init < sample ? sample : init;
	if (end <= first)
		return init < sample ? -1 : -3;
	size_t len = (size_t)(end - first - 1);
	char *copy = (char *)malloc(len + 1);
	if (!copy)
		return -1;
	memcpy(copy, first, len);
	copy[len] = 0;
	int result = init < sample ? LiveProgLoadCode(jdsp, copy, sample + 8)
	                           : LiveProgLoadCode(jdsp, init + 6, copy);
	free(copy);
	return result;
}

void LiveProgProcess(JamesDSPLib *jdsp, size_t n)
{
	LiveProg *eel = &jdsp->eel;
	if (eel->compileSucessfully)
	{
		int probe = eel->debugBlocks < 256;
		int signal = 0, changed = 0;
		for (size_t i = 0; i < n; i++)
		{
			*eel->input1 = jdsp->tmpBuffer[0][i];
			*eel->input2 = jdsp->tmpBuffer[1][i];
			NSEEL_code_execute(eel->codehandleProcess);
			if (probe) {
				signal |= jdsp->tmpBuffer[0][i] != 0 || jdsp->tmpBuffer[1][i] != 0;
				changed |= *eel->input1 != jdsp->tmpBuffer[0][i] || *eel->input2 != jdsp->tmpBuffer[1][i];
			}
			jdsp->tmpBuffer[0][i] = (float)*eel->input1;
			jdsp->tmpBuffer[1][i] = (float)*eel->input2;
		}
		if (probe && (++eel->debugBlocks == 1 || changed || eel->debugBlocks == 256)) {
			JIT_TRACE("instance=%p block=%u frames=%zu input=%d changed=%d", (void *)jdsp, eel->debugBlocks, n, signal, changed);
			if (changed) eel->debugBlocks = 256;
		}
	}
}
