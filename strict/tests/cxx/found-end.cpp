// What the end of a function and a promise about it may do.
#include <string>
enum class E { A, B };
int g0(int n) { switch (n) { case 1: return 1; } } // refused
std::string g1(E e) { switch (e) { case E::A: return "a"; case E::B: return "b"; } } // accepted
int g2(int n) { if (n == 1) __builtin_unreachable(); return n; } // refused
