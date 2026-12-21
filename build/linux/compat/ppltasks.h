// Non-Microsoft compatibility header for BackendMathLibrary (Linux / GCC).
//
// Upstream Microsoft/calculator names concurrency::task<T> in a few interface
// signatures (the currency-ratio loader). This library never awaits anything in
// the background: unit conversion is synchronous. The stand-in below therefore
// models an *already completed* task — `then` runs the continuation inline and
// returns a completed task holding its result, which is exactly the semantics
// the callers rely on when no data loader is installed.
#pragma once

#include <utility>

namespace concurrency
{
    template <typename T>
    class task
    {
    public:
        task() = default;
        explicit task(const T& value) : m_value(value) {}
        explicit task(T&& value) : m_value(std::move(value)) {}

        T get() const { return m_value; }

        template <typename F>
        auto then(F continuation) const -> task<decltype(continuation(std::declval<T>()))>
        {
            using R = decltype(continuation(std::declval<T>()));
            return task<R>(continuation(m_value));
        }

    private:
        T m_value{};
    };

    template <typename T>
    task<T> task_from_result(T value)
    {
        return task<T>(std::move(value));
    }
}
