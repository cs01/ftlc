// -std=c++23
// A lambda that can change an owner can empty it: what was checked before the call is checked again after it.
#include <memory>
#include <optional>
void sink(int);
void f1() { std::unique_ptr<int> o; if (o) { auto g = [&] { o.reset(); }; g(); sink(*o); } } // refused, stricter than Safe C++
void f2() { std::unique_ptr<int> o; if (o != nullptr) { auto g = [&] { o = nullptr; }; g(); sink(*o); } } // refused, stricter than Safe C++
void f3() { auto o = std::make_unique<int>(1); auto g = [&] { o.reset(); }; g(); sink(*o); } // refused, stricter than Safe C++
void f4() { std::unique_ptr<int> o; auto g = [&] { o.reset(); }; if (o) { g(); sink(*o); } } // refused, stricter than Safe C++
void f5() { std::optional<int> o; if (o) { auto g = [&] { o.reset(); }; g(); sink(*o); } } // refused, stricter than Safe C++
void g1() { std::unique_ptr<int> o; auto g = [&] { o.reset(); }; g(); if (o) sink(*o); } // accepted
void g2() { std::unique_ptr<int> o; if (o) { auto g = [&o] { return o != nullptr; }; if (g()) sink(1); } } // accepted
void g3() { auto o = std::make_unique<int>(1); int n = 0; auto g = [&n] { ++n; }; g(); sink(*o); } // accepted
