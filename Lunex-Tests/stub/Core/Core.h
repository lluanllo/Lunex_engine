#pragma once
// Lunex-Tests: the part of Core/Core.h the tested sources use
#include <memory>
#include <utility>
namespace Lunex {
	template<typename T> using Ref = std::shared_ptr<T>;
	template<typename T, typename... A> Ref<T> CreateRef(A&&... a) { return std::make_shared<T>(std::forward<A>(a)...); }
	template<typename T> using Scope = std::unique_ptr<T>;
	template<typename T, typename... A> Scope<T> CreateScope(A&&... a) { return std::make_unique<T>(std::forward<A>(a)...); }
}

#include <cassert>
#define LNX_CORE_ASSERT(condition, ...) assert(condition)
