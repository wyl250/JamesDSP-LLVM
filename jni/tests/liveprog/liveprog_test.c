// Host integration test. Link with --wrap=NSEEL_code_compile to pause before @sample.
#include "../../jamesdsp/jdsp/jdsp_header.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static JamesDSPLib dsp;
static float left, right;
static pthread_barrier_t pauseLoad;

NSEEL_CODEHANDLE __real_NSEEL_code_compile(NSEEL_VMCTX, const char *, int32_t);
NSEEL_CODEHANDLE __wrap_NSEEL_code_compile(NSEEL_VMCTX vm, const char *source, int32_t offset)
{
	if (!strcmp(source, "spl0 += initialized;"))
	{
		float *initialized = NSEEL_VM_getvar(vm, "initialized");
		assert(initialized && *initialized == 48000);
		pthread_barrier_wait(&pauseLoad);
		pthread_barrier_wait(&pauseLoad);
	}
	return __real_NSEEL_code_compile(vm, source, offset);
}

static void *load(void *data)
{
	assert(LiveProgStringParser(&dsp, data) == 1);
	return NULL;
}

static void *destroy(void *data)
{
	LiveProgDestructor(data);
	return NULL;
}

static void process(float expectedLeft, float expectedRight)
{
	assert(pthread_mutex_trylock(&dsp.m_in_processing) == 0);
	left = 1;
	right = 2;
	if (dsp.liveprogEnabled)
		LiveProgProcess(&dsp, 1);
	pthread_mutex_unlock(&dsp.m_in_processing);
	assert(left == expectedLeft && right == expectedRight);
}

int main(void)
{
	NSEEL_start();
	assert(pthread_mutex_init(&dsp.m_in_processing, NULL) == 0);
	dsp.isMutexSuccess = 1;
	dsp.fs = 48000;
	dsp.tmpBuffer[0] = &left;
	dsp.tmpBuffer[1] = &right;
	LiveProgConstructor(&dsp);
	LiveProgEnable(&dsp);
	process(1, 2);
	assert(LiveProgStringParser(&dsp, "@init\nfunction inc(x) (x+1); n=0;\n@sample\nn=inc(n); spl0+=n; spl1-=n;") == 1);
	process(2, 1);
	NSEEL_VMCTX original = dsp.eel.vm;
	assert(LiveProgStringParser(&dsp, "@sample\nspl0=1;") == 0);
	assert(LiveProgStringParser(&dsp, "@init\nx=1;") == -2);
	assert(LiveProgStringParser(&dsp, "@init\nx=(;\n@sample\nspl0=1;") == -1);
	assert(LiveProgStringParser(&dsp, "@init\nn=99;\n@sample\nspl0=(;") == -3);
	assert(LiveProgStringParser(&dsp, "@init\nt=ThreadInit(\"v=1;\");\n@sample\nspl0=(;") == -3);
	assert(NSEEL_getstats()[4] == 2);
	assert(dsp.eel.vm == original);
	process(3, 0);

	assert(pthread_barrier_init(&pauseLoad, NULL, 2) == 0);
	pthread_t thread;
	char next[] = "@sample\nspl0 += initialized;\n@init\ninitialized=srate;";
	assert(pthread_create(&thread, NULL, load, next) == 0);
	pthread_barrier_wait(&pauseLoad);
	process(4, -1);
	LiveProgDisable(&dsp);
	pthread_barrier_wait(&pauseLoad);
	assert(pthread_join(thread, NULL) == 0);
	process(1, 2);
	LiveProgEnable(&dsp);
	process(48001, 2);

	assert(LiveProgStringParser(&dsp, "@init\neval(\"gain=3;\");\n@sample\nspl0*=gain; spl1*=gain;") == 1);
	process(3, 6);
	char worker[] = "@init\nt=ThreadInit(\"function addtwo(x) (x+2); value=5;\");\n"
	                "@sample\nThreadCreate(t); ThreadJoin(t); spl0=addtwo(value);";
	assert(pthread_create(&thread, NULL, load, worker) == 0);
	assert(pthread_join(thread, NULL) == 0);
	process(7, 2);

	// The loader must finish before teardown can release its instance.
	pthread_t teardown;
	assert(pthread_create(&thread, NULL, load, next) == 0);
	pthread_barrier_wait(&pauseLoad);
	assert(pthread_create(&teardown, NULL, destroy, &dsp) == 0);
	pthread_barrier_wait(&pauseLoad);
	assert(pthread_join(thread, NULL) == 0);
	assert(pthread_join(teardown, NULL) == 0);
	assert(pthread_barrier_destroy(&pauseLoad) == 0);
	assert(!dsp.eel.vm && !dsp.liveprogEnabled);
	assert(NSEEL_getstats()[4] == 0);
	assert(pthread_mutex_destroy(&dsp.m_in_processing) == 0);
	NSEEL_quit();
	puts("LiveProg tests passed");
	return 0;
}
