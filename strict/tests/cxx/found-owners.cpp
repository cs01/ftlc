// Cases --strict accepted and Safe C++ 0.5.32 refused, when they were first compared (strict/cxx-diff.sh).
#include <string>
#include <string_view>
#include <vector>
struct [[gsl::Owner]] O1 { int get(); }; // refused
struct [[gsl::Owner]] O5 { std::vector<int> v; }; // refused
