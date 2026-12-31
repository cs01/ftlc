// begin() of a class says nothing about what else it does, and an __unsafe function what it may point a view at.
#include <string_view>
#include <vector>
struct Cow { std::vector<int> v; void detach() { v.reserve(100); } auto begin() { detach(); return v.begin(); } auto end() { return v.end(); } };
struct Plain { std::vector<int> v; auto begin() { return v.begin(); } auto end() { return v.end(); } };
int s1(Cow &c) { int s = 0; for (int x : c) s += x; return s; } // refused
int s2(Plain &c) { int s = 0; for (int x : c) s += x; return s; } // accepted
__unsafe void u1(std::string_view &sv) {} // refused
__unsafe void u2(const std::string_view &sv) {} // accepted
template <class T> __unsafe void u3(T &&sv) {} // refused
template <class T> __unsafe void u4(const T &sv) {} // accepted
void u5() { std::string_view s = "a"; u3(s), u4(s); }
__unsafe void u6(std::vector<std::string_view> &sv) {} // refused
__unsafe std::string_view u7(std::string_view sv [[clang::lifetimebound]]) { return sv; } // accepted
