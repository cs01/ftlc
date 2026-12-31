// -std=c++23
// Writes through a std::shared_ptr that has other owners.
#include <memory>
#include <string>
#include <thread>
struct Stats { int hits = 0; bool on = false; std::string name; };
static void two(int &a, int &b) { a = b; }
static void one(int &a) { a = 1; }
static int read(const int &a) { return a; }
void a1(std::shared_ptr<int> p) { auto q = p; ++*p; *p = 4; *q += *p; (*q)--; } // accepted
void a2(std::shared_ptr<Stats> p) { auto q = p; p->hits = 1; ++p->hits; q->on = !p->on; p->hits += q->hits; } // accepted
int a3(std::shared_ptr<int> p) { auto q = p; const int &r = *p; *q = 5; return r + read(*q); } // accepted
void a4(std::shared_ptr<int> p) { auto add = [p] { *p += 1; }; add(); } // accepted
void r1(std::shared_ptr<std::string> p) { auto q = p; *p = "text"; } // refused
void r2(std::shared_ptr<int> p) { auto q = p; two(*p, *q); } // refused
void r3(std::shared_ptr<int> p) { auto q = p; one(*p); } // refused
void r4(std::shared_ptr<Stats> p) { auto q = p; one(p->hits); } // refused
void r5(std::shared_ptr<Stats> p) { auto q = p; p->name += "x"; } // refused
void r6(std::shared_ptr<int> p) { auto q = p; int &r = *p; r = 4; } // refused
void r7(std::shared_ptr<Stats> p) { auto q = p; *p = Stats(); } // refused
void r8() { auto p = std::make_shared<int>(0); std::jthread t([p] { *p = 1; }); *p = 2; } // refused
void r9(std::shared_ptr<Stats> p) { auto q = p; int &r = p->hits; r++; } // refused
struct Base { int k = 0; };
struct Derived : Base { std::shared_ptr<int> _Nullable n; explicit Derived(std::shared_ptr<int> x) : n(x) {} };
struct Task { virtual ~Task() = default; virtual void run() {} };
void h1() { auto x = std::make_shared<int>(0); std::shared_ptr<const int> c = x; *x = 1; } // refused
void h2() { std::shared_ptr<const int> c = std::make_shared<int>(0); std::jthread t([c] { (void)*c; }); } // accepted
void h3() { auto x = std::make_shared<Stats>(); std::shared_ptr<const Stats> c; c = x; } // refused
void h4(std::shared_ptr<int> n) { std::shared_ptr<const Base> p = std::make_shared<Derived>(n); } // refused
void h5() { std::shared_ptr<Base> p = std::make_shared<Base>(); std::shared_ptr<Base> q = p; } // accepted
void h6(std::unique_ptr<Task> t) { std::jthread j([t = std::move(t)]() mutable { if (t) t->run(); }); } // refused
void h7(std::unique_ptr<Base> t) { std::jthread j([t = std::move(t)]() mutable { if (t) t->k = 1; }); } // accepted
