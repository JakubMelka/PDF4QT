// compiler_warnings_control.h | third_party/image-processing/compat/compiler/compiler_warnings_control.h | rev 1.8.0
#pragma once

#if defined(_MSC_VER) && !defined(__clang__)
#define STORE_COMPILER_WARNINGS __pragma(warning(push))
#define RESTORE_COMPILER_WARNINGS __pragma(warning(pop))
#define DISABLE_MSVC_WARNING(code) __pragma(warning(disable: code))
#define DISABLE_CLANG_GCC_WARNING(flag)
#else
#define STORE_COMPILER_WARNINGS _Pragma("GCC diagnostic push")
#define RESTORE_COMPILER_WARNINGS _Pragma("GCC diagnostic pop")
#define DISABLE_MSVC_WARNING(code)
#define IMAGE_PROCESSING_PRAGMA(value) _Pragma(#value)
#define DISABLE_CLANG_GCC_WARNING(flag) IMAGE_PROCESSING_PRAGMA(GCC diagnostic ignored flag)
#endif
