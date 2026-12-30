// -std=c++23
// Cases --strict accepted and Safe C++ 0.5.32 refused, when they were first compared (strict/cxx-diff.sh).
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
using S = std::string; using SV = std::string_view; using EI = std::expected<int, S>; using ES = std::expected<S, int>;
EI mk(bool b) { if (b) return 1; return std::unexpected("no"); } // refused
EI mk3(bool b) { if (b) return 1; return std::unexpected<S>("no"); } // refused
int x15(ES e) { S s = std::move(e).value(); return (int)e->size(); } // refused
