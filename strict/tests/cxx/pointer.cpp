// std::unique_ptr, std::shared_ptr and std::optional from the built-in library.
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

struct Node { int value = 0; std::string name; };
int take(std::unique_ptr<Node> p) { return p ? p->value : 0; }

int bad_unique_moved() {
    auto p = std::make_unique<Node>();
    take(std::move(p));
    return p->value; // refused
}
int bad_unique_reset() {
    auto p = std::make_unique<Node>();
    Node &r = *p; // refused
    p.reset();
    return r.value;
}
int bad_unique_assign() {
    auto p = std::make_unique<Node>();
    std::string &r = p->name; // refused
    p = std::make_unique<Node>();
    return static_cast<int>(r.size());
}
int bad_unique_null() {
    std::unique_ptr<Node> p;
    return p->value; // refused
}
int &bad_unique_return() {
    auto p = std::make_unique<int>(1);
    return *p; // refused
}
int bad_unique_scope() {
    std::string_view w;
    {
        auto p = std::make_unique<Node>();
        w = p->name; // refused
    }
    return static_cast<int>(w.size());
}
int bad_unique_vector(std::vector<std::unique_ptr<Node>> v) {
    Node &r = *v[0]; // refused
    v.clear();
    return r.value;
}
int bad_shared_reset() {
    auto p = std::make_shared<Node>();
    const Node &r = *p; // refused
    p.reset();
    return r.value;
}
int bad_shared_moved() {
    auto p = std::make_shared<Node>();
    auto q = std::move(p);
    return p->value + q->value; // refused
}
int bad_shared_null() {
    std::shared_ptr<Node> p;
    return p->value; // refused
}
void bad_shared_write(std::shared_ptr<Node> p) {
    p->value = 1; // refused, stricter than Safe C++
}
int bad_shared_assign() {
    auto p = std::make_shared<const Node>();
    const Node &r = *p; // refused
    p = std::make_shared<const Node>();
    return r.value;
}
int bad_optional_empty(std::optional<int> o) {
    return *o;
}
int bad_optional_reset() {
    std::optional<std::string> o = "abc";
    std::string &r = *o; // refused
    o.reset();
    return static_cast<int>(r.size());
}
int bad_optional_after_reset() {
    std::optional<int> o = 1;
    o.reset();
    return *o; // refused
}
int bad_optional_assign() {
    std::optional<std::string> o = "abc";
    std::string_view r = *o; // refused
    o = "x"; // refused
    return static_cast<int>(r.size());
}
int bad_optional_view() {
    std::optional<std::string_view> o;
    {
        std::string s = "abc";
        o = s; // refused
    }
    return o ? static_cast<int>(o->size()) : 0;
}

int good_unique() { // accepted
    auto p = std::make_unique<Node>();
    p->value = 2;
    p->name += "x";
    Node &r = *p;
    r.value += 1;
    return r.value + take(std::move(p));
}
int good_unique_reassign() { // accepted
    auto p = std::make_unique<int>(1);
    auto q = std::move(p);
    p = std::make_unique<int>(2);
    return *p + *q;
}
int good_unique_checked(std::unique_ptr<int> p) { // accepted
    if (!p) return 0;
    return *p;
}
int unique_vector() {
    std::vector<std::unique_ptr<Node>> v;
    v.push_back(std::make_unique<Node>());
    int t = 0;
    for (const auto &p : v) t += p->value; // refused, stricter than Safe C++: nothing shows an element is not empty
    return t;
}
int good_unique_vector() { // accepted
    std::vector<std::unique_ptr<Node>> v;
    v.push_back(std::make_unique<Node>());
    int t = 0;
    for (const auto &p : v)
        if (p) t += p->value;
    return t;
}
int good_shared() { // accepted
    auto p = std::make_shared<const Node>();
    auto q = p;
    return p->value + q->value;
}
int good_shared_checked(std::shared_ptr<const Node> p) { return p ? p->value : 0; } // accepted
int good_optional_checked(std::optional<int> o) { // accepted
    if (o) return *o;
    if (o.has_value()) return *o;
    return o.value_or(3);
}
int good_optional_value(const std::optional<int> &o) { return o.value(); } // accepted
std::optional<int> good_optional_make(const std::vector<int> &v) { // accepted
    if (v.empty()) return std::nullopt;
    return v[0];
}
int refused_optional_write() {
    std::optional<std::string> o;
    o = "abc"; // refused
    o->push_back('d');
    return static_cast<int>(o->size());
}
