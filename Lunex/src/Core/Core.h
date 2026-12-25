#pragma once

#include <memory>
#include "PlatformDetection.h"

// The build files define LN_DEBUG in the Debug configuration
#if defined(LN_DEBUG) && !defined(LNX_DEBUG)
    #define LNX_DEBUG
#endif

#ifdef LNX_DEBUG
    #if defined(LNX_PLATFORM_WINDOWS)
        #define LNX_DEBUGBREAK() __debugbreak()
    #elif defined(LNX_PLATFORM_LINUX)
        #include <signal.h>
        #define LNX_DEBUGBREAK() raise(SIGTRAP)
    #else
        #error "Platform doesn't support debugbreak yet!"
    #endif
    #define LNX_ENABLE_ASSERTS
#else
    #define LNX_DEBUGBREAK()
#endif

#ifdef LNX_ENABLE_ASSERTS
    namespace Lunex { void ReportFailedAssert(const char* condition, const char* message, const char* file, int line); }   // to the log
    // The message, when there is one, is a string literal
    #define LNX_CORE_ASSERT(x, ...)  { if(!(x)) { ::Lunex::ReportFailedAssert(#x, "" __VA_ARGS__, __FILE__, __LINE__); LNX_DEBUGBREAK(); } }
    #define LNX_ASSERT(x, ...)       LNX_CORE_ASSERT(x, __VA_ARGS__)
#else
    #define LNX_ASSERT(x, ...)
    #define LNX_CORE_ASSERT(x, ...)
#endif

#define BIT(x) (1 << x)

#define LNX_BIND_EVENT_FN(fn) [this](auto&&... args) -> decltype(auto) { return this->fn(std::forward<decltype(args)>(args)...); }

namespace Lunex {
     
    template<typename T>
    using Scope = std::unique_ptr<T>;
    template<typename T, typename ... Args>
    constexpr Scope<T> CreateScope(Args&& ... args) {
        return std::make_unique<T>(std::forward<Args>(args)...);
    }
     
    template<typename T>
    using Ref = std::shared_ptr<T>;
    template<typename T, typename ... Args>
    constexpr Ref<T> CreateRef(Args&& ... args) {
        return std::make_shared<T>(std::forward<Args>(args)...);
    }
}
