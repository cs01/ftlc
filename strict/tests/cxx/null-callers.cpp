// A smart pointer parameter that is not _Nullable is used unchecked, so each way to call a function proves that it is full.
// -std=c++23
#include <functional>
#include <memory>
#include <optional>
#include <vector>
struct T { int v = 0; };
using UP = std::unique_ptr<T>;
UP _Nullable find(int k);
int use(UP p) { return p->v; } // accepted
struct Holder { UP p; explicit Holder(UP q) : p(std::move(q)) {} }; // accepted
struct Counter { int n = 0; explicit Counter(UP _Nullable p) : n(p ? 1 : 0) {} }; // accepted
void a1(int (*fp)(UP)) { fp(nullptr); } // refused
void a2(int (*fp)(UP)) { fp(find(1)); } // refused
void a3(int (*fp)(UP)) { fp(std::make_unique<T>()); } // accepted
int a4() { int (*g)(UP _Nullable) = use; return g(nullptr); } // refused
void b1() { auto a = std::make_unique<Holder>(nullptr); } // refused
void b2() { auto a = std::make_shared<Holder>(find(1)); } // refused
void b3() { auto a = std::make_unique<Counter>(nullptr); } // accepted
void b4() { auto a = std::make_unique<Holder>(std::make_unique<T>()); } // accepted
void b5(std::vector<Holder> &v) { v.emplace_back(nullptr); } // refused
void b6(std::vector<Counter> &v) { v.emplace_back(nullptr); } // accepted
void b7(std::optional<Holder> &v) { v.emplace(nullptr); } // refused
struct Base {
  virtual int get(UP _Nullable p) { return p ? 1 : 0; } // accepted
  virtual void keep(UP &p) { p->v = 1; } // accepted
  virtual int wide(UP p) { return p->v; } // accepted
  virtual ~Base() = default;
};
struct Narrow : Base { int get(UP p) override { return p->v; } }; // refused
struct Empties : Base { void keep(UP _Nullable &p) override { p.reset(); } }; // refused
struct Wide : Base { int wide(UP _Nullable p) override { return p ? p->v : 0; } }; // accepted
