// 'operator=' is a name: a body after its parameters isn't a compound literal.
#include <string>
struct A { int n = 0; A &operator=(int k) { n = k; return *this; } };
struct B { std::string s; B &operator=(const std::string &t); };
B &B::operator=(const std::string &t) { s = t; return *this; }
int f1() { A a; a = 3; B b; b = std::string("x"); return a.n; } // accepted
struct C { int n = 0; };
int f2() { C c = (C){1}; return c.n; } // refused
