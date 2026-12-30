// Cases --strict accepted and Safe C++ 0.5.32 refused, when they were first compared (strict/cxx-diff.sh).
#include <optional>
#include <string>
using S = std::string;
std::optional<S> getv(int);
int a12(int n, bool c) { std::optional<S> o = c ? std::optional<S>(S{}) : getv(n); return (int)o->size(); } // refused
int a12b(int n, bool c) { std::optional<S> o = c ? getv(n) : std::optional<S>(S{}); return (int)o->size(); } // refused
int a12c(int n, bool c) { std::optional<S> o(S{}); o = c ? std::optional<S>(S{}) : getv(n); return (int)o->size(); } // refused
