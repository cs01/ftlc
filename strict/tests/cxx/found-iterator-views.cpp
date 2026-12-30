// Cases --strict accepted and Safe C++ 0.5.32 refused, when they were first compared (strict/cxx-diff.sh).
#include <vector>
#include <iterator>
#include <string_view>
#include <list>
#include <map>
using SV = std::string_view; struct A { std::vector<int> m; };
using AIt = std::vector<A>::iterator;
void i4(std::vector<SV>::reverse_iterator);
void i5(std::list<SV>::iterator);
void i9(std::list<SV>::const_iterator);
void j4(std::vector<SV> &v) { i4(v.rbegin()); } // refused
void j5(std::list<SV> &v) { i5(v.begin()); } // refused
void j9(std::list<SV> &v) { i9(v.cbegin()); } // refused
