// -std=c++23
// A stored function called with the object that holds it, function pointers, and shared_ptr's deleters.
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
struct App {
    std::function<void(App&, int)> done;
    std::vector<std::function<void(App&, int)>> all; // refused
    int n = 0;
    void one() { done(*this, 1); } // refused
    void each() {
        for (const auto& f : all) f(*this, 1); // refused
    }
    void copied() {
        const std::function<void(App&, int)> f = done;
        f(*this, 1); // accepted
    }
};
void apart(App& a, const std::function<void(App&, int)>& f) { f(a, 1); } // accepted
bool small(int& x) { return ++x < 10; }
std::string_view all_of(const std::string& s) { return s; }
bool number(std::vector<int>& v) {
    bool (*f)(int&) = small;
    return f(v[0]); // accepted
}
char view(const std::string& s) {
    std::string_view (*f)(const std::string&) = all_of;
    return f(s)[0]; // refused
}
struct [[gsl::Pointer]] Named {
    std::string_view s;
    Named(std::string_view x) : s(x) {}
    void operator()(int* p) const { delete p; } // refused
};
std::shared_ptr<int> deleter(const std::string& s) {
    return std::shared_ptr<int>(nullptr, Named(s)); // refused
}
std::string_view kept(std::string_view in) {
    static const std::string_view first = in; // refused
    return first;
}
