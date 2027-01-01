/*
  Nullsoft Expression Evaluator Library (NS-EEL)
  Copyright (C) 1999-2003 Nullsoft, Inc.
  ns-eel-int.h: internal code definition header.
  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.
  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:
  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
*/
#ifndef __NS_EELINT_H__
#define __NS_EELINT_H__
#include "eelCommon.h"
#ifdef __cplusplus
extern "C" {
#endif
#include "nseel-ops-internal.h"
#define YYSTYPE opcodeRec *
typedef struct opcodeRec opcodeRec;
typedef struct _codeHandleFunctionRec
{
  struct _codeHandleFunctionRec *next; // main linked list (only used for high level functions)
  struct _codeHandleFunctionRec *derivedCopies; // separate linked list, head being the main function, other copies being derived versions
  opcodeRec *opcodes;
  NSEEL_CODEHANDLE owner;
  int32_t num_params;
  // local storage's first items are the parameters, then locals. Note that the opcodes will reference localstorage[] via VARPTRPTR, but
  // the values localstorage[x] points are reallocated from context-to-context, if it is a common function.
  // separately allocated list of pointers, the contents of the list should be zeroed on context changes if a common function
  // note that when making variations on a function (context), it is shared, but since it is zeroed on context changes, it is context-local
  int32_t localstorage_size;
  float **localstorage;
  int32_t usesNamespaces;
  uint32_t parameterAsNamespaceMask;
  char fname[NSEEL_MAX_FUNCSIG_NAME+1];
} _codeHandleFunctionRec;
#define LLB_DSIZE (65536-64)
typedef struct _llBlock {
  struct _llBlock *next;
  int32_t sizeused;
  char block[LLB_DSIZE];
} llBlock;
typedef struct {
  llBlock *blocks_data;
  struct NSEEL_LLVMBuilder *builder;
  NSEEL_VMCTX common_vm;
  int32_t code_stats[4];
} codeHandleType;
#include "s_str.h"
typedef struct
{
	int32_t slot, inuse;
	void **memRegion;
	char *type;
} eel_builtin_memRegion;
#define MAX_CMD_LEN 8192
#define HISTORY_COUNT 15000
#include "cpthread.h"
enum thread_state
{
	EEL_IDLE,
	EEL_WORKING,
	EEL_GET_OFF_FROM_WORK
};
typedef struct
{
	enum thread_state state;
	pthread_cond_t work_cond;
	pthread_mutex_t work_mtx;
	pthread_cond_t boss_cond;
	NSEEL_CODEHANDLE codePtr;
	pthread_t threadID;
} abstractThreads;
typedef struct
{
	pthread_mutex_t globalLocker;
  pthread_mutex_t compile_mutex;
  const char *(*func_check)(const char *fn_name, void *user); // return error message if not permitted
  void *func_check_user;
  float **varTable_Values;
  char   ***varTable_Names;
  int32_t varTable_numBlocks;
  int32_t errVar,gotEndOfInput;
  opcodeRec *result;
  char last_error_string[256];
  void *scanner;
  const char *rdbuf_start, *rdbuf, *rdbuf_end;
  llBlock *tmpblocks_head, // used while compiling, and freed after compiling
          *blocks_head_data, // used while compiling, transferred to code context
          *pblocks; // persistent blocks, stores data used by varTable_Names, varTable_Values, etc.
  _codeHandleFunctionRec *functions_local, *functions_common;
  // state used while generating functions
  int32_t isSharedFunctions;
  int32_t function_usesNamespaces;
  int32_t function_globalFlag; // set if restrict globals to function_localTable_Names[2]
  // [0] is parameter+local symbols (combined space)
  // [1] is symbols which get implied "this." if used
  // [2] is globals permitted
  int32_t function_localTable_Size[3]; // for parameters only
  char **function_localTable_Names[3]; // lists of pointers
  float **function_localTable_ValuePtrs;
  const char *function_curName; // name of current function
  float (*onString)(void *caller_this, eelStringSegmentRec *list);
  float ram_state[NSEEL_RAM_ITEMSPERBLOCK];
  uint32_t rand_state[625];
  void *caller_this;
  eel_builtin_memRegion *region_context;
  char printfbuf[20000];
} compileContext;
#define NSEEL_VARS_PER_BLOCK 64
#define NSEEL_NPARAMS_FLAG_CONST 0x80000
typedef struct
{
  int32_t refcnt;
  char isreg;
} varNameHdr;
opcodeRec *nseel_createCompiledValue(compileContext *ctx, float value);
opcodeRec *nseel_createCompiledValuePtr(compileContext *ctx, float *addrValue, const char *namestr);
opcodeRec *nseel_createMoreParametersOpcode(compileContext *ctx, opcodeRec *code1, opcodeRec *code2);
opcodeRec *nseel_createSimpleCompiledFunction(compileContext *ctx, int32_t fn, int32_t np, opcodeRec *code1, opcodeRec *code2);
opcodeRec *nseel_createMemoryAccess(compileContext *ctx, opcodeRec *code1, opcodeRec *code2);
opcodeRec *nseel_createIfElse(compileContext *ctx, opcodeRec *code1, opcodeRec *code2, opcodeRec *code3);
opcodeRec *nseel_createFunctionByName(compileContext *ctx, const char *name, int32_t np, opcodeRec *code1, opcodeRec *code2, opcodeRec *code3);
// converts a generic identifier (VARPTR) opcode into either an actual variable reference (parmcnt = -1),
// or if parmcnt >= 0, to a function call (see nseel_setCompiledFunctionCallParameters())
opcodeRec *nseel_resolve_named_symbol(compileContext *ctx, opcodeRec *rec, int32_t parmcnt, int32_t *errOut);
// sets parameters and calculates parameter count for opcode, and calls nseel_resolve_named_symbol() with the right
// parameter count
opcodeRec *nseel_setCompiledFunctionCallParameters(compileContext *ctx, opcodeRec *fn, opcodeRec *code1, opcodeRec *code2, opcodeRec *code3, opcodeRec *postCode, int32_t *errOut);
// errOut will be set if return NULL:
// -1 if postCode set when not wanted (i.e. not while())
// 0 if func not found,
// 1 if function requires 2+ parameters but was given more
// 2 if function needs more parameters
// 4 if function requires 1 parameter but was given more
eelStringSegmentRec *nseel_createStringSegmentRec(compileContext *ctx, const char *str, int32_t len);
opcodeRec *nseel_eelMakeOpcodeFromStringSegments(compileContext *ctx, eelStringSegmentRec *rec);
float *nseel_int_register_var(compileContext *ctx, const char *name, int32_t isReg, const char **namePtrOut);
_codeHandleFunctionRec *eel_createFunctionNamespacedInstance(compileContext *ctx, _codeHandleFunctionRec *fr, const char *nameptr);
// nseel_simple_tokenizer will return comments as tokens if state is non-NULL
const char *nseel_simple_tokenizer(const char **ptr, const char *endptr, int32_t *lenOut, int32_t *state);
int32_t nseel_filter_escaped_string(char *outbuf, int32_t outbuf_sz, const char *rdptr, size_t rdptr_size, char delim_char); // returns length used, minus NUL char
opcodeRec *nseel_translate(compileContext *ctx, const char *tmp, size_t tmplen); // tmplen=0 for nul-term
#define __NSEEL_RAMAlloc(pblocks, w) (pblocks + w)
float * NSEEL_CGEN_CALL __NSEEL_RAM_MemSet(float *blocks,float *dest, float *v, float *lenptr);
float * NSEEL_CGEN_CALL __NSEEL_RAM_MemCpy(float *blocks,float *dest, float *src, float *lenptr);
float *dataSectionToRamDisk(void *opaque, size_t len);
extern float NSEEL_CGEN_CALL nseel_int_rand(void *state, float amplitude);
#ifdef __cplusplus
}
#endif
#endif//__NS_EELINT_H__
