// -std=c++23
// A lambda that empties what it captured finds it so the next time, and what it empties by reference is unknown after every call.
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>
using U = std::unique_ptr<int>;
void eat(U p);
U mk();
namespace n_bad_assignnull { int bad_assignnull(){ U p=mk(); auto g=[&]{ p=nullptr; }; g(); return *p; } } // refused
void z(U _Nullable &r);
namespace n_bad_copy_nullable { int bad_copy_nullable(){ auto g=[s=mk()]() mutable { int x=*s; z(s); return x; }; g(); return g(); } } // refused
namespace n_bad_deducing { int bad_deducing(){ auto g=[s=mk()](this auto &self,int n)->int{ int x=*s; if(n) return self(n-1); s.reset(); return x; }; g(0); return g(0); } } // refused
namespace n_bad_exch { int bad_exch(){ U p=mk(); auto g=[&]{ return std::exchange(p,nullptr); }; auto q=g(); return *p; } } // refused
namespace n_bad_function { int bad_function(){ U p=mk(); std::function<void()> g=[&]{ p.reset(); }; if(p){ g(); return *p; } return 0; } } // refused
namespace n_bad_gencopy { int bad_gencopy(){ auto g=[s=mk()](auto) mutable { int x=*s; s.reset(); return x; }; g(1); return g(1); } } // refused
namespace n_bad_generic { int bad_generic(){ U p=mk(); auto g=[&](auto){ p.reset(); }; g(1); return *p; } } // refused
namespace n_bad_immediate { int bad_immediate(){ U p=mk(); [&]{ p.reset(); }(); return *p; } } // refused
namespace n_bad_initref { int bad_initref(){ U p=mk(); auto g=[&r=p]{ r.reset(); }; g(); return *p; } } // refused
namespace n_bad_loop { int bad_loop(){ U p=mk(); auto g=[&]{ p.reset(); }; int s=0; for(int i=0;i<2;++i){ if(p) { s+=1; } g(); s+=*p; } return s; } } // refused
namespace n_bad_movedlambda { int bad_movedlambda(){ auto g=[s=mk()]{ return *s; }; auto h=std::move(g); return g(); } } // refused
namespace n_bad_movestring { int bad_movestring(){ U p=mk(); auto g=[&]{ eat(std::move(p)); }; g(); g(); return *p; } } // refused
namespace n_bad_nested { int bad_nested(){ U p=mk(); auto g=[&]{ auto h=[&]{ p.reset(); }; h(); }; g(); return *p; } } // refused
namespace n_bad_nestedcopy { int bad_nestedcopy(){ auto g=[s=mk()]() mutable { auto h=[&]{ s.reset(); }; int x=*s; h(); return x; }; g(); return g(); } } // refused
namespace n_bad_nullopt { int bad_nullopt(){ std::optional<int> o=1; auto g=[&]{ o=std::nullopt; }; if(o){ g(); return *o; } return 0; } } // refused
namespace n_bad_optcapture { int bad_optcapture(){ auto g=[o=std::optional<int>(1)]() mutable { int x=*o; o.reset(); return x; }; g(); return g(); } } // refused
namespace n_bad_optemplace { int bad_optemplace(){ std::optional<int> o; auto g=[&]{ o.emplace(1); }; o.emplace(2); auto h=[&]{ o.reset(); }; h(); return *o; } } // refused
namespace n_bad_optexch { int bad_optexch(){ std::optional<int> o=1; auto g=[&]{ return std::exchange(o,std::nullopt).has_value(); }; g(); return *o; } } // refused
namespace n_bad_optional { int bad_optional(){ std::optional<int> o=1; auto g=[&]{ o.reset(); }; g(); return *o; } } // refused
namespace n_bad_optswap { int bad_optswap(){ std::optional<int> o=1; auto g=[&]{ std::optional<int> e; o.swap(e); }; g(); return *o; } } // refused
void z(U _Nullable &r);
namespace n_bad_pass_nullable { int bad_pass_nullable(){ U p=mk(); auto g=[&]{ z(p); }; g(); return *p; } } // refused
void run(const std::function<void()>&g){ g(); }
namespace n_bad_pass { int bad_pass(){ U p=mk(); if(p){ run([&]{ p.reset(); }); return *p; } return 0; } } // refused
namespace n_bad_raw { int f(int *_Nonnull q){ int *_Nullable p=q; auto g=[&]{ p=nullptr; }; if(p){ g(); return *p; } return 0; } } // refused
namespace n_bad_refalias { int bad_refalias(){ U p=mk(); auto g=[&]{ U &r=p; r.reset(); }; g(); return *p; } } // refused
namespace n_bad_starthis { struct B{ std::shared_ptr<int> p=std::make_shared<int>(1); int bad_starthis(){ auto g=[*this]() mutable { int x=*p; p.reset(); return x; }; g(); return g(); } }; } // refused
namespace n_bad_structured { int bad_structured(){ auto g=[t=std::pair<U,int>(mk(),1)]() mutable { int x=*t.first; eat(std::move(t.first)); return x; }; g(); return g(); } } // refused
namespace n_bad_swap { int bad_swap(){ U p=mk(); auto g=[&]{ U _Nullable q; std::swap(p,q); }; g(); return *p; } } // refused
namespace n_bad_this { struct B{ U p=mk(); int bad_this(){ auto g=[this]{ p.reset(); }; g(); return *p; } }; } // refused
template<class F> void run(F &&g){ g(); }
namespace n_bad_tmpl { int bad_tmpl(){ U p=mk(); run([&]{ p.reset(); }); return *p; } } // refused
namespace n_ok_check { int ok_check(){ U p=mk(); auto g=[&]{ p.reset(); }; g(); return p?*p:0; } } // accepted
namespace n_ok_exchange { int ok_exchange(){ U p=mk(); auto g=[&]{ return std::exchange(p,std::make_unique<int>(2)); }; auto q=g(); return *p+*q; } } // refused, stricter than Safe C++: nothing says the caller of the lambda left p with a value
namespace n_ok_gencopy { int ok_gencopy(){ auto g=[s=mk()](auto) mutable { ++*s; return *s; }; g(1); return g(1); } } // accepted
namespace n_ok_oneshot { int ok_oneshot(){ auto g=[s=mk()]{ return *s; }; return g(); } } // accepted
namespace n_ok_optread { int ok_optread(){ std::optional<int> o=1; auto g=[&]{ return *o; }; return g()+*o; } } // accepted
namespace n_ok_optset { int ok_optset(){ std::optional<int> o=1; auto g=[&]{ o=2; }; g(); return *o; } } // accepted
namespace n_ok_read { int ok_read(){ U p=mk(); auto g=[&]{ return *p; }; return g()+*p; } } // accepted
namespace n_ok_refill { int ok_refill(){ U p=mk(); auto g=[&]{ p=std::make_unique<int>(2); }; g(); return *p; } } // accepted
