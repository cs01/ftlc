// Cases --strict accepted and Safe C++ 0.5.32 refused, when they were first compared (strict/cxx-diff.sh).
#include <string>
#include <vector>
#include <array>
#include <span>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string_view>
using S = std::string; using VI = std::vector<int>; using VS = std::vector<S>;
void a1(S &s) { s[0] = 'a'; } // refused
void a6(S &s) { char &c = s[0]; c = 'a'; } // refused
void a7(S &s) { s[0]++; } // refused
void a8(S &s) { ++s[0]; } // refused
void a9(S &s) { s[0] += 1; } // refused
void a10(S &s) { std::swap(s[0], s[1]); } // refused
void a12(VS &v) { v[0][0] = 'a'; } // refused
char &a14(S &s) { return s[0]; } // refused
void g(char &c); void a16(S &s) { g(s[0]); } // refused
void g2(const char &c); void a17(S &s) { g2(s[0]); } // refused
void b13(S &s) { s.append(s, 0, 1); } // refused
void b15(S &s) { std::string_view w = s; s.append(w); } // refused
void b16(S &s) { s.replace(0, 1, s); } // refused
void b17(S &s) { s.assign(s); } // refused
void b23(VS &v) { v[0].append(v[1]); } // refused
void b27(VI &v) { v.insert(v.end(), 3u, 1); } // refused
bool c3(const VI &v) { return v.data() == nullptr; } // refused
S c13(const S &v) { return S(v.data(), v.size()); } // refused
void c15(const S &v) { std::puts(v.data()); } // refused
int c17(const S &v) { return std::strcmp(v.c_str(), v.data()); } // refused
void c22(double d) { std::printf("%d", d); } // refused
void c23(long d) { std::printf("%d", d); } // refused
void c32() { std::printf("%p", (void *)nullptr); } // refused
void c33() { std::printf("%s", nullptr); } // refused
void c34(int d) { std::fprintf(stderr, "%s", d); } // refused
