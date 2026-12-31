// -std=c++23
// Two threads that only read one const object still write the same memory through a pointer inside it.
#include <memory>
#include <thread>
#include <vector>
struct Plain { std::unique_ptr<const int> n = std::make_unique<const int>(1); std::vector<int> v; int get() const { return *n; } };
int a1() { auto p = std::make_shared<const std::vector<std::unique_ptr<int>>>(); std::jthread t([p] { for (const auto &x : *p) ++*x; }); return 0; } // refused
struct Tree { std::unique_ptr<int> n = std::make_unique<int>(0); int get() const { return *n; } };
int a2() { auto p = std::make_shared<const Tree>(); std::jthread t([p] { p->get(); }); return p->get(); } // refused
int g1() { auto p = std::make_shared<const std::vector<int>>(3, 1); std::jthread t([p] { p->at(0); }); return p->at(1); } // accepted
int g2() { auto p = std::make_shared<const Plain>(); std::jthread t([p] { p->get(); }); return p->get(); } // accepted
