#pragma once

// Platform, compiler and build-configuration detection plus a few universal macros.

#if defined(_WIN32)
#    define AE_PLATFORM_WINDOWS 1
#elif defined(__linux__)
#    define AE_PLATFORM_LINUX 1
#elif defined(__APPLE__)
#    define AE_PLATFORM_MACOS 1
#endif

#if defined(_MSC_VER) && !defined(__clang__)
#    define AE_COMPILER_MSVC 1
#elif defined(__clang__)
#    define AE_COMPILER_CLANG 1
#elif defined(__GNUC__)
#    define AE_COMPILER_GCC 1
#endif

// Asserts are on in Debug and Development builds and off in Release.
#if defined(AE_BUILD_DEBUG) || defined(AE_BUILD_DEVELOPMENT)
#    define AE_ENABLE_ASSERTS 1
#else
#    define AE_ENABLE_ASSERTS 0
#endif

#if defined(AE_COMPILER_MSVC)
#    define AE_DEBUG_BREAK() __debugbreak()
#    define AE_FORCE_INLINE __forceinline
#else
#    define AE_DEBUG_BREAK() __builtin_trap()
#    define AE_FORCE_INLINE inline __attribute__((always_inline))
#endif

#define AE_CONCAT_IMPL(a, b) a##b
#define AE_CONCAT(a, b) AE_CONCAT_IMPL(a, b)

#define AE_NON_COPYABLE(Type)                                                                                \
    Type(const Type&) = delete;                                                                              \
    Type& operator=(const Type&) = delete

#define AE_NON_MOVABLE(Type)                                                                                 \
    Type(Type&&) = delete;                                                                                   \
    Type& operator=(Type&&) = delete
