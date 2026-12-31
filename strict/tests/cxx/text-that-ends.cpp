// -std=c++23
// Text read up to its terminator: literals, constants made from one, what the library says ends in a zero, main's arguments.
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <string_view>
constexpr const char* const kName = "name";
constexpr char kArray[] = "array";
constexpr char kLetters[] = {'a', 'b'};
struct S { static constexpr const char* const kField = "field"; };
int caught() {
    try { throw std::runtime_error("x"); }
    catch (const std::exception& e) { std::printf("%s\n", e.what()); } // accepted
    return 0;
}
std::string said(const std::exception& e) { return "error: " + std::string(e.what()); } // accepted
std::string named() { return kName; } // accepted
std::string field() { return S::kField; } // accepted
std::string array() { return kArray; } // accepted
std::string letters() { return kLetters; } // refused
std::string_view view() { return kName; } // accepted
std::string home() {
    if (const char* h = std::getenv("HOME")) return h; // accepted
    return "";
}
std::string emptied() {
    if (const char* h = std::getenv("HOME")) {
        h = nullptr;
        return h; // refused
    }
    return "";
}
std::string_view of_local() {
    std::string s = "a";
    std::string_view v = s.c_str(); // refused
    return v;
}
int local_array() {
    const char b[] = "abc";
    std::string_view v(b); // accepted
    return int(v.size());
}
const std::string& kept() {
    static const std::string s = "a"; // accepted
    return s;
}
std::string unknown(const char* p) { return p; } // refused
std::string reassigned(const char* p) {
    const char* h = "a";
    std::string r;
    for (int i = 0; i < 3; ++i) {
        r += h; // refused
        h = p;
    }
    return r;
}
std::string added(const std::exception& e, bool b) {
    std::string s = "a";
    s = s + e.what(); // accepted
    return s + (b ? "" : ", ") + "c"; // accepted
}
const char* moved(const char* p) { return p + 1; } // refused
int main(int argc, char** argv) {
    std::string first;
    std::string_view name = argv[0]; // accepted
    if (name == "x") return 1;
    for (int i = 0; i < argc; ++i) first += argv[i]; // accepted
    return int(first.size());
}
