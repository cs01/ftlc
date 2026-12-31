// A raw pointer to text with a length that nothing shows the text to have, wherever the string or view is built.
#include <optional>
#include <string>
#include <string_view>
#include <utility>
struct S { std::string s; };
std::string a1(const std::string &t) { return std::string(t.c_str(), 100); } // refused
int a2(const std::string &t) { S x{{t.c_str(), 100}}; return int(x.s.size()); } // refused
std::string a3(const std::string &t) { return t.substr(0, 100); } // accepted
int b1() { std::optional<std::string> o{std::in_place, "ab", 100}; return int(o->size()); } // refused
int b2() { std::optional<std::string> o{"ab"}; return int(o->size()); } // accepted
std::pair<std::string, int> c1(const char *p) { return std::pair<std::string, int>{p, 1}; } // refused
std::pair<std::string, int> c2(const char *p) { return {p, 1}; } // refused
std::pair<std::string, int> c3() { return {"ab", 1}; } // accepted
struct K { int n = 0; std::string_view v; };
constexpr std::string_view d1("ab", 100); // refused
constexpr std::string_view d2 = std::string_view("abc").substr(1); // accepted
constexpr std::string_view d3[] = {std::string_view("ab"), std::string_view("ab", 100)}; // refused
constexpr K d4{1, std::string_view("ab", 100)}; // refused
constexpr K d5{1, "ab"}; // accepted
int d6() { constexpr std::string_view s("ab", 100); return int(s.size()); } // refused
constexpr std::wstring_view d7 = L"abc"; // accepted
