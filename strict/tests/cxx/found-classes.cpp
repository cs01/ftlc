// Cases --strict accepted and Safe C++ 0.5.32 refused, when they were first compared (strict/cxx-diff.sh).
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <queue>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>
using S = std::string; using SV = std::string_view; using VI = std::vector<int>; using VS = std::vector<std::string>;
#include <bit>
#include <condition_variable>
#include <iostream>
#include <iterator>
#include <sstream>
struct C1 { int x; }; // refused
struct C2 { int x = 0; double d; }; // refused
struct C3 { int x; C3() {} }; // refused
struct C4 { int x; C4() : x(0) {} }; // refused
struct C5 { int x; C5(int y) : x(y) {} }; // refused
struct C6 { int x; C6(int y) { x = y; } }; // refused
struct C7 { bool b; S s; }; // refused
struct C9 { std::array<int, 3> a; }; // refused
struct C11 { int a[3]; }; // refused
enum class En { A, B }; struct C13 { En e; }; // refused
struct C14 { int *p; }; // refused
struct C15 { int *p = nullptr; }; // refused
struct C16 { const int x; }; // refused
struct C17 { static int x; }; // refused
struct C23 { SV v; S s; }; // refused
struct C26 { std::optional<SV> v; }; // refused
struct C27 { std::vector<SV> v; }; // refused
struct C28 { std::map<S, SV> v; }; // refused
struct C31 { std::atomic<int> a{0}; std::mutex m; int n = 0; }; // refused
struct C34 { int n = 0; virtual ~C34() = default; };
struct C35 { int n = 0; virtual int f() { return 0; } };
struct C36 : C35 { int f() override { return 1; } };
std::unique_ptr<C35> c1() { return std::make_unique<C36>(); } // refused
struct C37 : C34 { int m = 0; };
struct C48 { int b = f(), a = 0; int f() { return a; } }; // refused
struct C49 { int a = 0; int b = 0; C49() : a(b), b(1) {} }; // refused
struct C50 { int a = 0; C50() : a(f()) {} int f() { return a; } }; // refused
struct C51 { VI v; int *data() { return v.data(); } }; // refused
struct C54 { VI v; auto begin() const { return v.begin(); } auto end() const { return v.end(); } };
struct C56 { std::vector<SV> v; void add(SV x) { v.push_back(x); } }; // refused
struct C62 { int a : 3; }; // refused
class C65 { int n; public: int get() const { return n; } }; // refused
struct C68 { std::thread t; }; // refused
struct C71 { std::reference_wrapper<int> r; }; // refused
struct C72 { std::pair<int, SV> r; }; // refused
struct C75 { std::variant<int, SV> r; }; // refused
struct C78 { long double x; char c; }; // refused
template <class T> struct C79 { T t; }; // refused
const VI g7{1, 2}; // refused
const char *g10 = "abc"; // refused
int g12() { static int n = 0; return ++n; } // refused
int d7() { std::array<int, 3> a; return a[0]; } // refused
int d16(int n) { switch (n) { case 1: return 1; } } // refused
int d18() { int x = x; return x; } // refused
int d25() { struct L { int q; }; L l; return l.q; } // refused
int e1(void *p) { return *(int *)p; } // refused
int e6(C34 &c) { return static_cast<C37 &>(c).m; } // refused
int e10(void *p) { return *static_cast<int *>(p); } // refused
long e11(int *p) { return (long)p; } // refused
int *e13(long x) { return std::bit_cast<int *>(x); } // refused
int e25(const S &s) { return (int)std::strlen(s.data()); } // refused
void e29(const VI &v) { std::printf("%p", v.data()); } // refused
void e30(int *p) { std::printf("%p", p); } // refused
void e32(const S &s) { std::printf("%s", s.data()); } // refused
void e34(int x) { std::printf("%s", x); } // refused
int e41(VI &v) { int *p = v.data(); return *p; } // refused
void e76(VI &v) { std::copy(v.begin(), v.end(), std::back_inserter(v)); } // refused
void e81(VI &v) { v.insert(v.end(), 3, 1); } // refused
void e88(VS &v) { v.push_back(std::move(v[0])); } // refused
void e90(S &v) { v.append(v); } // refused
void e92(S &v) { v.insert(0, v); } // refused
void e99(S &v) { v[0] = 'a'; } // refused
void e100(S &v, int i) { v[i] = 'a'; } // refused
