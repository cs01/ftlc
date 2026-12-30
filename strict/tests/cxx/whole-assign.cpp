// Assigning a whole tuple, pair, array or struct under a borrow of a part.
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>

using S = std::string;
int f1() { std::tuple<S, int> t{S("a"), 1}; std::string_view r = std::get<0>(t); t = std::tuple<S, int>{S("bb"), 2}; return (int)r.size(); } // refused
int f2() { std::pair<S, int> t{S("a"), 1}; std::string_view r = t.first; t = std::pair<S, int>{S("bb"), 2}; return (int)r.size(); } // refused
int f3() { std::array<S, 2> t{S("a"), S("b")}; std::string_view r = t[0]; t = std::array<S, 2>{}; return (int)r.size(); } // refused
int f4() { struct Q { S s; } t{S("a")}, u; std::string_view r = t.s; t = u; return (int)r.size(); } // refused
int f5() { std::tuple<S, int> t{S("a"), 1}; std::string_view r = std::get<0>(t); std::get<0>(t) = "bb"; return (int)r.size(); } // refused
int f6() { std::tuple<S, int> t{S("a"), 1}; char &r = std::get<0>(t)[0]; t = std::tuple<S, int>{S("bb"), 2}; return r; } // refused
int f7() { std::optional<S> t = S("a"); S &r = *t; t = S("b"); return (int)r.size(); } // refused
