// std::vector from the built-in library: what ends a borrow of its elements.
#include <algorithm>
#include <string>
#include <utility>
#include <vector>

struct Item { std::string name; int count = 0; };
int len(const std::string &s) { return static_cast<int>(s.size()); }
void grow(std::vector<int> &v) { v.push_back(1); }
int sum(const std::vector<int> &v) { int t = 0; for (int x : v) t += x; return t; }

int bad_reserve(std::vector<int> v) {
    int &r = v.front(); // refused
    v.reserve(100);
    return r;
}
int bad_at(std::vector<int> v) {
    int &r = v.at(0); // refused
    v.push_back(2);
    return r;
}
int bad_back(std::vector<int> v) {
    const int &r = v.back(); // refused
    v.pop_back(); // refused, stricter than Safe C++
    return r;
}
int bad_insert(std::vector<int> v) {
    int &r = v[0]; // refused
    v.insert(v.begin(), 7);
    return r;
}
int bad_erase(std::vector<int> v) {
    int &r = v[0]; // refused
    v.erase(v.begin()); // refused, stricter than Safe C++
    return r;
}
int bad_assign(std::vector<int> v, const std::vector<int> &w) {
    int &r = v[0]; // refused
    v = w;
    return r;
}
int bad_assign_list(std::vector<int> v) {
    int &r = v[0]; // refused
    v = {1, 2, 3};
    return r;
}
int bad_assign_n(std::vector<int> v) {
    int &r = v[0]; // refused
    v.assign(3, 4);
    return r;
}
int bad_swap(std::vector<int> v, std::vector<int> w) {
    int &r = v[0]; // refused
    v.swap(w);
    return r;
}
int bad_emplace(std::vector<Item> v) {
    Item &r = v[0]; // refused
    v.emplace_back();
    return r.count;
}
int bad_move_out(std::vector<int> v) {
    int &r = v[0]; // refused
    std::vector<int> w = std::move(v);
    return r + static_cast<int>(w.size());
}
int bad_use_after_move(std::vector<int> v) {
    std::vector<int> w = std::move(v);
    return static_cast<int>(v.size() + w.size()); // refused
}
int bad_push_after_move(std::vector<int> v) {
    std::vector<int> w = std::move(v);
    v.push_back(1); // refused
    return sum(w);
}
int bad_element_string(std::vector<std::string> v) {
    const std::string &s = v[0]; // refused
    v.push_back("x");
    return len(s);
}
int bad_element_field(std::vector<Item> v) {
    const std::string &s = v[0].name; // refused
    v.clear();
    return len(s);
}
int bad_iterator(std::vector<int> v) {
    auto it = v.begin(); // refused
    v.push_back(3);
    return *it; // refused, stricter than Safe C++
}
int bad_loop(std::vector<int> v) {
    for (int &x : v) // refused
        if (x == 1) v.push_back(x);
    return 0;
}
int bad_loop_erase(std::vector<int> v) {
    for (auto it = v.begin(); it != v.end(); ++it) // refused
        if (*it == 1) v.erase(it); // refused, stricter than Safe C++
    return 0;
}
int bad_call(std::vector<int> v) {
    int &r = v[0]; // refused
    grow(v);
    return r;
}
int &bad_return() {
    std::vector<int> v{1, 2};
    return v[0]; // refused
}
int bad_inner(std::vector<std::vector<int>> v) {
    int &r = v[0][0]; // refused
    v.push_back({});
    return r;
}
int bad_inner_change(std::vector<std::vector<int>> v) {
    int &r = v[0][0]; // refused
    v[0].push_back(1);
    return r;
}

int good_index(const std::vector<int> &v, std::size_t i) { return i < v.size() ? v[i] : 0; } // accepted
int good_at(const std::vector<int> &v) { return v.at(2); } // accepted
int good_loop(const std::vector<int> &v) { // accepted
    int t = 0;
    for (std::size_t i = 0; i < v.size(); ++i) t += v[i];
    for (int x : v) t += x;
    return t;
}
void good_write(std::vector<int> &v) { for (int &x : v) x += 1; } // accepted
int good_borrow_then_change(std::vector<int> v) { // accepted
    int &r = v[0];
    r = 4;
    v.push_back(r);
    return v.back();
}
int good_retake(std::vector<int> v) { // accepted
    int x = v[0];
    v.push_back(x);
    int &r = v[0];
    return r + x;
}
int good_move_then_assign(std::vector<int> v) { // accepted
    std::vector<int> w = std::move(v);
    v = {1, 2};
    v.push_back(3);
    return sum(v) + sum(w);
}
int good_move_then_clear(std::vector<int> v) { // accepted
    std::vector<int> w = std::move(v);
    v.clear();
    v.push_back(3);
    return sum(v) + sum(w);
}
std::vector<std::string> good_build(int n) { // accepted
    std::vector<std::string> out;
    out.reserve(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) out.push_back(std::to_string(i));
    return out;
}
int good_items(std::vector<Item> v) { // accepted
    v.push_back(Item{"a", 1});
    v.emplace_back();
    v.back().name = "b";
    v[0].count += 2;
    int t = 0;
    for (const Item &i : v) t += i.count + len(i.name);
    v.pop_back();
    return t;
}
void good_erase(std::vector<int> &v) { // accepted
    auto it = v.begin();
    while (it != v.end()) {
        if (*it == 1) it = v.erase(it);
        else ++it;
    }
}
int good_sort(std::vector<int> v) { // accepted
    std::sort(v.begin(), v.end());
    return v.front();
}
int good_two(std::vector<int> v, std::vector<int> w) { // accepted
    int &r = v[0];
    w.push_back(r);
    return r + w.back();
}
int good_nested(std::vector<std::vector<int>> v) { // accepted
    v[0].push_back(1);
    v.push_back({1, 2});
    int t = 0;
    for (const auto &row : v)
        for (int x : row) t += x;
    return t;
}
bool good_compare(const std::vector<int> &a, const std::vector<int> &b) { return a == b && !a.empty(); } // accepted
