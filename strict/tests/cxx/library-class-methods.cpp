// What a library's own class could keep of an argument, a range that is another class of the program, and an owner of views.
#include <algorithm>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>
#include <noted/keeps.h>
char a1() { std::string a(100, 'a'); Keeps::Ref r(a); r.reset(std::string(100, 'b')); return r.first(); } // refused
char a2() { std::string a(100, 'a'); Keeps::Ref r(a); r <<= std::string(100, 'b'); return r.first(); } // refused
char a3() { std::string a(100, 'a'); Keeps::Ref r(a); r.skip(2); return r.first(); } // accepted
char b1() { Keeps::Cache c; c.remember(std::string(100, 'k')); return c.first(); } // refused
char b2() { Keeps::Cache c; c.add('k'); return c.first(); } // accepted
int c1() { std::vector<int> v(4); return ~v; } // refused
struct Two { std::vector<int> a = std::vector<int>(2), b = std::vector<int>(64); auto begin() { return a.begin(); } auto end() { return b.end(); } };
struct Outer { Two in; auto begin() { return in.begin(); } auto end() { return in.end(); } };
struct One { std::vector<int> a = std::vector<int>(2); auto begin() { return a.begin(); } auto end() { return a.end(); } };
struct Around { One in; auto begin() { return in.begin(); } auto end() { return in.end(); } };
void d1() { One s; std::ranges::sort(s); } // accepted
void d2() { Outer s; std::ranges::sort(s); } // refused
void d3() { Around s; for (int x : s) (void)x; } // refused
class [[gsl::Owner(std::string_view)]] Box {
    std::string_view *p_ = nullptr;
public:
    Box() = default;
    Box(const Box &) = delete;
    Box &operator=(const Box &) = delete;
    __unsafe ~Box() { std::free(p_); }
};
void e1() { Box b; } // refused
