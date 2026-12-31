// -std=c++23
// Every way to make or store an empty smart pointer where the library holds it, and the nearest correct code. Nobody checks an element.
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>
using U = std::unique_ptr<int>; using SP = std::shared_ptr<int>;
struct R { U p; int n = 0; };
struct Slot { U _Nullable p; };
inline U mk() { return std::make_unique<int>(1); }
namespace n_bad_aggarr { int bad_aggarr() { std::array<R,2> a{}; return *a[0].p; } } // refused
namespace n_bad_aggdesig { int bad_aggdesig() { R r{.n = 1}; return *r.p; } } // refused
namespace n_bad_aggone { int bad_aggone() { R r{}; return *r.p; } } // refused
namespace n_bad_aggresize { int bad_aggresize() { std::vector<R> v; v.resize(2); return *v[0].p; } } // refused
namespace n_bad_aggvec { int bad_aggvec() { std::vector<R> v(2); return *v[0].p; } } // refused
namespace n_bad_arrbrace { int bad_arrbrace() { std::array<U,2> a{}; return *a[1]; } } // refused
namespace n_bad_arrdef { int bad_arrdef() { std::array<U,2> a; return *a[0]; } } // refused
namespace n_bad_arrpartial { int bad_arrpartial() { std::array<U,2> a{mk()}; return *a[1]; } } // refused
namespace n_bad_assignn { int bad_assignn() { std::vector<SP> v; v.assign(3, nullptr); return *v[0]; } } // refused
namespace n_bad_carr { int bad_carr() { U a[2]; return *a[1]; } } // refused
namespace n_bad_dequeresize { int bad_dequeresize() { std::deque<U> v; v.resize(3); return *v[0]; } } // refused
namespace n_bad_elemmove { int bad_elemmove() { std::vector<U> v; v.push_back(mk()); U q = std::move(v[0]); return *v[0]; } } // refused
namespace n_bad_elemnull { int bad_elemnull() { std::vector<U> v; v.push_back(mk()); v[0] = nullptr; return *v[0]; } } // refused
namespace n_bad_elemreset { int bad_elemreset() { std::vector<U> v; v.push_back(mk()); v[0].reset(); return *v[0]; } } // refused
namespace n_bad_elemswap { int bad_elemswap() { std::vector<U> v; v.push_back(mk()); U _Nullable q; std::swap(v[0], q); return *v[0]; } } // refused
namespace n_bad_emplace0 { int bad_emplace0() { std::vector<U> v; v.emplace_back(); return *v[0]; } } // refused
namespace n_bad_emplacenull { int bad_emplacenull() { std::vector<U> v; v.emplace_back(nullptr); return *v[0]; } } // refused
namespace n_bad_exch { int bad_exch() { U p = mk(); U q = std::exchange(p, nullptr); return *p; } } // refused
namespace n_bad_exchelem { int bad_exchelem() { std::vector<U> v; v.push_back(mk()); U q = std::exchange(v[0], nullptr); return *v[0]; } } // refused
namespace n_bad_fill { int bad_fill() { std::vector<SP> v; v.push_back(std::make_shared<int>(1)); SP _Nullable n; std::fill(v.begin(), v.end(), n); return *v[0]; } } // refused
namespace n_bad_initl { int bad_initl() { std::vector<SP> v{nullptr}; return *v[0]; } } // refused
namespace n_bad_insertnull { int bad_insertnull() { std::vector<U> v; v.insert(v.begin(), nullptr); return *v[0]; } } // refused
namespace n_bad_ioanull { int bad_ioanull() { std::map<int,U> m; m.insert_or_assign(1, nullptr); return *m.at(1); } } // refused
namespace n_bad_mapagg { int bad_mapagg() { std::map<int,R> m; return *m[1].p; } } // refused
namespace n_bad_mapassignagg { int bad_mapassignagg() { std::map<int,R> m; m[1].n = 2; return *m.at(1).p; } } // refused
namespace n_bad_mapassignnull { int bad_mapassignnull() { std::map<int,U> m; m[1] = nullptr; return *m.at(1); } } // refused
namespace n_bad_mapemplacenull { int bad_mapemplacenull() { std::map<int,U> m; m.emplace(1, nullptr); return *m.at(1); } } // refused
namespace n_bad_mapidx { int bad_mapidx() { std::map<int,U> m; return *m[1]; } } // refused
namespace n_bad_mapidxstmt { int bad_mapidxstmt() { std::map<int,U> m; m[1]; return *m.at(1); } } // refused
namespace n_bad_mappair { int bad_mappair() { std::map<int,SP> m{{1, nullptr}}; return *m.at(1); } } // refused
namespace n_bad_mapref { int bad_mapref() { std::map<int,U> m; auto &r = m[1]; return *r; } } // refused
namespace n_bad_maptuple { int bad_maptuple() { std::map<int,std::tuple<U,int>> m; return *std::get<0>(m[1]); } } // refused
namespace n_bad_memcls { int bad_memcls() { struct C { std::array<U,2> a; }; C c; return *c.a[0]; } } // refused
namespace n_bad_memctor { int bad_memctor() { struct C { std::array<U,2> a; C() {} }; C c; return *c.a[0]; } } // refused
namespace n_bad_mkpair { int bad_mkpair() { auto t = std::make_pair(1, U()); return *t.second; } } // refused
namespace n_bad_mktuple { int bad_mktuple() { auto t = std::make_tuple(U(), 1); return *std::get<0>(t); } } // refused
namespace n_bad_msagg { int bad_msagg() { auto a = std::make_shared<R>(); return *a->p; } } // refused
namespace n_bad_muagg { int bad_muagg() { auto a = std::make_unique<R>(); return *a->p; } } // refused
namespace n_bad_muarr { int bad_muarr() { auto a = std::make_unique<U[]>(2); return *a[1]; } } // refused
namespace n_bad_mutuple { int bad_mutuple() { auto a = std::make_unique<std::tuple<U,int>>(); return *std::get<0>(*a); } } // refused
namespace n_bad_nestvec { int bad_nestvec() { std::vector<std::array<U,2>> v(1); return *v[0][0]; } } // refused
namespace n_bad_newagg { int bad_newagg() { std::unique_ptr<R> a(new R()); return *a->p; } } // refused
namespace n_bad_optemplace { int bad_optemplace() { std::optional<U> o; o.emplace(); return **o; } } // refused
namespace n_bad_optnull { int bad_optnull() { std::optional<U> o(std::in_place); return **o; } } // refused
namespace n_bad_optvalnull { int bad_optvalnull() { std::optional<U> o = U(); if (o) return **o; return 0; } } // refused
namespace n_bad_pairbrace { int bad_pairbrace() { std::pair<int,U> t{}; return *t.second; } } // refused
namespace n_bad_pairdef { int bad_pairdef() { std::pair<int,U> t; return *t.second; } } // refused
namespace n_bad_pushdef { int bad_pushdef() { std::vector<U> v; v.push_back(U()); return *v[0]; } } // refused
namespace n_bad_pushnull { int bad_pushnull() { std::vector<U> v; v.push_back(nullptr); return *v[0]; } } // refused
namespace n_bad_rangefor { int bad_rangefor() { std::vector<U> v(2); for (auto &x : v) return *x; return 0; } } // refused
namespace n_bad_resize { int bad_resize() { std::vector<U> v; v.resize(3); return *v[0]; } } // refused
namespace n_bad_tmpdef { int bad_tmpdef() { return *std::get<0>(std::tuple<U,int>()); } } // refused
namespace n_bad_tryemplace0 { int bad_tryemplace0() { std::map<int,U> m; m.try_emplace(1); return *m.at(1); } } // refused
namespace n_bad_tupledef { int bad_tupledef() { std::tuple<U,int> t; return *std::get<0>(t); } } // refused
namespace n_bad_tupnull { int bad_tupnull() { std::tuple<U,int> t{nullptr, 1}; return *std::get<0>(t); } } // refused
namespace n_bad_umapidx { int bad_umapidx() { std::unordered_map<int,U> m; return *m[1]; } } // refused
namespace n_bad_vardef { int bad_vardef() { std::variant<U,int> v; return *std::get<0>(v); } } // refused
namespace n_bad_varemplace { int bad_varemplace() { std::variant<int,U> v; v.emplace<1>(); return *std::get<1>(v); } } // refused
namespace n_bad_vecfill { int bad_vecfill() { std::vector<SP> v(3, nullptr); return *v[0]; } } // refused
namespace n_bad_vecn { int bad_vecn() { std::vector<U> v(3); return *v[0]; } } // refused
namespace n_good_aggfull { int good_aggfull() { R r{mk(), 2}; return *r.p; } } // accepted
namespace n_good_arrempty { int good_arrempty() { std::array<int,3> a{}; return a[0]; } } // accepted
namespace n_good_arrfull { int good_arrfull() { std::array<U,2> a{mk(), mk()}; return *a[1]; } } // accepted
namespace n_good_exchchk { int good_exchchk() { U p = mk(); U q = std::exchange(p, nullptr); if (p) return *p; return *q; } } // accepted
namespace n_good_exchnew { int good_exchnew() { U p = mk(); U q = std::exchange(p, mk()); return *p; } } // accepted
namespace n_good_ioa { int good_ioa() { std::map<int,U> m; m.insert_or_assign(1, mk()); return *m.at(1); } } // accepted
namespace n_good_listofvec { int good_listofvec() { std::vector<std::vector<U>> v(3); return int(v[0].size()); } } // accepted
namespace n_good_mapassign { int good_mapassign() { std::map<int,U> m; m[1] = mk(); return *m.at(1); } } // accepted
namespace n_good_mapint { int good_mapint() { std::map<int,int> m; ++m[1]; return m[1]; } } // accepted
namespace n_good_mapslot { int good_mapslot() { std::map<int,Slot> m; if (m[1].p) return 1; return 0; } } // accepted
namespace n_good_mapvec { int good_mapvec() { std::map<int,std::vector<U>> m; m[1].push_back(mk()); return *m[1][0]; } } // accepted
namespace n_good_nullablelocal { int good_nullablelocal() { U _Nullable p; if (p) return *p; return 0; } } // accepted
namespace n_good_optempty { int good_optempty() { std::optional<U> o; if (o) return **o; return 0; } } // accepted
namespace n_good_pairfull { int good_pairfull() { std::pair<int,U> p{1, mk()}; return *p.second; } } // accepted
namespace n_good_tupfull { int good_tupfull() { std::tuple<U,int> t{mk(), 1}; return *std::get<0>(t); } } // accepted
namespace n_good_tuplenullable { int good_tuplenullable() { std::tuple<std::optional<U>,int> t; return std::get<1>(t); } } // accepted
namespace n_good_tupmk { int good_tupmk() { auto t = std::make_tuple(mk(), 1); return *std::get<0>(t); } } // accepted
namespace n_good_umapassign { int good_umapassign() { std::unordered_map<std::string,SP> m; m["a"] = std::make_shared<int>(1); return *m.at("a"); } } // accepted
namespace n_good_vecempty { int good_vecempty() { std::vector<U> v; v.push_back(mk()); v.emplace_back(mk()); return *v[0]; } } // accepted
namespace n_good_vecint { int good_vecint() { std::vector<int> v(3); v.resize(5); return v[4]; } } // accepted
namespace n_good_vecof { int good_vecof() { std::vector<SP> v(3, std::make_shared<int>(1)); return *v[0]; } } // accepted
namespace n_good_vecresize0 { int good_vecresize0() { std::vector<U> v; v.clear(); v.reserve(4); v.resize(0); return int(v.size()); } } // accepted
namespace n_good_vecslot { int good_vecslot() { std::vector<Slot> v(3); return v[0].p ? 1 : 0; } } // accepted
