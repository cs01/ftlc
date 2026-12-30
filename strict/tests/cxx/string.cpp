// std::string and std::string_view from the built-in library.
#include <string>
#include <string_view>
#include <utility>
#include <vector>

int len(std::string_view s) { return static_cast<int>(s.size()); }

int bad_append(std::string s) {
    char &c = s[0]; // refused
    s.append("more");
    return c;
}
int bad_push(std::string s) {
    char &c = s.front(); // refused
    s.push_back('x');
    return c;
}
int bad_assign(std::string s) {
    const char &c = s.at(0); // refused
    s = "other";
    return c;
}
int bad_clear(std::string s) {
    char &c = s.back(); // refused
    s.clear();
    return c;
}
int bad_erase(std::string s) {
    char &c = s[0]; // refused
    s.erase(0, 1);
    return c;
}
int bad_insert(std::string s) {
    char &c = s[0]; // refused
    s.insert(0, "abc");
    return c;
}
int bad_replace(std::string s) {
    char &c = s[0]; // refused
    s.replace(0, 1, "abc"); // refused
    return c;
}
int bad_resize(std::string s) {
    char &c = s[0]; // refused
    s.resize(100);
    return c;
}
int bad_iterator(std::string s) {
    auto it = s.begin(); // refused
    s += "x";
    return *it; // refused, stricter than Safe C++
}
int bad_loop(std::string s) {
    for (char c : s) // refused
        if (c == 'a') s += c;
    return 0;
}
int bad_use_after_move(std::string s) {
    std::string t = std::move(s);
    return len(s) + len(t); // refused
}
int bad_move_argument(std::string s, std::vector<std::string> &v) {
    v.push_back(std::move(s));
    return static_cast<int>(s.size()); // refused
}
int bad_view(std::string s) {
    std::string_view w = s; // refused
    s += "x";
    return len(w);
}
int bad_view_swap(std::string s, std::string t) {
    std::string_view w = s; // refused
    std::swap(s, t);
    return len(w);
}
int bad_view_clear(std::string s) {
    std::string_view w(s); // refused
    s.clear();
    return len(w);
}
int bad_view_sub(std::string s) {
    std::string_view w = std::string_view(s).substr(1); // refused
    s = "x";
    return len(w);
}
int bad_view_moved(std::string s) {
    std::string_view w = s; // refused
    std::string t = std::move(s);
    return len(w) + len(t);
}
std::string_view bad_return_view(int n) {
    std::string s = std::to_string(n);
    std::string_view w = s; // refused
    return w;
}
std::string_view bad_return_sub() {
    std::string s = "abc";
    return std::string_view(s).substr(1); // refused
}
const char &bad_return_char() {
    std::string s = "abc";
    return s[0]; // refused
}
int bad_concat_view(const std::string &a) {
    std::string_view w = a + "x"; // refused
    return len(w);
}
int bad_views_in_vector() {
    std::vector<std::string_view> v;
    {
        std::string s = "abc";
        v.push_back(s); // refused
    }
    return len(v[0]);
}
int bad_views_changed(std::string s) {
    std::vector<std::string_view> v;
    v.push_back(s); // refused
    s += "x";
    return len(v[0]);
}

int good_view(const std::string &s) { std::string_view w = s; return len(w) + len(w.substr(1)); } // accepted
int good_view_after(std::string s) { // accepted
    s += "x";
    std::string_view w = s;
    return len(w);
}
int good_view_done(std::string s) { // accepted
    std::string_view w = s;
    int n = len(w);
    s += "x";
    return n + len(s);
}
std::string_view good_literal() { std::string_view w = "abc"; return w; } // accepted
std::string_view good_through(std::string_view w) { return w.substr(1); } // accepted
std::string good_copy(std::string_view w) { return std::string(w); } // accepted
std::string good_build(const std::string &name, int n) { // accepted
    std::string out = "name: " + name;
    out += ", ";
    out += std::to_string(n);
    out.push_back('!');
    if (out.empty()) out = "none";
    return out;
}
int good_scan(const std::string &s) { // accepted
    int n = 0;
    for (char c : s) if (c == ' ') ++n;
    for (std::size_t i = 0; i < s.size(); ++i) if (s[i] == 'a') ++n;
    return n;
}
std::string good_move(std::string s) { // accepted
    std::string t = std::move(s);
    s = "again";
    s += t;
    return s;
}
bool good_compare(const std::string &a, const std::string &b) { return a == b || a < b || a == "x"; } // accepted
std::size_t good_find(const std::string &s) { return s.find("x") == std::string::npos ? s.size() : s.find('y'); } // accepted
std::string good_part(const std::string &s) { return s.size() > 2 ? s.substr(1, 2) : std::string(); } // accepted
std::string good_upper(std::string s) { for (char &c : s) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32); return s; } // accepted
int good_views_in_vector(const std::string &s) { // accepted
    std::vector<std::string_view> v;
    v.push_back(s);
    v.push_back("x");
    int n = 0;
    for (std::string_view w : v) n += len(w);
    return n;
}
std::vector<std::string> good_split(std::string_view text) { // accepted
    std::vector<std::string> out;
    std::string word;
    for (char c : text) {
        if (c == ' ') {
            if (!word.empty()) out.push_back(word);
            word.clear();
        } else word += c;
    }
    if (!word.empty()) out.push_back(std::move(word));
    return out;
}
