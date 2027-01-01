/*
  Internal EEL2 compiler node declarations shared by private backends.
  Derived from nseel-compiler.c in the JamesDSP EEL2 source snapshot.
  Copyright (C) 2004-2013 Cockos Incorporated
  Copyright (C) 1999-2003 Nullsoft, Inc.
  This software is provided 'as-is', without any express or implied
  warranty. In no event will the authors be held liable for any damages
  arising from the use of this software. Permission is granted to anyone
  to use this software for any purpose, including commercial applications,
  and to alter it and redistribute it freely, subject to these restrictions:
  1. Do not misrepresent the origin; acknowledgment is appreciated.
  2. Altered source versions must be plainly marked and not misrepresented.
  3. Do not remove or alter this notice.
*/
#ifndef NSEEL_COMPILER_INTERNAL_H
#define NSEEL_COMPILER_INTERNAL_H
#include <stdint.h>
#include <stddef.h>
#include "nseel-ops-internal.h"
#define MAX_SUB_NAMESPACES 32
typedef struct {
    const char *namespacePathToThis;
    const char *subParmInfo[MAX_SUB_NAMESPACES];
} namespaceInformation;
#define OPCODE_IS_TRIVIAL(x) ((x)->opcodeType <= OPCODETYPE_VARPTRPTR)
enum {
    OPCODETYPE_DIRECTVALUE = 0,
    OPCODETYPE_DIRECTVALUE_TEMPSTRING,
    OPCODETYPE_VALUE_FROM_NAMESPACENAME,
    OPCODETYPE_VARPTR,
    OPCODETYPE_VARPTRPTR,
    OPCODETYPE_FUNC1,
    OPCODETYPE_FUNC2,
    OPCODETYPE_FUNC3,
    OPCODETYPE_FUNCX,
    OPCODETYPE_MOREPARAMS,
    OPCODETYPE_INVALID
};
typedef struct opcodeRec opcodeRec;
struct opcodeRec {
    int32_t opcodeType;
    int32_t fntype;
    void *fn;
    union {
        struct opcodeRec *parms[3];
        struct {
            float directValue;
            float *valuePtr;
        } dv;
    } parms;
    int32_t namespaceidx;
    const char *relname;
};

#ifdef __cplusplus
extern "C" {
#endif
typedef struct NSEEL_LLVMBuilder NSEEL_LLVMBuilder;
NSEEL_LLVMBuilder *NSEEL_LLVM_CreateBuilder(void *vmctx, const char *entry_symbol, char *error, size_t error_size);
int32_t NSEEL_LLVM_AddTopLevel(NSEEL_LLVMBuilder *builder, opcodeRec *op, char *error, size_t error_size);
int32_t NSEEL_LLVM_Finalize(NSEEL_LLVMBuilder *builder, char *error, size_t error_size);
int32_t NSEEL_LLVM_CreateJIT(NSEEL_LLVMBuilder *builder, char *error, size_t error_size);
void NSEEL_LLVM_SetCacheSource(NSEEL_LLVMBuilder *builder, const char *source, int32_t compile_flags);
void NSEEL_LLVM_Execute(NSEEL_LLVMBuilder *builder);
float *NSEEL_LLVM_ResolveVariable(void *vmctx, const char *name);
float *NSEEL_LLVM_ResolveRam(void *vmctx);
#define NSEEL_LLVM_BUILTIN_CONTEXT_NONE 0
#define NSEEL_LLVM_BUILTIN_CONTEXT_VM 1
#define NSEEL_LLVM_BUILTIN_CONTEXT_RAM 2
#define NSEEL_LLVM_BUILTIN_CONTEXT_RAND 3
#define NSEEL_LLVM_SLOT_RAM "!nseel.internal.ram"
typedef struct {
    const char *name;
    int32_t table_index;
    int32_t context_kind;
} NSEEL_LLVMBuiltinInfo;
int32_t NSEEL_LLVM_GetBuiltinInfo(void *function, const char **name, int32_t *parameter_count);
int32_t NSEEL_LLVM_GetBuiltinCallInfo(void *function, NSEEL_LLVMBuiltinInfo *info);
void *NSEEL_LLVM_BuiltinContext(void *vmctx, int32_t table_index);
uint32_t NSEEL_LLVM_GetNamespaceMask(opcodeRec *call);
int32_t NSEEL_LLVM_GetUserFunctionInfo(void *vmctx, opcodeRec *call, const char *caller_namespace, char *function_name, size_t function_name_size, char *function_namespace, size_t function_namespace_size, opcodeRec **body, int32_t *parameter_count, float ***local_storage, int32_t *local_count, int32_t *uses_namespaces, void **specialization_key);
float *NSEEL_LLVM_ResolveNamespacedVariable(void *vmctx, const char *caller_namespace, const char *relative_name, int32_t namespace_index, char *resolved_name, size_t resolved_name_size);
void NSEEL_LLVM_Destroy(NSEEL_LLVMBuilder *builder);
#ifdef __cplusplus
}
#endif
#endif
