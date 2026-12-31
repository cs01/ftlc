// -std=c++23
// What a class holds, leads to or was given reaches the borrow whichever library call or function it goes through.
#include <algorithm>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
struct [[clang::lifetime_params(src)]] Token {
    [[clang::lifetime(src)]] std::string_view text;
    explicit Token(std::string_view t) : text(t) {}
};
struct Node { std::vector<Node> children; int value = 0; };
void narrow(std::span<Node>& s);
int use(std::string_view s) { return int(s.size()); }

int swapped(std::string& keep) {
    std::optional<Token> o = Token(keep);
    { std::string s = "b"; std::optional<Token> p = Token(s); p.swap(o); } // refused
    return use(o->text);
}
int swapped_after(std::string& keep) {
    std::string s = "b";
    std::optional<Token> o = Token(keep);
    { std::optional<Token> p = Token(s); p.swap(o); }
    return use(o->text);
}
int or_else() {
    std::optional<Token> o;
    Token t = o.value_or(Token(std::string("a"))); // refused
    return use(t.text);
}
int or_literal() {
    std::optional<Token> o;
    Token t = o.value_or(Token("a"));
    return use(t.text);
}
int filled(std::string& keep) {
    std::vector<Token> v;
    v.push_back(Token(keep));
    { std::string s = "b"; std::ranges::fill(v, Token(s)); } // refused
    return use(v[0].text);
}
int filled_after(std::string& keep) {
    std::string s = "b";
    std::vector<Token> v;
    v.push_back(Token(keep));
    std::ranges::fill(v, Token(s));
    return use(v[0].text);
}
int written_in_place(std::vector<std::string>& v) {
    std::string_view s = v[0]; // refused
    std::transform(v.begin(), v.end(), v.begin(), [](const std::string& x) { return x + "b"; });
    return use(s);
}
int written_elsewhere(std::vector<std::string>& v) {
    std::string_view s = v[0];
    std::vector<std::string> out;
    std::transform(v.begin(), v.end(), std::back_inserter(out), [](const std::string& x) { return x + "b"; });
    return use(s);
}
int repointed() {
    std::vector<Node> roots(1);
    roots[0].children.resize(1);
    std::span<Node> a(roots); // refused
    narrow(a);
    roots[0].children.reserve(100);
    return a[0].value;
}
int not_repointed() {
    std::vector<Node> roots(1);
    roots[0].children.resize(1);
    std::span<Node> a(roots);
    narrow(a);
    const int n = a[0].value;
    roots[0].children.reserve(100);
    return n;
}
