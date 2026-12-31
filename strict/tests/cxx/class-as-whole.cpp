// -std=c++23
// Rules on what a class or call is as a whole: its range, bases, order of building, and code that runs when it ends.
#include <algorithm>
#include <any>
#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <variant>
#include <vector>

// A range is what one member holds.
struct Split {
    std::vector<int> a, b;
    std::vector<int>::iterator begin() { return a.begin(); }
    std::vector<int>::iterator end() { return b.end(); }
};
struct Lies {
    std::vector<int> a;
    std::vector<int>::iterator begin() { return a.begin(); }
    std::vector<int>::iterator end() { return a.end(); }
    std::size_t size() const { return 64; }
};
struct Whole {
    std::vector<int> a;
    auto begin() { return a.begin(); }
    auto end() { return this->a.end(); }
    auto begin() const { return a.begin(); }
    auto end() const { return a.end(); }
    std::size_t size() const { return a.size(); }
};
struct Shifted : Whole {
    std::vector<int> b;
    auto end() { return b.end(); }
};
void ranges(Split& s, Whole& w, Shifted& d) {
    std::ranges::sort(s); // refused
    std::ranges::sort(d); // refused
    std::ranges::sort(w); // accepted
    Whole moved = std::move(w); // accepted
    std::ranges::sort(s.a); // accepted
}
int sized(Lies& l) {
    std::span<int> s(l); // refused
    return s[0];
}

// Members and bases are built in order.
struct Named {
    std::string name;
    explicit Named(const std::string& n) : name(n) {}
};
struct Early : Named {
    std::string own;
    Early() : Named(own), own("a") {} // refused
    explicit Early(const std::string& n) : Named(n), own(name) {} // accepted
};
struct Delegates {
    std::string a;
    Delegates() : Delegates(a, 0) {} // refused
    Delegates(const std::string& x, int) : a(x) {}
};
struct Tail { std::string last = "a"; };
struct Later : Named, Tail {
    Later() : Named(last) {} // refused
};

// Code that runs when an object ends.
struct Noisy {
    std::string s;
    ~Noisy() {}
};
struct Holds { Noisy n; };
struct Quiet { std::string s; std::vector<int> v; };
static const Holds holds{}; // refused
static const std::optional<Noisy> maybe{}; // refused
static const Quiet quiet{}; // accepted
void by_hand() {
    std::string s = "a";
    s.~basic_string(); // refused
}

// What a std::any holds is known only at run time.
void hidden(const std::string& s) {
    std::any a;
    a = std::string_view(s); // refused
    a = std::string(s); // accepted
    std::vector<std::any> v;
    v.emplace_back(std::string_view(s)); // refused
    v.emplace_back(s.size()); // accepted
    std::map<int, std::any> m;
    m.emplace(1, std::string_view(s)); // refused
    std::variant<int, std::any> one;
    one.emplace<1>(std::string_view(s)); // refused
}

// The bytes of an object are all of its value.
struct Padded { char c = 0; int n = 0; };
struct Dense { int c = 0; int n = 0; };
std::size_t bytes(std::vector<int>& v, std::span<const Padded> p, std::span<const Dense> d, std::span<const bool> b) {
    return std::as_bytes(std::span<const int>(v)).size() // accepted
         + std::as_bytes(d).size() // accepted
         + std::as_bytes(std::span(v)).size() // refused
         + std::as_bytes(p).size() // refused
         + std::as_bytes(b).size(); // refused
}
void load(std::unordered_set<int>& s, float f) {
    s.max_load_factor(f); // refused
    if (s.max_load_factor() > 1) s.reserve(10); // accepted
}

// A call through a base goes by what the base says.
struct Finds {
    virtual ~Finds() = default;
    virtual const int& find(const std::vector<int>& a [[clang::lifetimebound]], const std::vector<int>& b) const { return b.empty() ? a[0] : a[1]; }
};
struct Same : Finds {
    const int& find(const std::vector<int>& a [[clang::lifetimebound]], const std::vector<int>&) const override { return a[0]; } // accepted
};
struct Other : Finds {
    const int& find(const std::vector<int>&, const std::vector<int>& b [[clang::lifetimebound]]) const override { return b[0]; } // refused
};
struct Shown { virtual ~Shown() = default; };
class __unsafe Trusted : public Shown {}; // refused
class __unsafe Root { public: virtual ~Root() = default; };
class __unsafe Leaf : public Root {}; // accepted
struct Lengths : std::char_traits<char> {}; // refused
