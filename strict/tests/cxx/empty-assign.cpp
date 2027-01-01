// Emptying a pointer member of an object that a container or pointer holds.
#include <memory>
#include <vector>

struct N { int v = 0; std::unique_ptr<int> l = std::make_unique<int>(1); };
void y1(N &n, std::unique_ptr<int> a) { n.l = std::move(a); } // accepted: callers pass one that is not empty
void y2(std::unique_ptr<int> a) { N n; n.l = std::move(a); } // accepted: callers pass one that is not empty
void y3(std::unique_ptr<int> a) { auto n = std::make_unique<N>(); n->l = std::move(a); } // accepted: callers pass one that is not empty
void y4(std::vector<N> &n, std::unique_ptr<int> a) { n[0].l = std::move(a); } // accepted: callers pass one that is not empty
void y5() { auto n = std::make_unique<N>(); n->l = nullptr; } // refused
void y6(std::vector<N> &n) { n[0].l = nullptr; } // refused
void y7(std::unique_ptr<N> &n) { n->l.reset(); } // refused
void y8(std::vector<N> &n) { auto x = std::move(n[0].l); } // refused
void y9(std::vector<N> &n) { for (N &x : n) x.l = nullptr; } // refused
int y10(std::unique_ptr<int> a) { return *a; } // accepted
