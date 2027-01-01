// Build-time only. Keep the functions referenced by the EEL registry, not the parser.
#include <llvm/Bitcode/BitcodeReader.h>
#include <llvm/Bitcode/BitcodeWriter.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Support/Error.h>
#include <llvm/Support/FileSystem.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Transforms/IPO/Internalize.h>
#include <set>

using namespace llvm;

int main(int argc, char **argv) {
    if (argc != 3) return 1;
    ExitOnError check("eel-builtins: ");
    auto buffer = check(errorOrToExpected(MemoryBuffer::getFile(argv[1])));
    LLVMContext context;
    auto module = check(parseBitcodeFile(buffer->getMemBufferRef(), context));
    auto *table = module->getGlobalVariable("fnTable1", true)->getInitializer();
    std::set<const GlobalValue *> roots;
    for (unsigned i = 0; i < table->getNumOperands(); ++i) {
        // Clang may emit explicit padding fields in the initializer.
        for (Value *field : table->getAggregateElement(i)->operands()) {
            auto *fn = dyn_cast<Function>(field->stripPointerCasts());
            if (!fn) continue;
            if (fn->isDeclaration()) {
                errs() << "missing C definition: " << fn->getName() << "\n";
                return 1;
            }
            fn->setName("eel.builtin." + Twine(i));
            fn->setLinkage(GlobalValue::ExternalLinkage);
            roots.insert(fn);
        }
    }
    if (roots.empty()) {
        errs() << "no C builtins in fnTable1\n";
        return 1;
    }
    // Shared mutable globals belong to the host (e.g. tables populated by NSEEL_start).
    // Keep private data and constants in IR, and resolve shared storage at relocation.
    for (auto &global : module->globals())
        if (global.hasExternalLinkage() && !global.isConstant() && global.hasInitializer())
            global.setInitializer(nullptr);
    // Dynamic eval and threads re-enter the native compiler in the current VM.
    for (Function &fn : *module)
        if (fn.getName().starts_with("NSEEL_") && !fn.isDeclaration())
            fn.deleteBody();
    internalizeModule(*module, [&](const GlobalValue &v) { return roots.count(&v); });
    if (verifyModule(*module, &errs())) return 1;
    std::error_code ec;
    raw_fd_ostream out(argv[2], ec, sys::fs::OF_None);
    if (ec) { errs() << ec.message() << "\n"; return 1; }
    WriteBitcodeToFile(*module, out);
    outs() << roots.size() << " C builtins\n";
}
