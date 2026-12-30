// Reading a _Nullable member, checked and unchecked.
#include <memory>
#include <optional>
#include <vector>

struct N { int v = 0; std::unique_ptr<int> _Nullable l; };
void clear(N &n) { n.l = nullptr; }
void look(const N &n) {}
int z1(N &n) { if (!n.l) return 0; clear(n); return *n.l; } // refused
int z2(N &n, N &m) { if (!n.l) return 0; clear(m); return *n.l; } // refused
int z3(N &n) { if (!n.l) return 0; look(n); return *n.l; } // refused
struct T { N n; int go() { if (!n.l) return 0; drop(); return *n.l; } void drop() { n.l = nullptr; } }; // refused
int z5(std::optional<int> &o, std::optional<int> &p) { if (!o) return 0; p.reset(); return *o; } // accepted
int z6(const N &n, N &m) { if (!n.l) return 0; clear(m); return *n.l; } // refused
int z7(const N &n, N &m) { if (!n.l) return 0; m.l = nullptr; return *n.l; } // refused
int z8(const std::optional<int> &n, std::optional<int> &m) { if (!n) return 0; m = std::nullopt; return *n; } // accepted
int z9(std::vector<N> &v) { N &a = v[0]; N &b = v[0]; if (!a.l) return 0; b.l = nullptr; return *a.l; } // refused
int z10(std::vector<N> &v) { if (!v[0].l) return 0; v[0].l = nullptr; return *v[0].l; } // refused
int z11(std::vector<N> &v, int i, int j) { if (!v[i].l) return 0; return *v[j].l; } // refused
int z12(std::vector<N> &v) { return *v[0].l; } // refused
int z13(std::unique_ptr<N> v) { return *v->l; } // refused
int z14(std::unique_ptr<N> v) { if (v->l) return *v->l; return 0; } // refused
int z15(std::vector<N> &v) { for (N &x : v) if (x.l) return *x.l; return 0; } // accepted
int z16(std::vector<N> &v) { for (N &x : v) return *x.l; return 0; } // refused
int z19(std::vector<std::optional<int>> &v) { for (auto &x : v) if (x) return *x; return 0; } // accepted
int z20() { std::optional<int> o = 1; return z8(o, o); } // refused
int z21(N &n) { return z7(n, n); } // refused
int z22(std::optional<int> &o) { return z5(o, o); } // refused
template <class T> void specialized(int *_Nullable o) {}
template <> void specialized<int>(int *_Nullable o) { *o = 1; } // refused
