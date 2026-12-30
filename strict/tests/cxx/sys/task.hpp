// The smallest task a test can await. cxx-test.sh finds it with -isystem, so its own code is trusted.
#pragma once
#include <coroutine>
#include <cstdlib>
#include <exception>
#include <optional>
#include <utility>
namespace safe {
template <class T> class [[gsl::Owner]] [[clang::lifetime_params(a)]] task {
public:
    struct promise_type {
        std::optional<T> value;
        std::coroutine_handle<> next = std::noop_coroutine();
        struct last {
            bool await_ready() const noexcept { return false; }
            std::coroutine_handle<> await_suspend(std::coroutine_handle<promise_type> h) noexcept { return h.promise().next; }
            void await_resume() const noexcept {}
        };
        task get_return_object() noexcept { return task(std::coroutine_handle<promise_type>::from_promise(*this)); }
        std::suspend_always initial_suspend() const noexcept { return {}; }
        last final_suspend() const noexcept { return {}; }
        void unhandled_exception() noexcept { std::terminate(); }
        void return_value(T v) { value.emplace(std::move(v)); }
        template <class U> static auto await_transform(task<U>& t) noexcept { return typename task<U>::awaiter{t.h_}; }
        template <class U> static auto await_transform(task<U>&& t) noexcept { return typename task<U>::awaiter{t.h_}; }
    };
    struct awaiter {
        std::coroutine_handle<promise_type> h;
        bool await_ready() const noexcept { return false; }
        std::coroutine_handle<> await_suspend(std::coroutine_handle<> c) noexcept { h.promise().next = c; return h; }
        T await_resume() { return std::move(*h.promise().value); }
    };
    task(const task&) = delete;
    task& operator=(const task&) = delete;
    ~task() { h_.destroy(); }
    std::coroutine_handle<promise_type> h_;
private:
    explicit task(std::coroutine_handle<promise_type> h) noexcept : h_(h) {}
};
template <class T> T sync_wait(task<T>& t) { t.h_.resume(); return std::move(*t.h_.promise().value); }
template <class T> T sync_wait(task<T>&& t) { return sync_wait(t); }
}
