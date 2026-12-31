// compiler_hints.h | third_party/image-processing/compat/compiler/compiler_hints.h | rev 1.8.0
#pragma once

#if defined(_MSC_VER)
#define FORCE_INLINE __forceinline
#else
#define FORCE_INLINE inline __attribute__((always_inline))
#endif
