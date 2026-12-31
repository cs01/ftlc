// flags: -std=c++23
// A value that is not one of the expected ones: an enum with a number no case names, and an expected that holds an error.
#include <expected>
#include <vector>
enum class E { A, B };
int e1(E e, std::vector<int> &v) { int &r = v[0]; switch (e) { case E::A: return 1; case E::B: return 2; } v.resize(9000); return r; } // refused
int e2(E e) { switch (e) { case E::A: return 1; case E::B: return 2; } } // accepted
int e3(E e) { int n; switch (e) { case E::A: n = 1; break; case E::B: n = 2; break; } return n; } // refused
int e4(E e) { int n = 0; switch (e) { case E::A: n = 1; break; case E::B: n = 2; break; } return n; } // accepted
struct P { int x = 0; };
int x1(int n) { std::expected<P, int> e = P{}; if (n) e = std::unexpected(n); return e->x; } // refused
int x2(int n) { std::expected<P, int> e = P{}; if (n) e = P{}; return e->x; } // accepted
int x3(int n) { std::expected<P, int> e = std::unexpected(n); return e ? e->x : 0; } // accepted
