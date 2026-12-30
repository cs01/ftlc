// std::span, std::array and std::string_view from the built-in library.
#include <array>
#include <span>
#include <string>
#include <string_view>
#include <vector>

int sum(std::span<const int> s) { int t = 0; for (int x : s) t += x; return t; }

int bad_span_push(std::vector<int> v) {
    std::span<int> s = v; // refused
    v.push_back(1);
    return s[0];
}
int bad_span_clear(std::vector<int> v) {
    std::span<const int> s(v); // refused
    v.clear();
    return sum(s);
}
int bad_span_first(std::vector<int> v) {
    auto s = std::span<int>(v).first(1); // refused
    v.assign(2, 1);
    return s[0];
}
int bad_span_element(std::vector<int> v) {
    int &r = std::span<int>(v)[0]; // refused
    v.resize(9);
    return r;
}
std::span<const int> bad_span_return() {
    std::vector<int> v{1, 2};
    return v; // refused
}
std::span<const int> bad_span_array() {
    std::array<int, 2> a{1, 2};
    return a; // refused
}
int bad_span_scope() {
    std::span<const int> s;
    {
        std::vector<int> v{1, 2};
        s = v; // refused
    }
    return sum(s);
}
int bad_span_move(std::vector<int> v) {
    std::span<const int> s = v; // refused
    std::vector<int> w = std::move(v);
    return sum(s) + sum(w);
}
int &bad_array_return() {
    std::array<int, 2> a{1, 2};
    return a[0]; // refused
}
int bad_array_scope() {
    std::string_view w;
    {
        std::array<std::string, 2> a{"x", "y"};
        w = a[1]; // refused
    }
    return static_cast<int>(w.size());
}
int bad_array_strings(std::array<std::string, 2> a) {
    std::string_view w = a[0]; // refused
    a[0] += "x";
    return static_cast<int>(w.size());
}
int bad_array_fill(std::array<std::string, 2> a) {
    std::string_view w = a[0]; // refused
    a.fill("x");
    return static_cast<int>(w.size());
}

int good_span(std::vector<int> v) { // accepted
    v.push_back(2);
    std::span<int> s = v;
    s[0] = 4;
    for (int &x : s) x += 1;
    return sum(s) + sum(v) + sum(s.subspan(1));
}
std::span<const int> good_span_through(std::span<const int> s) { return s.first(1); } // accepted
int good_span_done(std::vector<int> v) { // accepted
    int n = sum(v);
    v.push_back(n);
    return sum(v);
}
int good_array() { // accepted
    std::array<int, 3> a{1, 2, 3};
    a[1] = 5;
    for (int &x : a) x += 1;
    int t = 0;
    for (std::size_t i = 0; i < a.size(); ++i) t += a[i];
    return t + a.at(2) + sum(a) + a.front();
}
int refused_array_strings() {
    std::array<std::string, 2> a{"x", "y"};
    a[0] += a[1]; // refused
    std::string_view w = a[0];
    return static_cast<int>(w.size());
}
bool good_view_ops(std::string_view a, std::string_view b) { // accepted
    return a == b || a.starts_with("x") || a.find('y') != std::string_view::npos || (!b.empty() && b.front() == 'z');
}
std::string_view good_view_trim(std::string_view s) { // accepted
    while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
    while (!s.empty() && s.back() == ' ') s.remove_suffix(1);
    return s;
}
