// -std=c++23
// Library functions that are safe with some arguments only, and names that are refused wherever they stand.
#include <any>
#include <bit>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
void on_pipe(int) {}
void a1() { std::signal(SIGPIPE, SIG_IGN); } // accepted
void a2() { std::signal(SIGPIPE, on_pipe); } // refused
void a3() { std::signal(SIGTERM, SIG_IGN); } // refused
void b1() { std::fflush(stdout); std::fflush(stderr); } // accepted
void b2() { std::fflush(nullptr); } // refused
int c1() { return int(std::strlen("ab")) + std::atoi("12"); } // accepted
int c2() { return int(std::strlen(nullptr)); } // refused
int c3() { return std::strcmp(NULL, "a"); } // refused
int c4() { return std::atoi(0); } // refused
void d1() { std::ios::sync_with_stdio(false); } // refused
std::any d2() { return std::any(std::in_place_type<int>, 3); } // refused
std::any d3() { return std::any(3); } // accepted
int e1(unsigned x) { return __builtin_clz(x); } // refused
int e2(unsigned x) { return std::countl_zero(x); } // accepted
std::filesystem::path f1(const std::filesystem::path &p) { return p / "name"; } // accepted
bool f2() { return std::this_thread::get_id() == std::thread::id(); } // accepted
struct Shape { virtual ~Shape() = default; };
struct Holder : Shape { std::shared_ptr<Shape> _Nullable inner; explicit Holder(std::shared_ptr<Shape> s) : inner(std::move(s)) {} };
std::shared_ptr<Shape> g1(std::shared_ptr<Shape> s) { return std::make_shared<Holder>(std::move(s)); } // accepted
int h1(const std::filesystem::path &p) { int n = 0; for (const auto &e : std::filesystem::directory_iterator(p)) n += e.is_regular_file(); return n; } // accepted
void h2(const std::filesystem::path &p) { std::filesystem::directory_iterator it(p); ++it; } // refused
