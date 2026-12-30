// printf and fprintf become calls of the runtime, one a piece of the format: each still needs text that ends in a zero.
#include <cstdio>
#include <memory_resource>
#include <string>
#include <string_view>
#include <vector>
#include <array>
std::string mk();
void a(std::string_view s) { std::printf("%s\n", s.data()); } // refused
void b(const std::vector<char> &s) { std::printf("%s\n", s.data()); } // refused
void c(const std::array<char, 3> &s) { std::printf("%s", s.data()); } // refused
void d(const std::string &s, bool k, const char *p) { std::printf("%s", k ? s.c_str() : p); } // refused
void e(const std::string &s, bool k) { std::printf("%s\n", k ? s.c_str() : "none"); } // accepted
void f() { std::printf("%s and %s\n", mk().c_str(), "x"); } // accepted
void g(const std::string &s) { std::printf("%s", &s[1]); } // refused
void h(const std::string &s) { std::printf("%.*s\n", 3, s.c_str()); } // accepted
void i(std::string_view s) { std::printf("%.*s\n", (int)s.size(), s.data()); } // refused
void j(std::string s) { std::printf("%s %d\n", s.c_str(), (s += "abcdefghijklmnopqrstuvwxyz", 3)); } // refused
void k(const std::string &s) { std::fprintf(stderr, "%d %s\n", 3, s.c_str()); } // accepted
void l() { std::FILE *f = std::fopen("x", "r"); std::fprintf(f, "%d", 3); } // refused
void m(const std::pmr::string &s) { std::printf("%s\n", s.c_str()); } // accepted
void n(char *b) { std::sprintf(b, "%d", 3); } // refused
void o() { char b[4]; std::snprintf(b, sizeof b, "%d", 3); } // refused
void q(void *p) { std::printf("%p\n", p); } // accepted
void r(long i) { std::printf("%s", reinterpret_cast<const char *>(i)); } // refused
void s(std::string_view v) { std::printf("%s\n", std::string(v).c_str()); } // accepted
void u_a() { std::puts("x"); } // accepted
void u_b() { std::printf("x\n"); } // accepted
void u_c() { std::printf("%s\n", "abc"); } // accepted
void u_d(const std::string &s) { std::puts(s.c_str()); } // accepted
void u_e(const std::string &s) { std::printf("%s\n", s.c_str()); } // accepted
void u_f(int i) { std::printf("%d\n", i); } // accepted
void u_g(unsigned long i) { std::printf("%lu %5.2f %c\n", i, 2.0, 'c'); } // accepted
void u_h() { std::putchar('c'); } // accepted
void u_i(const std::string &s) { std::printf("%s", s.c_str()); } // accepted
void u_j() { std::fputs("x", stdout); } // accepted
void u_k() { std::fprintf(stderr, "x %d\n", 3); } // accepted
void u_l(unsigned i, long k, long long m, unsigned long long n) { std::printf("%u", i); std::printf("%ld", k); std::printf("%lld\n", m); std::printf("%llu", n); std::printf("%x", i); std::printf("%zu\n", sizeof(int)); std::printf("%f", 2.0);std::printf("%g\n", 2.0); } // accepted
void u_m(const char *p) { std::printf("%s", p); } // refused
void u_n(const char *p) { std::puts(p); } // refused
void u_o(const std::string &s) { std::printf("%s", s.data()); } // accepted
void u_p() { char b[2] = {'a', 'b'}; std::printf("%s", b); } // refused
void u_q(const std::string &s) { const char *c = s.c_str(); std::printf("%s\n", c); } // refused
void u_r() { const char *c; { std::string s = "x"; c = s.c_str(); } std::printf("%s\n", c); } // refused
void u_s(std::string v) { const char *c = v.c_str(); v += "y"; std::printf("%s\n", c); } // refused
void u_t(const std::string &s) { std::fprintf(stderr, "%s\n", s.c_str()); } // accepted
void u_v(const char *p) { std::printf("%5s", p); } // refused
void u_w(const std::string &s) { std::printf("%5s|%-9s\n", "abc", s.c_str()); } // accepted
void u_x() { char b[2] = {'a', 'b'}; std::printf("%-9s", b); } // refused
void u_y(const std::string &a, const std::string &b) { std::printf("%s and %s: %d\n", a.c_str(), b.c_str(), 3); } // accepted
void u_z() { std::printf("%s and %s\n", mk().c_str(), "x"); } // accepted
void u_a1() { const char *c = mk().c_str(); std::printf("%.3s\n", c); } // refused
