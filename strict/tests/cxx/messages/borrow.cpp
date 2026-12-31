// The three places of a borrow error: where the borrow is made, where what it is of changes, and where it is used. An error about a
// parameter is where the function borrows from it again or uses it, not at its first line. -Witerator-invalidation is not said again.
#include <span>
#include <string_view>
#include <vector>
void sink(int);
void own() {
    std::vector<int> v{1};
    int& b = v[0];
    v.push_back(2);
    sink(b);
}
void given(std::vector<int>& v) {
    int& b = v[0];
    v.push_back(2);
    sink(b);
}
void loop(std::vector<int>& v) {
    for (int x : v) {
        v.push_back(x);
    }
}
void ends() {
    std::string_view w;
    {
        std::string s = "a";
        w = s;
    }
    sink(int(w.size()));
}
void lambda() {
    std::vector<int> v{1};
    auto f = [&](auto) {
        int& b = v[0];
        v.push_back(2);
        sink(b);
    };
    f(1);
}
// A function that may change it is named, with what its parameter could be instead.
void add(std::vector<int>& v);
void passed() {
    std::vector<int> v{1};
    int& b = v[0];
    add(v);
    sink(b);
}
struct Box {
    std::vector<int> v{1};
    void touch();
};
void method() {
    Box x;
    int& b = x.v[0];
    x.touch();
    sink(b);
}
// Const on a view does not reach what the view refers to.
void fill(const std::span<int>& s);
void through_view() {
    std::vector<int> v{1};
    const int& b = v[0];
    fill(v);
    sink(b);
}
struct [[clang::lifetime_params(a)]] View {
    std::vector<int>& v [[clang::lifetime(a)]];
    explicit View(std::vector<int>& x) : v(x) {}
};
void grow(const View& w);
void through_class() {
    std::vector<int> v{1};
    View w(v);
    int& b = v[0];
    grow(w);
    sink(b);
}
