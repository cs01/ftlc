// Owner classes of a library seen through their base, and functions a library declares and the program defines (sys/noted/owners.h).
#include <noted/owners.h>
#include <string>
#include <string_view>
struct F1 { InPrivate s; };
struct F2 { InFinal s; };
struct F3 { InProtected s; }; // refused
struct F4 { InField s; };
struct F5 { AddsPointer s; }; // refused
struct F6 { AddsNumber s; };
struct F7 { AddsPointer s[2]; }; // refused
unsigned long len(const InPrivate &s) { return s.length(); } // accepted
unsigned long cnt(const InPrivate &s) { return s.count(); } // accepted
void resize(InPrivate &s) { s.size = 0; } // refused
void as_base(InPrivate &s) { const Bytes &r = s; (void)r; } // refused
void shrink(InFinal &s) { s.size = 0; } // refused
int from_program(int n) { std::string_view v; { std::string s = "x"; v = s; } return v.size(); } // refused
std::string_view name_from_program(int n) { std::string s = "x"; return s; } // refused
int fine_from_program(int n) { std::string s = "x"; std::string_view v = s; return v.size() + n; } // accepted
