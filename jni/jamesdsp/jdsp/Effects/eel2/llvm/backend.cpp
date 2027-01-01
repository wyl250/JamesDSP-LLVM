#include "../nseel-compiler-internal.h"
#include <llvm/ExecutionEngine/ExecutionEngine.h>
#include <llvm/ExecutionEngine/MCJIT.h>
#include <llvm/ExecutionEngine/SectionMemoryManager.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Bitcode/BitcodeReader.h>
#include <llvm/Linker/Linker.h>
#if defined(__ANDROID__) && defined(__aarch64__)
#include <sys/auxv.h>
#include <asm/hwcap.h>
#endif
#include <llvm/TargetParser/Host.h>
#include <llvm/Support/DynamicLibrary.h>
#include <llvm/IR/BasicBlock.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Intrinsics.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Bitcode/BitcodeWriter.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/ADT/StringMap.h>
#include <llvm/TargetParser/Triple.h>
#include <llvm/Config/llvm-config.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Target/TargetMachine.h>
#include <cstdio>
#include <math.h>
#include <memory>
#include <string>

#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "eel-builtins.h"
#include "../jit_debug.h"
#include "cache.h"

using NSEEL_LLVMEntryPoint = void (*)(float **slots);
struct NSEEL_LLVMBuilder {
    void *vmctx = nullptr;
    std::unique_ptr<llvm::LLVMContext> context;
    std::unique_ptr<llvm::Module> module;
    llvm::Function *entry = nullptr;
    llvm::BasicBlock *entryBlock = nullptr;
    llvm::IRBuilder<> *ir = nullptr;
    std::unique_ptr<llvm::ExecutionEngine> engine;

    std::unique_ptr<llvm::Module> builtins;
    std::unordered_map<float *, size_t> slotIds;
    std::vector<float *> slots;
    std::unordered_map<void *, llvm::Function *> userFunctions[2];
    std::unordered_set<void *> functionsInProgress;
    std::unordered_map<float **, llvm::Value *> activeLocalSlots;
    llvm::Value *activeSlotTable = nullptr;
    std::string activeNamespace;
    uint64_t nextUserFunctionId = 0;
    std::vector<std::string> slotNames;
    std::string targetTriple;
    std::string entryName = "eel_process";
    std::string cacheSource;
    int32_t cacheCompileFlags = 0;
    NSEEL_LLVMEntryPoint function = nullptr;
    bool finalized = false;
};

namespace {
std::string runtimeTargetTriple() {
#if defined(__ANDROID__) && defined(__aarch64__)
    return "aarch64-unknown-linux-android";
#elif defined(__ANDROID__) && defined(__arm__)
    return "armv7-unknown-linux-androideabi";
#elif defined(__ANDROID__) && defined(__x86_64__)
    return "x86_64-unknown-linux-android";
#elif defined(__ANDROID__) && defined(__i386__)
    return "i686-unknown-linux-android";
#else
    return llvm::sys::getProcessTriple();
#endif
}

void setError(char *out, size_t size, const std::string &message) {
    if (!out || !size) return;
    snprintf(out, size, "%s", message.c_str());
}
bool initializeJitTarget() {
#if defined(__aarch64__)
    LLVMInitializeAArch64TargetInfo();
    LLVMInitializeAArch64Target();
    LLVMInitializeAArch64TargetMC();
    LLVMInitializeAArch64AsmPrinter();
#elif defined(__arm__)
    LLVMInitializeARMTargetInfo();
    LLVMInitializeARMTarget();
    LLVMInitializeARMTargetMC();
    LLVMInitializeARMAsmPrinter();
#elif defined(__i386__) || defined(__x86_64__)
    LLVMInitializeX86TargetInfo();
    LLVMInitializeX86Target();
    LLVMInitializeX86TargetMC();
    LLVMInitializeX86AsmPrinter();
    LLVMInitializeX86AsmParser();
#else
    return false;
#endif
    return true;
}
llvm::Value *emitValue(NSEEL_LLVMBuilder *builder, opcodeRec *node, std::string &error);
llvm::Value *emitLValue(NSEEL_LLVMBuilder *builder, opcodeRec *node, std::string &error);
llvm::Value *emitMinMax(NSEEL_LLVMBuilder *builder, opcodeRec *node, bool wantPointer, std::string &error);
llvm::Value *emitBuiltinCall(NSEEL_LLVMBuilder *builder, opcodeRec *node, const NSEEL_LLVMBuiltinInfo &info, bool wantPointer, std::string &error);
llvm::Value *slotAddressForPointer(NSEEL_LLVMBuilder *builder, float *address, const std::string &name, std::string &error) {
    if (!address) { error = "could not resolve EEL storage slot"; return nullptr; }
    auto found = builder->slotIds.find(address);
    size_t index;
    if (found == builder->slotIds.end()) {
        index = builder->slots.size();
        builder->slotIds.emplace(address, index);
        builder->slots.push_back(address);
        builder->slotNames.push_back(name);
    } else index = found->second;
    llvm::Type *floatPtr = builder->ir->getPtrTy();
    llvm::Value *slotIndex = llvm::ConstantInt::get(llvm::Type::getInt64Ty(*builder->context), index);
    llvm::Value *slotPtr = builder->ir->CreateInBoundsGEP(floatPtr, builder->activeSlotTable ? builder->activeSlotTable : builder->entry->getArg(0), slotIndex, "slot.ptr");
    return builder->ir->CreateLoad(floatPtr, slotPtr, name + ".ptr");
}
llvm::Value *slotAddress(NSEEL_LLVMBuilder *builder, opcodeRec *node, std::string &error) {
    if (!node->relname || (!node->relname[0] && node->opcodeType == OPCODETYPE_VARPTR)) {
        error = "LLVM backend cannot resolve an unnamed variable"; return nullptr;
    }
    if (node->opcodeType == OPCODETYPE_VARPTR)
        return slotAddressForPointer(builder, NSEEL_LLVM_ResolveVariable(builder->vmctx, node->relname), node->relname, error);
    if (node->opcodeType == OPCODETYPE_VALUE_FROM_NAMESPACENAME) {
        char resolved[2049] = {0};
        const int32_t namespaceIndex = node->opcodeType == OPCODETYPE_VARPTR ? -1 : node->namespaceidx;
        float *address = NSEEL_LLVM_ResolveNamespacedVariable(builder->vmctx, builder->activeNamespace.c_str(), node->relname, namespaceIndex, resolved, sizeof(resolved));
        if (!address) { error = std::string("could not resolve EEL namespace member '") + resolved + "'"; return nullptr; }
        return slotAddressForPointer(builder, address, resolved, error);
    }
    error = "LLVM backend unsupported EEL variable node";
    return nullptr;
}
llvm::Value *ramAddress(NSEEL_LLVMBuilder *builder, opcodeRec *indexNode, std::string &error) {
    llvm::Value *index = emitValue(builder, indexNode, error);
    if (!index) return nullptr;
    llvm::Type *floatType = llvm::Type::getFloatTy(*builder->context);
    llvm::Value *adjusted = builder->ir->CreateFAdd(index, llvm::ConstantFP::get(floatType, NSEEL_CLOSEFACTOR), "ram.index.adjusted");
    llvm::Value *wordIndex = builder->ir->CreateFPToUI(adjusted, llvm::Type::getInt32Ty(*builder->context), "ram.index");
    llvm::Value *baseSlot = slotAddressForPointer(builder, NSEEL_LLVM_ResolveRam(builder->vmctx), NSEEL_LLVM_SLOT_RAM, error);
    if (!baseSlot) return nullptr;
    return builder->ir->CreateGEP(floatType, baseSlot, wordIndex, "ram.address");
}
llvm::Value *truthPredicate(NSEEL_LLVMBuilder *, llvm::Value *);
llvm::Value *emitUserFunction(NSEEL_LLVMBuilder *, opcodeRec *, std::string &, bool pointer = false);
bool emitStatement(NSEEL_LLVMBuilder *, opcodeRec *, std::string &);

llvm::Value *emitConditional(NSEEL_LLVMBuilder *builder, opcodeRec *node, std::string &error, bool pointer) {
    auto branch = pointer ? emitLValue : emitValue;
    llvm::Value *condition = emitValue(builder, node->parms.parms[0], error);
    if (!condition) return nullptr;
    llvm::Value *predicate = truthPredicate(builder, condition);
    llvm::BasicBlock *origin = builder->ir->GetInsertBlock();
    llvm::Function *function = origin->getParent();
    llvm::BasicBlock *thenBlock = llvm::BasicBlock::Create(*builder->context, "if.then", function);
    llvm::BasicBlock *elseBlock = llvm::BasicBlock::Create(*builder->context, "if.else", function);
    llvm::BasicBlock *mergeBlock = llvm::BasicBlock::Create(*builder->context, "if.end", function);
    builder->ir->CreateCondBr(predicate, thenBlock, elseBlock);
    builder->ir->SetInsertPoint(thenBlock);
    llvm::Value *thenValue = branch(builder, node->parms.parms[1], error);
    if (!thenValue) return nullptr;
    llvm::BasicBlock *thenEnd = builder->ir->GetInsertBlock();
    builder->ir->CreateBr(mergeBlock);
    builder->ir->SetInsertPoint(elseBlock);
    llvm::Value *elseValue = branch(builder, node->parms.parms[2], error);
    if (!elseValue) return nullptr;
    llvm::BasicBlock *elseEnd = builder->ir->GetInsertBlock();
    builder->ir->CreateBr(mergeBlock);
    builder->ir->SetInsertPoint(mergeBlock);
    llvm::PHINode *result = builder->ir->CreatePHI(thenValue->getType(), 2, "if.result");
    result->addIncoming(thenValue, thenEnd);
    result->addIncoming(elseValue, elseEnd);
    return result;
}

llvm::Function *builtinDefinition(NSEEL_LLVMBuilder *, int, std::string &);
bool builtinReturnsPointer(NSEEL_LLVMBuilder *builder, opcodeRec *node, std::string &error) {
    NSEEL_LLVMBuiltinInfo info{};
    if (node->fntype != FUNCTYPE_FUNCTIONTYPEREC || !NSEEL_LLVM_GetBuiltinCallInfo(node->fn, &info)) return false;
    auto *fn = builtinDefinition(builder, info.table_index, error);
    return fn && fn->getReturnType()->isPointerTy();
}

llvm::Value *emitLValue(NSEEL_LLVMBuilder *builder, opcodeRec *node, std::string &error) {
    if (node && (node->opcodeType == OPCODETYPE_VARPTR || node->opcodeType == OPCODETYPE_VALUE_FROM_NAMESPACENAME)) return slotAddress(builder, node, error);
    if (node && node->opcodeType == OPCODETYPE_VARPTRPTR) {
        float **localRef = reinterpret_cast<float **>(node->parms.dv.valuePtr);
        auto found = builder->activeLocalSlots.find(localRef);
        if (found != builder->activeLocalSlots.end()) return found->second;
        error = "LLVM backend could not resolve user-function local slot";
        return nullptr;
    }
    if (node->opcodeType == OPCODETYPE_FUNC2 && node->fntype == FUNCTYPE_FUNCTIONTYPEREC) {
        const char *builtinName = nullptr;
        int32_t builtinArity = 0;
        if (NSEEL_LLVM_GetBuiltinInfo(node->fn, &builtinName, &builtinArity) && builtinArity == 2 &&
            (!strcmp(builtinName, "min") || !strcmp(builtinName, "max")))
            return emitMinMax(builder, node, true, error);
    }
    if (node->fntype == FUNCTYPE_FUNCTIONTYPEREC) {
        NSEEL_LLVMBuiltinInfo info = {};
        if (NSEEL_LLVM_GetBuiltinCallInfo(node->fn, &info))
            return emitBuiltinCall(builder, node, info, true, error);
    }
    if (node && node->opcodeType == OPCODETYPE_FUNC1 && node->fntype == FN_MEMORY) return ramAddress(builder, node->parms.parms[0], error);
    if (node->fntype == FUNCTYPE_EELFUNC) return emitUserFunction(builder, node, error, true);
    if (node->fntype == FN_IF_ELSE) return emitConditional(builder, node, error, true);
    if (node->fntype == FN_JOIN_STATEMENTS) {
        if (!emitStatement(builder, node->parms.parms[0], error)) return nullptr;
        return emitLValue(builder, node->parms.parms[1], error);
    }
    error = "LLVM backend unsupported EEL l-value"; return nullptr;
}

llvm::Value *truthPredicate(NSEEL_LLVMBuilder *builder, llvm::Value *value) {
    llvm::Type *floatType = llvm::Type::getFloatTy(*builder->context);
    llvm::Function *fabsFn = llvm::Intrinsic::getOrInsertDeclaration(builder->module.get(), llvm::Intrinsic::fabs, {floatType});
    llvm::Value *absolute = builder->ir->CreateCall(fabsFn, {value}, "truth.abs");
    llvm::Value *threshold = llvm::ConstantFP::get(floatType, NSEEL_CLOSEFACTOR);
    return builder->ir->CreateFCmpOGE(absolute, threshold, "truth");
}
llvm::Value *booleanFloat(NSEEL_LLVMBuilder *builder, llvm::Value *condition) {
    return builder->ir->CreateUIToFP(condition, llvm::Type::getFloatTy(*builder->context), "bool.float");
}
llvm::Value *emitValue(NSEEL_LLVMBuilder *builder, opcodeRec *node,
                       std::string &error);

std::vector<opcodeRec *> argumentsOf(opcodeRec *node) {
    std::vector<opcodeRec *> callArguments;
    if (node->opcodeType == OPCODETYPE_FUNCX) {
        for (int i = 0; i < 3; ++i) {
            opcodeRec *part = node->parms.parms[i];
            while (part) {
                if (part->opcodeType == OPCODETYPE_MOREPARAMS) {
                    callArguments.push_back(part->parms.parms[0]);
                    part = part->parms.parms[1];
                } else {
                    callArguments.push_back(part);
                    break;
                }
            }
        }
    } else {
        const int count = 1 + node->opcodeType - OPCODETYPE_FUNC1;
        for (int i = 0; i < count; ++i) if (node->parms.parms[i]) callArguments.push_back(node->parms.parms[i]);
    }
    return callArguments;
}

// A value argument passed by address needs a temporary. Allocate it once per call site,
// even when that call site is nested in an EEL loop.
llvm::Value *argumentCell(NSEEL_LLVMBuilder *builder, opcodeRec *node, std::string &error) {
    if (node->opcodeType == OPCODETYPE_VARPTR || node->opcodeType == OPCODETYPE_VARPTRPTR ||
        node->opcodeType == OPCODETYPE_VALUE_FROM_NAMESPACENAME ||
        (node->opcodeType == OPCODETYPE_FUNC1 && node->fntype == FN_MEMORY) ||
        builtinReturnsPointer(builder, node, error))
        return emitLValue(builder, node, error);
    auto *value = emitValue(builder, node, error);
    if (!value) return nullptr;
    auto &entry = builder->ir->GetInsertBlock()->getParent()->getEntryBlock();
    llvm::IRBuilder<> alloc(&entry, entry.begin());
    auto *cell = alloc.CreateAlloca(value->getType());
    builder->ir->CreateStore(value, cell);
    return cell;
}

llvm::Function *builtinDefinition(NSEEL_LLVMBuilder *builder, int index, std::string &error) {
    if (!builder->builtins) {
        llvm::StringRef bytes(reinterpret_cast<const char *>(builtinIR), sizeof(builtinIR));
        auto source = llvm::getLazyBitcodeModule({bytes, "eel-builtins"}, *builder->context);
        if (!source) { error = llvm::toString(source.takeError()); return nullptr; }
        builder->builtins = std::move(*source);
        builder->module->setDataLayout(builder->builtins->getDataLayout());
    }
    auto *fn = builder->builtins->getFunction("eel.builtin." + std::to_string(index));
    if (!fn) error = "missing EEL builtin " + std::to_string(index);
    return fn;
}

// Use the C function type from Clang. The registry only supplies the implicit
// VM/RAM/RNG context that cannot be inferred from a pointer type.
llvm::Value *emitBuiltinCall(NSEEL_LLVMBuilder *builder, opcodeRec *node,
                                  const NSEEL_LLVMBuiltinInfo &info, bool wantPointer,
                                  std::string &error) {
    auto *def = builtinDefinition(builder, info.table_index, error);
    if (!def) return nullptr;
    auto *type = def->getFunctionType();
    if (wantPointer && !type->getReturnType()->isPointerTy()) {
        error = std::string(info.name) + " does not return an address";
        return nullptr;
    }
    auto &ir = *builder->ir;
    auto inputs = argumentsOf(node);
    llvm::SmallVector<llvm::Value *, 6> args;
    if (info.context_kind != NSEEL_LLVM_BUILTIN_CONTEXT_NONE) {
        auto *ctx = static_cast<float *>(NSEEL_LLVM_BuiltinContext(builder->vmctx, info.table_index));
        auto *slot = slotAddressForPointer(builder, ctx, "context." + std::to_string(info.context_kind), error);
        if (!slot) return nullptr;
        args.push_back(ir.CreateBitCast(slot, type->getParamType(0)));
    }
    unsigned offset = args.size();
    if (type->getNumParams() > offset && type->getParamType(offset)->isIntegerTy()) {
        auto &entry = ir.GetInsertBlock()->getParent()->getEntryBlock();
        llvm::IRBuilder<> alloc(&entry, entry.begin());
        auto *argv = alloc.CreateAlloca(ir.getPtrTy(), ir.getInt32(inputs.size()));
        for (unsigned i = 0; i < inputs.size(); ++i) {
            auto *cell = argumentCell(builder, inputs[i], error);
            if (!cell) return nullptr;
            ir.CreateStore(cell, ir.CreateInBoundsGEP(ir.getPtrTy(), argv, ir.getInt32(i)));
        }
        args.push_back(llvm::ConstantInt::get(type->getParamType(offset), inputs.size()));
        args.push_back(argv);
    } else {
        // Context-only functions accept a dummy EEL argument for its side effects.
        for (auto *input : inputs) {
            bool dummy = args.size() == type->getNumParams();
            auto *value = !dummy && type->getParamType(args.size())->isPointerTy()
                ? argumentCell(builder, input, error) : emitValue(builder, input, error);
            if (!value) return nullptr;
            if (!dummy) args.push_back(value);
        }
    }
    if (args.size() != type->getNumParams()) { error = std::string("invalid EEL call: ") + info.name; return nullptr; }
    auto callee = builder->module->getOrInsertFunction(def->getName(), type);
    auto *result = ir.CreateCall(callee, args);
    if (result->getType()->isPointerTy() && !wantPointer)
        return ir.CreateLoad(ir.getFloatTy(), result);
    return result;
}

llvm::Value *emitMinMax(NSEEL_LLVMBuilder *builder, opcodeRec *node, bool wantPointer, std::string &error) {
    const char *name = nullptr;
    int32_t arity = 0;
    if (!node || node->opcodeType != OPCODETYPE_FUNC2 ||
        !NSEEL_LLVM_GetBuiltinInfo(node->fn, &name, &arity) || arity != 2 ||
        (strcmp(name, "min") && strcmp(name, "max"))) {
        error = "invalid LLVM min/max node";
        return nullptr;
    }
    llvm::Type *floatType = llvm::Type::getFloatTy(*builder->context);
    llvm::Value *leftAddress = nullptr;
    llvm::Value *rightAddress = nullptr;
    llvm::Value *left = nullptr;
    llvm::Value *right = nullptr;
    if (wantPointer) {
        leftAddress = emitLValue(builder, node->parms.parms[0], error);
        rightAddress = emitLValue(builder, node->parms.parms[1], error);
        if (!leftAddress || !rightAddress) return nullptr;
        left = builder->ir->CreateLoad(floatType, leftAddress, "minmax.left");
        right = builder->ir->CreateLoad(floatType, rightAddress, "minmax.right");
    } else {
        left = emitValue(builder, node->parms.parms[0], error);
        right = emitValue(builder, node->parms.parms[1], error);
        if (!left || !right) return nullptr;
    }
    if (wantPointer) {
        llvm::Value *chooseLeft = !strcmp(name, "min")
            ? builder->ir->CreateFCmpOGT(right, left, "min.pointer.select.left")
            : builder->ir->CreateFCmpOLT(right, left, "max.pointer.select.left");
        return builder->ir->CreateSelect(chooseLeft, leftAddress, rightAddress, "minmax.address");
    }
    llvm::Value *chooseRight = !strcmp(name, "min")
        ? builder->ir->CreateFCmpOGT(left, right, "min.value.select.right")
        : builder->ir->CreateFCmpOGT(right, left, "max.value.select.right");
    return builder->ir->CreateSelect(chooseRight, right, left, "minmax.value");
}

llvm::Value *emitBuiltin(NSEEL_LLVMBuilder *builder, opcodeRec *node, std::string &error) {
    const char *name = nullptr;
    int32_t arity = 0;
    NSEEL_LLVMBuiltinInfo callInfo = {};
    if (NSEEL_LLVM_GetBuiltinInfo(node->fn, &name, &arity) && arity == 2 &&
        (!strcmp(name, "min") || !strcmp(name, "max")))
        return emitMinMax(builder, node, false, error);
    if (NSEEL_LLVM_GetBuiltinInfo(node->fn, &name, &arity) && name && !strcmp(name, "or0") && arity == 1) {
        const int nodeArity = node->opcodeType - OPCODETYPE_FUNC1 + 1;
        if (nodeArity != 1) { error = "LLVM backend builtin arity mismatch for or0"; return nullptr; }
        llvm::Value *value = emitValue(builder, node->parms.parms[0], error);
        if (!value) return nullptr;
        llvm::Type *intType = llvm::Type::getInt32Ty(*builder->context);
        llvm::Value *integer = builder->ir->CreateFPToSI(value, intType, "or0.int");
        return builder->ir->CreateSIToFP(integer, llvm::Type::getFloatTy(*builder->context), "or0");
    }
    if (NSEEL_LLVM_GetBuiltinCallInfo(node->fn, &callInfo))
        return emitBuiltinCall(builder, node, callInfo, false, error);
    if (!NSEEL_LLVM_GetBuiltinInfo(node->fn, &name, &arity)) {
        error = "unknown EEL builtin";
        return nullptr;
    }
    if (!strcmp(name, "abs")) {
        auto *v = emitValue(builder, node->parms.parms[0], error);
        return v ? builder->ir->CreateUnaryIntrinsic(llvm::Intrinsic::fabs, v) : nullptr;
    }
    if ((!strcmp(name, "sign") || !strcmp(name, "invsqrtFast")) && arity == 1) {
        const int nodeArity = node->opcodeType - OPCODETYPE_FUNC1 + 1;
        if (nodeArity != 1) { error = std::string("LLVM backend builtin arity mismatch for ") + name; return nullptr; }
        llvm::Value *argument = emitValue(builder, node->parms.parms[0], error);
        if (!argument) return nullptr;
        llvm::Type *floatType = llvm::Type::getFloatTy(*builder->context);
        if (!strcmp(name, "sign")) {
            llvm::Value *zero = llvm::ConstantFP::get(floatType, 0.0);
            llvm::Value *negative = builder->ir->CreateFCmpOLT(argument, zero);
            llvm::Value *positive = builder->ir->CreateFCmpOGT(argument, zero);
            llvm::Value *signedUnit = builder->ir->CreateSelect(negative, llvm::ConstantFP::get(floatType, -1.0), argument);
            return builder->ir->CreateSelect(positive, llvm::ConstantFP::get(floatType, 1.0), signedUnit, "sign");
        }
        llvm::Type *intType = llvm::Type::getInt32Ty(*builder->context);
        llvm::Value *bits = builder->ir->CreateBitCast(argument, intType, "invsqrt.bits");
        llvm::Value *halfShift = builder->ir->CreateAShr(bits, llvm::ConstantInt::get(intType, 1), "invsqrt.shift");
        llvm::Value *magic = llvm::ConstantInt::get(intType, 0x5f3759df);
        llvm::Value *estimateBits = builder->ir->CreateSub(magic, halfShift, "invsqrt.magic");
        llvm::Value *estimate = builder->ir->CreateBitCast(estimateBits, floatType, "invsqrt.estimate");
        llvm::Value *halfX = builder->ir->CreateFMul(argument, llvm::ConstantFP::get(floatType, 0.5), "invsqrt.halfx");
        llvm::Value *yy = builder->ir->CreateFMul(estimate, estimate, "invsqrt.yy");
        llvm::Value *correction = builder->ir->CreateFSub(llvm::ConstantFP::get(floatType, 1.5), builder->ir->CreateFMul(halfX, yy), "invsqrt.correction");
        return builder->ir->CreateFMul(estimate, correction, "invsqrt.fast");
    }
    if (!strcmp(name, "sqr") && arity == 1) {
        const int nodeArity = node->opcodeType - OPCODETYPE_FUNC1 + 1;
        if (nodeArity != 1) { error = "LLVM backend builtin arity mismatch for sqr"; return nullptr; }
        llvm::Value *argument = emitValue(builder, node->parms.parms[0], error);
        return argument ? builder->ir->CreateFMul(argument, argument, "sqr") : nullptr;
    }
    error = std::string("unsupported EEL builtin: ") + name;
    return nullptr;
}
llvm::Value *emitUserFunction(NSEEL_LLVMBuilder *builder, opcodeRec *node, std::string &error, bool pointer) {
    char functionNameBuffer[2049] = {0};
    char functionNamespaceBuffer[2049] = {0};
    opcodeRec *body = nullptr;
    int32_t parameterCount = 0, localCount = 0, namespaceStatus = 0;
    float **localStorage = nullptr;
    void *key = nullptr;
    if (!NSEEL_LLVM_GetUserFunctionInfo(builder->vmctx, node, builder->activeNamespace.c_str(), functionNameBuffer, sizeof(functionNameBuffer), functionNamespaceBuffer, sizeof(functionNamespaceBuffer), &body, &parameterCount, &localStorage, &localCount, &namespaceStatus, &key)) {
        error = "invalid EEL user-function specialization";
        return nullptr;
    }
    const std::string name = functionNameBuffer;
    const std::string functionNamespace = functionNamespaceBuffer;
    auto found = builder->userFunctions[pointer].find(key);
    llvm::Function *function = found == builder->userFunctions[pointer].end() ? nullptr : found->second;
    auto callArguments = argumentsOf(node);
    if (parameterCount == 0) callArguments.clear();
    if (static_cast<int32_t>(callArguments.size()) != parameterCount) {
        error = std::string("LLVM backend user-function parameter count mismatch for '") + name + "': node=" + std::to_string(callArguments.size()) + " definition=" + std::to_string(parameterCount);
        return nullptr;
    }
    if (!function) {
        if (builder->functionsInProgress.count(key)) {
            error = std::string("LLVM backend does not support recursive function '") + name + "'";
            return nullptr;
        }
        std::vector<llvm::Type *> argumentTypes;
        llvm::Type *floatType = llvm::Type::getFloatTy(*builder->context);
        llvm::Type *floatPointer = builder->ir->getPtrTy();
        argumentTypes.push_back(floatPointer);
        for (int32_t i = 0; i < parameterCount; ++i) argumentTypes.push_back(floatType);
        llvm::FunctionType *functionType = llvm::FunctionType::get(pointer ? floatPointer : floatType, argumentTypes, false);
        const std::string functionName = "eel_user_" + std::to_string(builder->nextUserFunctionId++);
        function = llvm::Function::Create(functionType, llvm::Function::InternalLinkage, functionName, *builder->module);
        builder->userFunctions[pointer].emplace(key, function);
        builder->functionsInProgress.insert(key);
        llvm::IRBuilder<>::InsertPointGuard restorePoint(*builder->ir);
        llvm::Value *oldSlotTable = builder->activeSlotTable;
        auto oldLocalSlots = builder->activeLocalSlots;
        const std::string oldNamespace = builder->activeNamespace;
        llvm::BasicBlock *entry = llvm::BasicBlock::Create(*builder->context, "entry", function);
        builder->ir->SetInsertPoint(entry);
        builder->activeSlotTable = function->getArg(0);
        builder->activeNamespace = functionNamespace;
        builder->activeLocalSlots.clear();
        function->getArg(0)->setName("slots");
        if (localCount < parameterCount || (localCount > 0 && !localStorage)) {
            error = std::string("invalid local storage for EEL function '") + name + "'";
            builder->functionsInProgress.erase(key);
            return nullptr;
        }
        for (int32_t i = 0; i < localCount; ++i) {
            if (!localStorage[i]) {
                error = std::string("missing local slot for EEL function '") + name + "'";
                builder->functionsInProgress.erase(key);
                return nullptr;
            }
            const std::string localName = functionName + "." + builder->entryName + ".local." + std::to_string(i);
            llvm::Value *address = slotAddressForPointer(builder, localStorage[i], localName, error);
            if (!address) { builder->functionsInProgress.erase(key); return nullptr; }
            builder->activeLocalSlots[localStorage + i] = address;
            if (i < parameterCount) {
                llvm::Argument *argument = function->getArg(static_cast<unsigned>(i + 1));
                argument->setName("arg." + std::to_string(i));
                builder->ir->CreateStore(argument, address);
            }
        }
        llvm::Value *result = pointer ? emitLValue(builder, body, error) : emitValue(builder, body, error);
        if (!result) { builder->functionsInProgress.erase(key); return nullptr; }
        builder->ir->CreateRet(result);
        builder->activeSlotTable = oldSlotTable;
        builder->activeNamespace = oldNamespace;
        builder->activeLocalSlots = std::move(oldLocalSlots);
        builder->functionsInProgress.erase(key);
    }
    std::vector<llvm::Value *> arguments;
    arguments.push_back(builder->activeSlotTable ? builder->activeSlotTable : builder->entry->getArg(0));
    uint32_t namespaces = NSEEL_LLVM_GetNamespaceMask(node);
    for (opcodeRec *argumentNode : callArguments) {
        llvm::Value *argument = (namespaces & 1) ? llvm::ConstantFP::get(builder->ir->getFloatTy(), 0.0)
                                                : emitValue(builder, argumentNode, error);
        namespaces >>= 1;
        if (!argument) return nullptr;
        arguments.push_back(argument);
    }
    return builder->ir->CreateCall(function, arguments, "eel.call");
}
bool emitStatement(NSEEL_LLVMBuilder *builder, opcodeRec *node,
                   std::string &error) {
    if (!node) return true;
    if (node->opcodeType == OPCODETYPE_FUNC2 && node->fntype == FN_JOIN_STATEMENTS)
        return emitStatement(builder, node->parms.parms[0], error) &&
               emitStatement(builder, node->parms.parms[1], error);
    if (!emitValue(builder, node, error)) return false;
    return true;
}

llvm::Value *emitValue(NSEEL_LLVMBuilder *builder, opcodeRec *node,
                       std::string &error) {
    if (!node) {
        error = "missing EEL expression node";
        return nullptr;
    }
    switch (node->opcodeType) {
    case OPCODETYPE_DIRECTVALUE:
        return llvm::ConstantFP::get(llvm::Type::getFloatTy(*builder->context),
                                     node->parms.dv.directValue);
    case OPCODETYPE_VARPTR:
    case OPCODETYPE_VARPTRPTR:
    case OPCODETYPE_VALUE_FROM_NAMESPACENAME: {
        llvm::Value *address = emitLValue(builder, node, error);
        if (!address) return nullptr;
        return builder->ir->CreateLoad(llvm::Type::getFloatTy(*builder->context),
                                       address, "var.value");
    }
    case OPCODETYPE_FUNC1:
        if (node->fntype == FUNCTYPE_EELFUNC) return emitUserFunction(builder, node, error);
        if (node->fntype == FUNCTYPE_FUNCTIONTYPEREC) return emitBuiltin(builder, node, error);
        if (node->fntype == FN_UMINUS) {
            llvm::Value *value = emitValue(builder, node->parms.parms[0], error);
            return value ? builder->ir->CreateFNeg(value, "neg") : nullptr;
        }
        if (node->fntype == FN_MEMORY) {
            llvm::Value *address = emitLValue(builder, node, error);
            return address ? builder->ir->CreateLoad(llvm::Type::getFloatTy(*builder->context), address, "ram.value") : nullptr;
        }
        if (node->fntype == FN_NOT || node->fntype == FN_NOTNOT) {
            llvm::Value *value = emitValue(builder, node->parms.parms[0], error);
            if (!value) return nullptr;
            llvm::Value *truth = truthPredicate(builder, value);
            if (node->fntype == FN_NOT) truth = builder->ir->CreateNot(truth, "not");
            return booleanFloat(builder, truth);
        }
        if (node->fntype == FN_WHILE) {
            llvm::Function *function = builder->ir->GetInsertBlock()->getParent();
            llvm::Type *intType = llvm::Type::getInt32Ty(*builder->context);
            llvm::BasicBlock &entry = function->getEntryBlock();
            llvm::IRBuilder<> entryBuilder(&entry, entry.begin());
            llvm::AllocaInst *remaining = entryBuilder.CreateAlloca(intType, nullptr, "while.remaining");
            builder->ir->CreateStore(llvm::ConstantInt::get(intType, 1 << 24), remaining);
            llvm::BasicBlock *header = llvm::BasicBlock::Create(*builder->context, "while.header", function);
            llvm::BasicBlock *body = llvm::BasicBlock::Create(*builder->context, "while.body", function);
            llvm::BasicBlock *exit = llvm::BasicBlock::Create(*builder->context, "while.exit", function);
            builder->ir->CreateBr(header);
            builder->ir->SetInsertPoint(header);
            llvm::Value *conditionValue = emitValue(builder, node->parms.parms[0], error);
            if (!conditionValue) return nullptr;
            llvm::Value *condition = truthPredicate(builder, conditionValue);
            llvm::Value *count = builder->ir->CreateLoad(intType, remaining, "while.count");
            llvm::Value *hasBudget = builder->ir->CreateICmpSGT(count, llvm::ConstantInt::get(intType, 0));
            llvm::Value *shouldRun = builder->ir->CreateAnd(condition, hasBudget, "while.continue");
            builder->ir->CreateCondBr(shouldRun, body, exit);
            builder->ir->SetInsertPoint(body);
            llvm::Value *nextCount = builder->ir->CreateSub(count, llvm::ConstantInt::get(intType, 1));
            builder->ir->CreateStore(nextCount, remaining);
            builder->ir->CreateBr(header);
            builder->ir->SetInsertPoint(exit);
            return llvm::ConstantFP::get(llvm::Type::getFloatTy(*builder->context), 0.0);
        }
        break;
    case OPCODETYPE_FUNC2: {
        if (node->fntype == FUNCTYPE_EELFUNC) return emitUserFunction(builder, node, error);
        if (node->fntype == FUNCTYPE_FUNCTIONTYPEREC) return emitBuiltin(builder, node, error);
        opcodeRec *leftNode = node->parms.parms[0];
        opcodeRec *rightNode = node->parms.parms[1];
        if (node->fntype == FN_JOIN_STATEMENTS) {
            if (!emitStatement(builder, leftNode, error)) return nullptr;
            return emitValue(builder, rightNode, error);
        }
        if (node->fntype == FN_LOGICAL_AND || node->fntype == FN_LOGICAL_OR) {
            llvm::Value *left = emitValue(builder, leftNode, error);
            if (!left) return nullptr;
            llvm::Value *leftTruth = truthPredicate(builder, left);
            llvm::BasicBlock *origin = builder->ir->GetInsertBlock();
            llvm::Function *function = origin->getParent();
            llvm::BasicBlock *rhsBlock = llvm::BasicBlock::Create(*builder->context, "logic.rhs", function);
            llvm::BasicBlock *mergeBlock = llvm::BasicBlock::Create(*builder->context, "logic.end", function);
            const bool isAnd = node->fntype == FN_LOGICAL_AND;
            if (isAnd) builder->ir->CreateCondBr(leftTruth, rhsBlock, mergeBlock);
            else builder->ir->CreateCondBr(leftTruth, mergeBlock, rhsBlock);
            builder->ir->SetInsertPoint(rhsBlock);
            llvm::Value *right = emitValue(builder, rightNode, error);
            if (!right) return nullptr;
            llvm::Value *rightTruth = truthPredicate(builder, right);
            llvm::BasicBlock *rhsEnd = builder->ir->GetInsertBlock();
            builder->ir->CreateBr(mergeBlock);
            builder->ir->SetInsertPoint(mergeBlock);
            llvm::PHINode *result = builder->ir->CreatePHI(llvm::Type::getInt1Ty(*builder->context), 2, "logic.result");
            result->addIncoming(llvm::ConstantInt::getBool(*builder->context, !isAnd), origin);
            result->addIncoming(rightTruth, rhsEnd);
            return booleanFloat(builder, result);
        }
        if (node->fntype == FN_LOOP) {
            llvm::Value *countValue = emitValue(builder, leftNode, error);
            if (!countValue) return nullptr;
            llvm::Type *floatType = llvm::Type::getFloatTy(*builder->context);
            llvm::Type *intType = llvm::Type::getInt32Ty(*builder->context);
            llvm::Value *isOrdered = builder->ir->CreateFCmpORD(countValue, countValue, "loop.count.ordered");
            llvm::Value *lower = llvm::ConstantFP::get(floatType, -2147483648.0);
            llvm::Value *upper = llvm::ConstantFP::get(floatType, 2147483520.0);
            llvm::Value *bounded = builder->ir->CreateSelect(builder->ir->CreateFCmpOLT(countValue, lower), lower, countValue);
            bounded = builder->ir->CreateSelect(builder->ir->CreateFCmpOGT(bounded, upper), upper, bounded);
            bounded = builder->ir->CreateSelect(isOrdered, bounded, llvm::ConstantFP::get(floatType, 0.0));
            llvm::Value *initialCount = builder->ir->CreateFPToSI(bounded, intType, "loop.count.int");
            llvm::BasicBlock *origin = builder->ir->GetInsertBlock();
            llvm::Function *function = origin->getParent();
            llvm::BasicBlock *header = llvm::BasicBlock::Create(*builder->context, "loop.header", function);
            llvm::BasicBlock *body = llvm::BasicBlock::Create(*builder->context, "loop.body", function);
            llvm::BasicBlock *exit = llvm::BasicBlock::Create(*builder->context, "loop.exit", function);
            builder->ir->CreateBr(header);
            builder->ir->SetInsertPoint(header);
            llvm::PHINode *remaining = builder->ir->CreatePHI(intType, 2, "loop.remaining");
            remaining->addIncoming(initialCount, origin);
            llvm::Value *hasIterations = builder->ir->CreateICmpSGT(remaining, llvm::ConstantInt::get(intType, 0));
            builder->ir->CreateCondBr(hasIterations, body, exit);
            builder->ir->SetInsertPoint(body);
            if (!emitStatement(builder, rightNode, error)) return nullptr;
            llvm::BasicBlock *bodyEnd = builder->ir->GetInsertBlock();
            llvm::Value *next = builder->ir->CreateSub(remaining, llvm::ConstantInt::get(intType, 1), "loop.next");
            builder->ir->CreateBr(header);
            remaining->addIncoming(next, bodyEnd);
            builder->ir->SetInsertPoint(exit);
            return booleanFloat(builder, builder->ir->CreateICmpSGT(initialCount, llvm::ConstantInt::get(intType, 0)));
        }
        if (node->fntype == FN_ASSIGN || node->fntype == FN_ADD_OP ||
            node->fntype == FN_SUB_OP || node->fntype == FN_MUL_OP ||
            node->fntype == FN_DIV_OP || node->fntype == FN_MOD_OP ||
            node->fntype == FN_OR_OP || node->fntype == FN_AND_OP ||
            node->fntype == FN_XOR_OP || node->fntype == FN_POW_OP) {
            llvm::Value *address = emitLValue(builder, leftNode, error);
            if (!address) return nullptr;
            llvm::Value *right = emitValue(builder, rightNode, error);
            if (!right) return nullptr;
            if (node->fntype != FN_ASSIGN) {
                llvm::Value *left = builder->ir->CreateLoad(
                    llvm::Type::getFloatTy(*builder->context), address, "compound.old");
                switch (node->fntype) {
                case FN_ADD_OP: right = builder->ir->CreateFAdd(left, right, "add.assign"); break;
                case FN_SUB_OP: right = builder->ir->CreateFSub(left, right, "sub.assign"); break;
                case FN_MUL_OP: right = builder->ir->CreateFMul(left, right, "mul.assign"); break;
                case FN_DIV_OP: right = builder->ir->CreateFDiv(left, right, "div.assign"); break;
                case FN_POW_OP: {
                    llvm::FunctionType *type = llvm::FunctionType::get(llvm::Type::getFloatTy(*builder->context), {llvm::Type::getFloatTy(*builder->context), llvm::Type::getFloatTy(*builder->context)}, false);
                    right = builder->ir->CreateCall(builder->module->getOrInsertFunction("powf", type), {left, right}, "pow.assign"); break;
                }
                case FN_MOD_OP: case FN_AND_OP: case FN_OR_OP: case FN_XOR_OP: {
                    llvm::Type *intType = llvm::Type::getInt32Ty(*builder->context);
                    llvm::Value *lhs = builder->ir->CreateFPToSI(left, intType, "compound.int.left");
                    llvm::Value *rhs = builder->ir->CreateFPToSI(right, intType, "compound.int.right");
                    if (node->fntype == FN_MOD_OP) {
                        llvm::Value *nonzero = builder->ir->CreateICmpNE(rhs, llvm::ConstantInt::get(intType, 0));
                        llvm::Function *fn = builder->ir->GetInsertBlock()->getParent();
                        llvm::BasicBlock *origin = builder->ir->GetInsertBlock();
                        llvm::BasicBlock *calc = llvm::BasicBlock::Create(*builder->context, "mod.assign.calc", fn);
                        llvm::BasicBlock *zero = llvm::BasicBlock::Create(*builder->context, "mod.assign.zero", fn);
                        llvm::BasicBlock *merge = llvm::BasicBlock::Create(*builder->context, "mod.assign.end", fn);
                        builder->ir->CreateCondBr(nonzero, calc, zero);
                        builder->ir->SetInsertPoint(calc);
                        llvm::Value *rem = builder->ir->CreateSRem(lhs, rhs);
                        llvm::BasicBlock *calcEnd = builder->ir->GetInsertBlock();
                        builder->ir->CreateBr(merge);
                        builder->ir->SetInsertPoint(zero);
                        llvm::BasicBlock *zeroEnd = builder->ir->GetInsertBlock();
                        builder->ir->CreateBr(merge);
                        builder->ir->SetInsertPoint(merge);
                        llvm::PHINode *safe = builder->ir->CreatePHI(intType, 2, "mod.assign.safe");
                        safe->addIncoming(rem, calcEnd); safe->addIncoming(llvm::ConstantInt::get(intType, 0), zeroEnd);
                        right = builder->ir->CreateSIToFP(safe, llvm::Type::getFloatTy(*builder->context), "mod.assign.result");
                        (void)origin;
                    } else {
                        llvm::Value *bits = node->fntype == FN_AND_OP ? builder->ir->CreateAnd(lhs, rhs) : node->fntype == FN_OR_OP ? builder->ir->CreateOr(lhs, rhs) : builder->ir->CreateXor(lhs, rhs);
                        right = builder->ir->CreateSIToFP(bits, llvm::Type::getFloatTy(*builder->context), "bitwise.assign.result");
                    }
                    break;
                }
                }
            }
            builder->ir->CreateStore(right, address);
            return right;
        }
        llvm::Value *left = emitValue(builder, leftNode, error);
        if (!left) return nullptr;
        llvm::Value *right = emitValue(builder, rightNode, error);
        if (!right) return nullptr;
        llvm::Value *comparison = nullptr;
        switch (node->fntype) {
        case FN_EQ:
        case FN_NE: {
            llvm::Type *floatType = llvm::Type::getFloatTy(*builder->context);
            llvm::Function *fabsFn = llvm::Intrinsic::getOrInsertDeclaration(builder->module.get(), llvm::Intrinsic::fabs, {floatType});
            llvm::Value *difference = builder->ir->CreateFSub(left, right, "compare.delta");
            llvm::Value *absolute = builder->ir->CreateCall(fabsFn, {difference}, "compare.abs");
            llvm::Value *threshold = llvm::ConstantFP::get(floatType, NSEEL_CLOSEFACTOR);
            comparison = node->fntype == FN_EQ ? builder->ir->CreateFCmpOLT(absolute, threshold) : builder->ir->CreateFCmpOGE(absolute, threshold);
            break;
        }
        case FN_EQ_EXACT: comparison = builder->ir->CreateFCmpOEQ(left, right); break;
        case FN_NE_EXACT: comparison = builder->ir->CreateFCmpUNE(left, right); break;
        case FN_LT: comparison = builder->ir->CreateFCmpOLT(left, right); break;
        case FN_LTE: comparison = builder->ir->CreateFCmpOLE(left, right); break;
        case FN_GT: comparison = builder->ir->CreateFCmpOGT(left, right); break;
        case FN_GTE: comparison = builder->ir->CreateFCmpOGE(left, right); break;
        default: break;
        }
        if (comparison) return booleanFloat(builder, comparison);
        if (node->fntype == FN_MOD) {
            llvm::Type *intType = llvm::Type::getInt32Ty(*builder->context);
            llvm::Type *floatType = llvm::Type::getFloatTy(*builder->context);
            llvm::Value *leftInt = builder->ir->CreateFPToSI(left, intType, "mod.left");
            llvm::Value *rightInt = builder->ir->CreateFPToSI(right, intType, "mod.right");
            llvm::Value *nonzero = builder->ir->CreateICmpNE(rightInt, llvm::ConstantInt::get(intType, 0));
            llvm::Function *function = builder->ir->GetInsertBlock()->getParent();
            llvm::BasicBlock *calculate = llvm::BasicBlock::Create(*builder->context, "mod.calculate", function);
            llvm::BasicBlock *zero = llvm::BasicBlock::Create(*builder->context, "mod.zero", function);
            llvm::BasicBlock *merge = llvm::BasicBlock::Create(*builder->context, "mod.end", function);
            builder->ir->CreateCondBr(nonzero, calculate, zero);
            builder->ir->SetInsertPoint(calculate);
            llvm::Value *remainder = builder->ir->CreateSRem(leftInt, rightInt, "mod.remainder");
            llvm::BasicBlock *calculateEnd = builder->ir->GetInsertBlock();
            builder->ir->CreateBr(merge);
            builder->ir->SetInsertPoint(zero);
            llvm::Value *zeroValue = llvm::ConstantInt::get(intType, 0);
            llvm::BasicBlock *zeroEnd = builder->ir->GetInsertBlock();
            builder->ir->CreateBr(merge);
            builder->ir->SetInsertPoint(merge);
            llvm::PHINode *safeRemainder = builder->ir->CreatePHI(intType, 2, "mod.safe.remainder");
            safeRemainder->addIncoming(remainder, calculateEnd);
            safeRemainder->addIncoming(zeroValue, zeroEnd);
            return builder->ir->CreateSIToFP(safeRemainder, floatType, "mod.result");
        }
        if (node->fntype == FN_AND || node->fntype == FN_OR || node->fntype == FN_XOR || node->fntype == FN_SHL || node->fntype == FN_SHR) {
            llvm::Type *integerType = llvm::Type::getInt32Ty(*builder->context);
            llvm::Value *leftInteger = builder->ir->CreateFPToSI(left, integerType, "bitwise.left");
            llvm::Value *rightInteger = builder->ir->CreateFPToSI(right, integerType, "bitwise.right");
            llvm::Value *integerResult = nullptr;
            if (node->fntype == FN_AND) integerResult = builder->ir->CreateAnd(leftInteger, rightInteger);
            else if (node->fntype == FN_OR) integerResult = builder->ir->CreateOr(leftInteger, rightInteger);
            else if (node->fntype == FN_XOR) integerResult = builder->ir->CreateXor(leftInteger, rightInteger);
            else {
                llvm::Type *shiftType = llvm::Type::getInt32Ty(*builder->context);
                llvm::Value *lhs = builder->ir->CreateFPToSI(left, shiftType, "shift.left.i32");
                llvm::Value *rhs = builder->ir->CreateFPToSI(right, shiftType, "shift.right.i32");
                rhs = builder->ir->CreateAnd(rhs, llvm::ConstantInt::get(shiftType, 31), "shift.masked.count");
                integerResult = node->fntype == FN_SHL ? builder->ir->CreateShl(lhs, rhs, "shift.left") : builder->ir->CreateAShr(lhs, rhs, "shift.right");
                return builder->ir->CreateSIToFP(integerResult, llvm::Type::getFloatTy(*builder->context), "shift.result");
            }
            return builder->ir->CreateSIToFP(integerResult, llvm::Type::getFloatTy(*builder->context), "bitwise.result");
        }
        switch (node->fntype) {
        case FN_ADD: return builder->ir->CreateFAdd(left, right, "add");
        case FN_SUB: return builder->ir->CreateFSub(left, right, "sub");
        case FN_MULTIPLY: return builder->ir->CreateFMul(left, right, "mul");
        case FN_DIVIDE: return builder->ir->CreateFDiv(left, right, "div");
        case FN_POW: {
            llvm::FunctionType *type = llvm::FunctionType::get(llvm::Type::getFloatTy(*builder->context), {llvm::Type::getFloatTy(*builder->context), llvm::Type::getFloatTy(*builder->context)}, false);
            return builder->ir->CreateCall(builder->module->getOrInsertFunction("powf", type), {left, right}, "pow");
        }
        }
        break;
    }
    case OPCODETYPE_FUNCX:
    case OPCODETYPE_FUNC3: {
        if (node->fntype == FUNCTYPE_EELFUNC) return emitUserFunction(builder, node, error);
        if (node->fntype == FUNCTYPE_FUNCTIONTYPEREC) return emitBuiltin(builder, node, error);
        if (node->opcodeType != OPCODETYPE_FUNC3 || node->fntype != FN_IF_ELSE) break;
        return emitConditional(builder, node, error, false);
    }
    }
    error = "LLVM backend unsupported opcode node type " +
            std::to_string(node->opcodeType) + " / function " +
            std::to_string(node->fntype);
    return nullptr;
}
}

extern "C" NSEEL_LLVMBuilder *NSEEL_LLVM_CreateBuilder(void *vmctx,
                                                         const char *entry_symbol,
                                                         char *error,
                                                         size_t error_size) {
    static const bool targetInitialized = initializeJitTarget();
    if (!targetInitialized) {
        setError(error, error_size, "LLVM native target initialization failed");
        return nullptr;
    }
    auto *builder = new NSEEL_LLVMBuilder();
    builder->vmctx = vmctx;
    if (entry_symbol && *entry_symbol) builder->entryName = entry_symbol;
    builder->context = std::make_unique<llvm::LLVMContext>();
    builder->targetTriple = runtimeTargetTriple();
    builder->module = std::make_unique<llvm::Module>("jamesdsp-eel", *builder->context);
    builder->module->setTargetTriple(llvm::Triple(builder->targetTriple));
    auto *slotTable = llvm::PointerType::getUnqual(*builder->context);
    llvm::FunctionType *entryType = llvm::FunctionType::get(
        llvm::Type::getVoidTy(*builder->context), {slotTable}, false);
    builder->entry = llvm::Function::Create(entryType, llvm::Function::ExternalLinkage,
                                             builder->entryName, *builder->module);
    builder->entry->getArg(0)->setName("slots");
    builder->activeSlotTable = builder->entry->getArg(0);
    builder->entryBlock = llvm::BasicBlock::Create(*builder->context, "entry", builder->entry);
    builder->ir = new llvm::IRBuilder<>(builder->entryBlock);
    llvm::FastMathFlags fast;
    fast.setFast();
    builder->ir->setFastMathFlags(fast);
    return builder;
}

extern "C" void NSEEL_LLVM_SetCacheSource(NSEEL_LLVMBuilder *builder, const char *source, int32_t compile_flags) {
    if (!builder) return;
    builder->cacheSource = source ? source : "";
    builder->cacheCompileFlags = compile_flags;
}

extern "C" int32_t NSEEL_LLVM_AddTopLevel(NSEEL_LLVMBuilder *builder,
                                            opcodeRec *op,
                                            char *error,
                                            size_t error_size) {
    if (!builder || builder->finalized) {
        setError(error, error_size, "LLVM builder is not writable");
        return 0;
    }
    std::string message;
    if (!emitStatement(builder, op, message)) {
        setError(error, error_size, message);
        return 0;
    }
    return 1;
}

extern "C" int32_t NSEEL_LLVM_Finalize(NSEEL_LLVMBuilder *builder,
                                         char *error,
                                         size_t error_size) {
    if (!builder || builder->finalized) {
        setError(error, error_size, "LLVM builder is not finalizable");
        return 0;
    }
    builder->ir->CreateRetVoid();
    delete builder->ir;
    builder->ir = nullptr;
    if (llvm::verifyModule(*builder->module, &llvm::errs())) {
        setError(error, error_size, "LLVM verifier rejected generated EEL module");
        return 0;
    }

    builder->finalized = true;
    return 1;
}

#if defined(__ANDROID__)
// Script-specific optimization can introduce libc/libm calls absent from the builtin IR.
// The audio HAL loads DSOs locally, so a process-wide lookup alone can miss them.
class AndroidJITMemory final : public llvm::SectionMemoryManager {
    uint64_t getSymbolAddress(const std::string &name) override {
        if (auto address = llvm::SectionMemoryManager::getSymbolAddress(name)) return address;
        using llvm::sys::DynamicLibrary;
        static auto math = DynamicLibrary::getPermanentLibrary("libm.so");
        static auto libc = DynamicLibrary::getPermanentLibrary("libc.so");
        for (auto *lib : {&math, &libc}) {
            if (!lib->isValid()) continue;
            if (void *p = lib->getAddressOfSymbol(name.c_str()))
                return reinterpret_cast<uintptr_t>(p);
        }
        return 0;
    }
};
#else
using AndroidJITMemory = llvm::SectionMemoryManager;
#endif

// Tune for the executing process. The packaged IR stays portable between devices.
static std::vector<std::string> hostFeatures() {
    std::vector<std::string> result;
#if defined(__ANDROID__) && defined(__aarch64__)
    const auto caps = getauxval(AT_HWCAP);
    if (caps & HWCAP_ASIMD) result.emplace_back("+neon");
    if ((caps & HWCAP_FPHP) && (caps & HWCAP_ASIMDHP)) result.emplace_back("+fullfp16");
    if (caps & HWCAP_ASIMDRDM) result.emplace_back("+rdm");
    if (caps & HWCAP_ASIMDDP) result.emplace_back("+dotprod");
    if (caps & HWCAP_ATOMICS) result.emplace_back("+lse");
#else
    for (const auto &feature : llvm::sys::getHostCPUFeatures())
        if (feature.getValue()) result.push_back("+" + feature.getKey().str());
    std::sort(result.begin(), result.end());
#endif
    return result;
}

static void optimizeScript(llvm::Module &module, llvm::TargetMachine &target) {
    module.setDataLayout(target.createDataLayout());
    for (auto &fn : module) {
        if (fn.isDeclaration()) continue;
        // Clang supplied baseline attributes for the embedded library. Use the JIT target.
        fn.removeFnAttr("target-cpu");
        fn.removeFnAttr("target-features");
        fn.removeFnAttr("tune-cpu");
    }
    llvm::LoopAnalysisManager loops;
    llvm::FunctionAnalysisManager functions;
    llvm::CGSCCAnalysisManager cgscc;
    llvm::ModuleAnalysisManager modules;
    llvm::PassBuilder passes(&target);
    passes.registerModuleAnalyses(modules);
    passes.registerCGSCCAnalyses(cgscc);
    passes.registerFunctionAnalyses(functions);
    passes.registerLoopAnalyses(loops);
    passes.crossRegisterProxies(loops, functions, cgscc, modules);
    auto pipeline = passes.buildPerModuleDefaultPipeline(llvm::OptimizationLevel::O3);
    pipeline.run(module, modules);
}

extern "C" int32_t NSEEL_LLVM_CreateJIT(NSEEL_LLVMBuilder *builder, char *error, size_t error_size) {
    auto &module = *builder->module;
    auto cpu = llvm::sys::getHostCPUName();
    static const auto features = hostFeatures();
    EelObjectCache cache(module, cpu, features, builder->cacheSource, builder->cacheCompileFlags, builder->slotNames);
    JIT_TRACE("Ofast cpu=%s features=%zu cache=%s slots=%zu", cpu.str().c_str(), features.size(), cache.hit() ? "hit" : "miss", builder->slots.size());
    if (!cache.hit() && builder->builtins) {
        if (llvm::Linker::linkModules(module, std::move(builder->builtins), llvm::Linker::Flags::LinkOnlyNeeded)) {
            setError(error, error_size, "cannot link EEL builtins");
            return 0;
        }
        for (auto &fn : module)
            if (&fn != builder->entry && !fn.isDeclaration()) fn.setLinkage(llvm::GlobalValue::InternalLinkage);
    }
    builder->builtins.reset();
    std::string detail;
    llvm::EngineBuilder engine(std::move(builder->module));
    engine.setEngineKind(llvm::EngineKind::JIT).setErrorStr(&detail).setMCPU(cpu);
    engine.setMAttrs(features).setOptLevel(llvm::CodeGenOptLevel::Aggressive);
    engine.setMCJITMemoryManager(std::make_unique<AndroidJITMemory>());
    auto *target = engine.selectTarget();
    if (!target) { setError(error, error_size, detail); return 0; }
    if (!cache.hit()) optimizeScript(module, *target);
    builder->engine.reset(engine.create(target));
    if (!builder->engine) { setError(error, error_size, detail); return 0; }
    bindImports(*builder->engine);
    builder->engine->setObjectCache(&cache);
    JIT_TRACE("MCJIT finalizing");
    builder->engine->finalizeObject();
    builder->engine->setObjectCache(nullptr);
    if (builder->engine->hasError()) { setError(error, error_size, builder->engine->getErrorMessage()); return 0; }
    builder->function = reinterpret_cast<NSEEL_LLVMEntryPoint>(builder->engine->getFunctionAddress(builder->entryName));
    if (!builder->function) { setError(error, error_size, "missing EEL entry"); return 0; }
    cache.commit();
    JIT_TRACE("MCJIT entry ready");
    return 1;
}

extern "C" void NSEEL_LLVM_Execute(NSEEL_LLVMBuilder *builder) {
    builder->function(builder->slots.data());
}

extern "C" void NSEEL_LLVM_Destroy(NSEEL_LLVMBuilder *builder) {
    if (!builder) return;
    delete builder->ir;
    delete builder;
}

