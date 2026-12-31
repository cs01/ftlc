// Each hole these show was closed by the rule named, not by a case of its own.
#include <any>
#include <array>
#include <exception>
#include <memory>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>
void take(const std::string& s);
struct Named { std::string s; int n = 0; };
// Given a part of a variant to write to, its caller may change all of it.
void a1() { std::variant<std::vector<int>, int> v{std::vector<int>{1}}; auto& b = std::get<0>(v); std::get<0>(v).clear(); take(std::to_string(b.size())); } // refused
void a2() { std::variant<int, std::string> v{std::string("a")}; auto& b = std::get<1>(v); std::get<1>(v) = "q"; take(b); } // refused
void a3() { std::variant<int, std::string> v{std::string("a")}; std::get<1>(v) = "q"; auto& b = std::get<1>(v); take(b); } // accepted
void a4() { const std::variant<int, std::string> v{std::string("a")}; const auto& b = std::get<1>(v); const auto& c = std::get<1>(v); take(b); take(c); } // accepted
// A new value for all of an array is one for each element.
void b1() { std::array<std::string, 2> a{}; auto& b = a[0]; a = {}; take(b); } // refused
void b2() { std::array<std::string, 2> a{}; a = {}; auto& b = a[0]; take(b); } // accepted
void b3() { std::array<Named, 2> a{}; auto& b = a[0].s; a[0].n = 1; take(b); } // accepted
// Moved into an aggregate.
struct Held { std::unique_ptr<int> f; };
int c1() { auto o = std::make_unique<int>(1); Held a{std::move(o)}; return *o; } // refused
int c2() { auto o = std::make_unique<int>(1); std::array<std::unique_ptr<int>, 1> a{std::move(o)}; return *o; } // refused
int c3() { auto o = std::make_unique<int>(1); std::vector<Held> v; v.push_back({std::move(o)}); return *o; } // refused
int c4() { auto o = std::make_unique<int>(1); Held a = {.f = std::move(o)}; return *a.f; } // accepted
// A number is written where it stands; whatever has an inside is not changed through a shared_ptr that may have other owners.
void d1(std::shared_ptr<int> p) { *p = 4; } // accepted
void d2(std::shared_ptr<int> p) { ++*p; } // accepted
void d3(std::shared_ptr<int> p) { (*p)--; } // accepted
void d4(std::shared_ptr<Named> p) { p->n = 4; } // accepted
void d5(std::shared_ptr<Named> p) { ++p->n; } // accepted
void d6() { auto p = std::make_shared<int>(1); ++*p; *p = 2; } // accepted
void d7(std::unique_ptr<int> p) { ++*p; } // accepted
// A pointer in a base class is a member as much as one in the class.
struct Base { std::unique_ptr<int> o; Base() : o(std::make_unique<int>(3)) {} };
struct Derived : Base { int k = 0; };
void e1(Derived& d) { auto x = std::move(d.o); } // refused
void e2(Derived& d) { d.o.reset(); } // refused
void e3(Derived& d) { d.o = std::make_unique<int>(4); } // accepted
// What a class that hides its type holds may be shared with this thread.
void f1() { std::any a = 1; std::jthread t([](std::any x) { (void)x.has_value(); }, a); } // refused
void f2() { std::any a = 1; std::jthread t([a] { (void)a.has_value(); }); } // refused
struct Any { std::any a; };
struct Above : Any {};
void f3() { Above a; std::jthread t([a] { (void)a.a.has_value(); }); } // refused
void f4() { std::string a; std::jthread t([a] { take(a); }); } // accepted
// A constructor, an assignment and a '&&' method may leave their own object's members empty, and nobody else's pointers.
struct Pack { std::unique_ptr<int> o = std::make_unique<int>(1); };
struct G1 { explicit G1(std::unique_ptr<int> &o) { Held h{std::move(o)}; } }; // refused
struct G2 { explicit G2(Pack &p) { auto q = std::move(p.o); } }; // refused
struct G3 { void f(Pack &p) && { auto q = std::move(p.o); } }; // refused
struct G4 { std::unique_ptr<int> o; G4(G4 &&x) : o(std::move(x.o)) {} std::unique_ptr<int> take() && { return std::move(o); } }; // accepted
// What a lambda captured may have been emptied by an earlier call of it.
int h1() { auto run = [o = std::make_unique<int>(1)]() mutable { Held h{std::move(o)}; return *h.f; }; return run() + run(); } // refused
void h2() { auto run = [o = std::make_unique<int>(1)]() mutable { return std::move(o); }; auto a = run(); } // refused
int h3() { auto run = [o = std::make_unique<int>(1)] { return *o; }; return run(); } // accepted
