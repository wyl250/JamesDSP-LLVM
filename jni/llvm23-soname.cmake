# Android omits SOVERSION. Set a distinct SONAME without patching upstream LLVM.
cmake_language(DEFER CALL set_target_properties LLVM PROPERTIES OUTPUT_NAME LLVM-23)
