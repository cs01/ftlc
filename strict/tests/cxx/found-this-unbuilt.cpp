// -std=c++23
// While the members are being made, 'this' is an object that is not built yet.
#include <memory>
#include <string>
struct A; int peek(const A &a);
struct A { int n = peek(*this); std::unique_ptr<int> p = std::make_unique<int>(1); }; // refused
struct B { int n = 1; int m = this->n; }; // refused
struct C { std::unique_ptr<int> p; int n = 0; explicit C(int k) : p(std::make_unique<int>(k)), n(this->get()) {} int get() const { return *p; } }; // refused
struct E { int n = [this] { return 1; }(); }; // refused
struct F { int n = 1; int m = n + 1; }; // accepted
struct G { std::unique_ptr<int> p; int n = 0; explicit G(int k) : p(std::make_unique<int>(k)) { this->n = k; n = this->get(); } int get() const { return *p; } }; // accepted
struct H { std::string s; explicit H(std::string t) : s(std::move(t)) {} H &self() { return *this; } }; // accepted
