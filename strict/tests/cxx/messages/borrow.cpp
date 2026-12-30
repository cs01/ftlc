// The three places of a borrow error: where the borrow is made, where what it is of changes, and where it is used. An error about a
// parameter is where the function borrows from it again or uses it, not at its first line. -Witerator-invalidation is not said again.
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
