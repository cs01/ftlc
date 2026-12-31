// Calls that have one safe use, and what turns the checks off.
#include <chrono>
#include <csignal>
#include <iomanip>
#include <iostream>
#include <locale>
#include <sstream>
#include <string>
#include <fcntl.h>
std::string a1() { return std::operator""s("ab", 200); } // refused
std::string a2() { using namespace std::literals; return "ab"s; } // accepted
void b1() { std::locale::global(std::locale()); } // refused
std::chrono::seconds c1(std::chrono::duration<double> m) { return std::chrono::duration_cast<std::chrono::seconds>(m); } // refused
std::chrono::seconds c2(std::chrono::milliseconds m) { return std::chrono::duration_cast<std::chrono::seconds>(m); } // accepted
void d1(std::ostringstream &o, int n) { o << std::setprecision(n) << 1.5; } // refused
void d2(std::ostringstream &o) { o << std::setprecision(1001) << 1.5; } // refused
void d3(std::ostringstream &o) { o << std::setprecision(1000) << 1.5; } // accepted
void e1() { signal(SIGPIPE, SIG_IGN); } // accepted
bool e2() { return signal(SIGPIPE, SIG_IGN) == SIG_ERR; } // refused
void e3() { (void)signal(SIGPIPE, SIG_IGN); } // refused
int f1(int fd) { return fcntl(fd, F_GETFL); } // accepted
int f2(int fd, int flags) { return fcntl(fd, F_SETFL, flags | O_NONBLOCK); } // accepted
int f3(int fd) { return fcntl(fd, F_DUPFD, 0); } // refused
int f4(int fd, int c) { return fcntl(fd, c); } // refused
int g1(int p) { [[assume(p > 2)]]; return p; } // refused
struct S { int n = 0; };
int h1(S &s) { int S::*p = &S::n; return s.*p; } // refused
#undef _LIBCPP_HARDENING_MODE // refused
#pragma GCC diagnostic ignored "-Wuninitialized" // refused
#pragma clang diagnostic push // accepted
#pragma clang diagnostic ignored "-Wdangling-gsl" // accepted
#pragma clang diagnostic pop // accepted
const char *const i2 = "text"; // accepted
