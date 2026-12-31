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
void look(const A &a) { (void)a.n; }
void other() {}
int fi(int x) { return x; }
int b1(A &a) { if (!a.q) return 0; look(a); return *a.q; } // refused
int b2(A &a) { if (!a.q) return 0; other(); return *a.q; } // refused
int b6(A &a) { if (a.q) { int x = fi(3); return *a.q + x; } return 0; } // refused
int b12(const std::unique_ptr<A> &a) { if (a->q) return *a->q; return 0; } // refused
void b33(A a) { auto x = std::move(a.p); } // refused
void b34() { A a; auto x = std::move(a.p); } // refused
struct B13 { std::unique_ptr<B13> _Nullable next; int v = 0; int sum() const { return v + (next ? next->sum() : 0); } };
int b101(const B13 &n) { if (n.next && n.next->next) return n.next->next->v; return 0; } // refused
int b105(B13 &n) { if (n.next) { n.next = std::make_unique<B13>(); return n.next->v; } return 0; } // accepted, looser than Safe C++: it was just made
int b106(B13 &n) { n.next = std::make_unique<B13>(); return n.next->v; } // accepted, looser than Safe C++: it was just made
int b107(B13 &n) { n.next = std::make_unique<B13>(); other(); return n.next->v; } // refused
int b110(int *_Nullable p) { return *p; } // refused
