// Moving whole objects that hold a pointer.
#include <memory>
#include <utility>
#include <vector>

struct N { int v = 0; std::unique_ptr<int> l = std::make_unique<int>(1); };
void r1(N n) { auto x = std::move(n.l); } // accepted, refused by Safe C++
void r2() { N n; auto x = std::move(n.l); } // accepted, refused by Safe C++
void r3() { N n; N m = std::move(n); } // accepted
int r4() { N n; N m = std::move(n); return n.v; } // refused
int r5(std::vector<N> &v) { N n; v.push_back(std::move(n)); return n.v; } // refused
void r6(std::vector<N> &v) { N n; v.push_back(std::move(n)); } // accepted
void r7(std::vector<N> &v) { N n; v.insert(v.begin(), std::move(n)); } // accepted
void r8(std::vector<N> &v) { v.push_back(N{}); } // accepted
void r9(std::vector<N> &v, N &n) { v.push_back(std::move(n)); } // refused
void r10(std::vector<N> &v) { N n; N &m = n; v.push_back(std::move(m)); *n.l = 1; } // refused
void r11(std::vector<N> &v, N &n) { v[0] = std::move(n); } // refused
void r12(std::vector<N> &v) { N n; v[0] = std::move(n); } // accepted
void r13(std::vector<N> &v, std::vector<N> &w) { v.push_back(std::move(w[0])); } // refused
struct W { N n; };
void r14(std::vector<N> &v, W &w) { v.push_back(std::move(w.n)); } // refused
void r15(std::vector<N> &v) { W w; v.push_back(std::move(w.n)); } // accepted, refused by Safe C++
int r16(std::vector<N> &v) { W w; v.push_back(std::move(w.n)); return *w.n.l; } // refused
int r17(N n) { N m = std::move(n); return *n.l + *m.l; } // refused
int r18(bool b) { N n; if (b) { N m = std::move(n); } return *n.l; } // refused
int r19() { N n; for (int i = 0; i < 2; ++i) { N m = std::move(n); } return 0; } // refused
int r20() { N n; N m = std::move(n); n = N{}; return *n.l + *m.l; } // refused, stricter than Safe C++
struct Z { N n; N take() { return std::move(n); } }; // refused
struct Z2 { N n; N take() { N m = std::move(n); return m; } }; // refused
void r21(const N &a) { N n; auto f = [&] { N m = std::move(n); }; f(); f(); } // refused, stricter than Safe C++
int r22() { N n; auto x = std::move(n).l; return *n.l; } // refused
