// -std=c++23
// Library functions that are safe with some arguments only, and names that are refused wherever they stand.
#include <any>
#include <bit>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
void on_pipe(int) {}
void a1() { std::signal(SIGPIPE, SIG_IGN); } // accepted
void a2() { std::signal(SIGPIPE, on_pipe); } // refused
void a3() { std::signal(SIGTERM, SIG_IGN); } // refused
void b1() { std::fflush(stdout); std::fflush(stderr); } // accepted
void b2() { std::fflush(nullptr); } // refused
int c1() { return int(std::strlen("ab")) + std::atoi("12"); } // accepted
int c2() { return int(std::strlen(nullptr)); } // refused
int c3() { return std::strcmp(NULL, "a"); } // refused
int c4() { return std::atoi(0); } // refused
void d1() { std::ios::sync_with_stdio(false); } // refused
std::any d2() { return std::any(std::in_place_type<int>, 3); } // refused
std::any d3() { return std::any(3); } // accepted
int e1(unsigned x) { return __builtin_clz(x); } // refused
int e2(unsigned x) { return std::countl_zero(x); } // accepted
