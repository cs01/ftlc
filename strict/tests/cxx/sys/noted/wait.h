// A lock that a coroutine waits for, and values it awaits: see ../../found-drop-order.cpp.
#pragma once
#include <coroutine>
#include <exception>
#include <string>
#include <string_view>
namespace later {
struct task {
    struct promise_type {
        task get_return_object() noexcept { return task(); }
        std::suspend_never initial_suspend() const noexcept { return {}; }
        std::suspend_never final_suspend() const noexcept { return {}; }
        void return_void() const noexcept {}
        void unhandled_exception() noexcept { std::terminate(); }
    };
    task() noexcept {}
    task(task&&) noexcept {}
    ~task() {}
};
struct lock;
// Lets go of the lock when it is destroyed.
class held {
public:
    explicit held(lock& l) noexcept : l_(&l) {}
    held(held&& o) noexcept : l_(o.l_) { o.l_ = nullptr; }
    held& operator=(held&& o) noexcept;
    ~held();
private:
    lock* l_;
};
class locking {
public:
    explicit locking(lock& l) noexcept : l_(l) {}
    bool await_ready() const noexcept { return true; }
    void await_suspend(std::coroutine_handle<>) const noexcept {}
    held await_resume() const noexcept { return held(l_); }
private:
    lock& l_;
};
// Owns what it hands back a view of.
class line {
public:
    line();
    ~line();
    bool await_ready() const noexcept { return true; }
    void await_suspend(std::coroutine_handle<>) const noexcept {}
    std::string_view await_resume() const noexcept { return s_; }
private:
    std::string s_;
};
struct lock {
    locking take() { return locking(*this); }
    line read();
    int state_ = 0;
};
}
