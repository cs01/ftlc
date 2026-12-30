// What a library's API notes say of it (sys/noted/APINotes.apinotes).
#include <noted/lib.h>
#include <string>
#include <thread>
#include <utility>
#include <vector>
int a1(std::vector<int>& v) { return lib::sum(v) + plain_sum(v); } // accepted
int a2(std::vector<int>& v) { return lib::unlisted(v); } // refused
std::string b2() { std::string a = "a"; std::string b = "b"; const std::string& r = lib::pick(a, b); b = "c"; return r; } // accepted
std::string b3() { std::string a = "a"; std::string b = "b"; const std::string& r = lib::pick(a, b); a = "c"; return r; } // refused
std::string b4() { std::string a = "a"; std::string b = "b"; const std::string& r = lib::either(a, b); b = "c"; return r; } // refused
int c1() { lib::bag b; int& e = b.get(0); b.get(1) = 2; return e; } // accepted
int c2() { lib::bag b; int& e = b.get(0); b.grow(); return e; } // refused
int c3() { lib::bag b; int& e = b.get(0); b.undescribed(); return e; } // refused
std::string d1() { lib::bag b; std::string s = "s"; const std::string& r = b.label(s); b.grow(); return r; } // accepted
std::string d2() { lib::bag b; std::string s = "s"; const std::string& r = b.label(s); s = "t"; return r; } // refused
std::string d3() { lib::bag b; std::string s = "s"; const std::string& r = b.own(s); s = "t"; return r; } // accepted
std::string d4() { lib::bag b; std::string s = "s"; const std::string& r = b.own(s); b.grow(); return r; } // refused
void e1() { lib::bag b; b.raw(3); } // refused
void f1() { lib::counter c; std::jthread t([](lib::counter d) { d.add(1); }, c); } // accepted
void f2() { lib::window w; std::jthread t([](lib::window d) { d.show(); }, w); } // refused
void f3() { lib::unknown u; u.go(); } // refused
int g1(std::vector<int>& v) { return *lib::find(v); } // refused
int g2(std::vector<int>& v) { return *lib::sure(v); } // refused
int c4() { lib::bag b; int& e = b.get(0); b.link(1); return e; } // accepted
