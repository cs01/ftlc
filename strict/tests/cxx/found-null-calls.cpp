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
struct A { std::unique_ptr<int> p = std::make_unique<int>(1); std::unique_ptr<int> _Nullable q; int n = 0; };
struct D { int x = 0; ~D() { x = 1; } }; struct E { std::unique_ptr<D> _Nullable d; std::shared_ptr<int> _Nullable s; std::unique_ptr<E> _Nullable e; A a; };
void other(); int cf(const A &a); struct M { int get() const { return 1; } void set() {} static void st() {} };
int *_Nullable n1();
int k2(E &a) { a.d = std::make_unique<D>(); return a.d->x; } // refused
int k9(A &a, M m) { if (!a.q) return 0; m.set(); return *a.q; } // refused
int k10(A &a) { if (!a.q) return 0; M::st(); return *a.q; } // refused
int k12(A &a) { if (!a.q) return 0; A b; return *a.q; } // refused
int k13(A &a) { if (!a.q) return 0; { D d; } return *a.q; } // refused
int k14(A &a, VI &v) { if (!a.q) return 0; std::sort(v.begin(), v.end()); return *a.q; } // refused
int k15(A &a, VI &v) { if (!a.q) return 0; std::sort(v.begin(), v.end(), [](int x, int y) { return x < y; }); return *a.q; } // refused
int k19(A &a) { if (!a.q) return 0; int s = 0; for (int i = 0; i < 3; ++i) { s += *a.q; other(); } return s; } // refused
int k23(std::vector<A> &v) { auto &a = v[0]; if (a.q) return *v[1].q; return 0; } // refused
int k25(E &e) { if (e.e && e.e->d) return e.e->d->x; return 0; } // refused
int k37(A &a) { if (!a.q) return 0; int x = cf(a); return *a.q + x; } // refused
int k38(A &a) { if (!a.q) return 0; return cf(a) + *a.q; } // refused
int k40() { return *n1(); } // refused
int k45(int *_Nullable p) { if (p) return *p; return *p; } // refused
int k46(M *_Nullable p) { return p->get(); } // refused
int k48(int *_Nullable p, int *q) { if (!p) return 0; p = nullptr; return *p; } // refused
int k49(int *_Nullable p) { int *q = p; return *q; } // refused
int k54(int *_Nullable p, bool b) { if (b && p) return *p; if (b || p) return *p; return 0; } // refused
void k66(A a) { std::unique_ptr<int> x; x = std::move(a.p); } // refused
void k70(A a) { std::vector<std::unique_ptr<int>> v; v.push_back(std::move(a.p)); } // refused
std::unique_ptr<int> k71(A a) { return std::move(a.p); } // refused
std::unique_ptr<int> k72(A &&a) { return std::move(a.p); } // refused
struct N1 { A a; N1(A x) : a(std::move(x)) {} N1(N1 &&o) : a(std::move(o.a)) {} }; // refused
