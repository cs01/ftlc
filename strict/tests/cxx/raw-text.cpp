// Raw pointers handed to streams and string operations.
#include <filesystem>
#include <iostream>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using S = std::string;
void b1(std::ostream &o, const S &s) { o.write(s.data(), 1); } // refused
void b2(std::ostream &o) { o.write("abc", 10); } // refused
void b3(std::ostream &o) { o.write("abc", 3); } // refused
void b4(std::istream &i) { char b[4]; i.read(b, 9); } // refused
void b5(std::istream &i) { char b[4]; i.getline(b, 9); } // refused
void b6(std::istream &i) { S s(4, 'x'); i.read(&s[0], 9); } // refused
void b7(std::ostream &o, const S &s) { o << s.data(); } // refused
void b8(std::ostream &o, const S &s) { o << s.c_str(); } // refused, stricter than Safe C++
void b9(std::ostream &o, const char *p) { o << p; } // refused
void b10(std::ostream &o, const std::string_view p) { o << p.data(); } // refused
void b11(std::ostream &o) { o << "abc" << 'c' << S("x") << std::string_view("y"); } // accepted
void b12(std::istream &i) { char b[4]; i >> b; } // refused
void b13(std::istream &i) { char c = 0; i.get(c); i.ignore(3); i.peek(); } // refused
void b14(std::ostream &o) { char b[3] = {'a', 'b', 'c'}; o << b; } // refused
bool b15(const S &s) { char b[3] = {'a', 'b', 'c'}; return s == b; } // refused
S b16(const S &s) { char b[3] = {'a', 'b', 'c'}; return s + b; } // refused
S b17(const S &s) { return s + s.c_str(); } // refused, stricter than Safe C++
bool b18(const S &s) { return s.find(s.data()) == 0; } // refused
void b19(const std::filesystem::path &p) { for (const auto &e : std::filesystem::directory_iterator(p)) (void)e.path(); } // refused, stricter than Safe C++
void b20(const std::filesystem::path &p) { std::filesystem::directory_iterator d(p); for (const auto &e : d) (void)e.path(); } // refused, stricter than Safe C++
