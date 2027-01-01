// -std=c++23
// Nothing checks, when a std::expected is read, that it holds a value, or for error() that it holds none: the code does.
#include <expected>
#include <optional>
#include <string>
#include <vector>
using E = std::expected<std::string, int>;
struct M { E e = std::string("a"); int n = 0; };
E make(int n); void fill(E &e); void note();
int e1(const E &e) { return (*e).size(); } // refused
int e2(const E &e) { return e->size(); } // refused
int e3(E e) { return e->size(); } // refused
int e4(const M &m) { return m.e->size(); } // refused
int e5() { E e = std::string("a"); return e.error(); } // refused
int e6(const E &e) { return e.error(); } // refused
int e7(const E &e) { if (e) return e.error(); return 0; } // refused
int e8() { E e = std::string("a"); fill(e); return e->size(); } // refused
int e9() { E e = make(1); if (e) { fill(e); return e->size(); } return 0; } // refused
int f1(const std::vector<E> &v) { return v[0]->size(); } // refused
int f2(M &m) { if (!m.e) return 0; note(); return m.e->size(); } // accepted: note() is not given m
int k1(const E &e) { if (!e) return e.error(); return e->size(); } // accepted
int k2(const E &e) { return e ? int(e->size()) : e.error(); } // accepted
int k3(E e) { if (e.has_value()) return (*e).size(); return e.error(); } // accepted
int k4(const M &m) { if (m.e) return m.e->size(); return m.e.error(); } // accepted
int k5(const E &e) { return e.value().size() + e.value_or(std::string("b")).size(); } // accepted
std::expected<int, int> k6(int n) { E e = make(n); if (!e) return std::unexpected(e.error()); return int(e->size()); } // accepted
int k7(const std::vector<E> &v) { int n = 0; for (const E &e : v) if (e) n += e->size(); else n += e.error(); return n; } // accepted
int k8() { E e = std::unexpected(1); return e.error(); } // accepted
int k9(const std::optional<int> &o) { return *o; } // refused
int l1(int n) { if (auto e = make(n); e) return e->size(); else return e.error(); } // accepted
int l2(int n) { E e = make(n); while (!e) { if (e.error() > 3) return 0; e = make(n + 1); } return e->size(); } // accepted
struct T { std::vector<E> v; const E &at(std::size_t i) const { return v[i]; } };
int g1(const T &t) { if (t.at(0)) return t.at(1)->size(); return 0; } // refused
int g2(const T &t) { const E &r = t.at(0); if (r) return t.at(1)->size(); return 0; } // refused
int g3(const T &t) { const E &r = t.at(0); if (r) return r->size(); return r.error(); } // accepted
