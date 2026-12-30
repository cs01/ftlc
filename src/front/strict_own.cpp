// MIT License, see LICENSE
// --strict: an owned pointer is freed once and not used after, and no pointer
// outlives what it points to.

#include "front/strict_own.h"

namespace Ftl {

OwnRules& Parser::strict_own() {
    if (!strict_own_) strict_own_ = new OwnRules(*this);
    return *strict_own_;
}

void Parser::strict_own_function(Func* f, Stmt* body) {
    (void)f, (void)body;
}

void Parser::strict_own_global(const Var* v, SrcLoc loc) {
    if (!strict_rules || soft_depth || in_runtime() || !v->global) return;
    const StrictDecl* d = strict_ann(v);
    strict_own().globals.push_back({v, loc, false, false, d && d->own.has(Ann::Unsafe), d});
}

// An object with a constant initializer, or a static local (v is null for a compound literal).
void Parser::strict_own_literal(const Var* v, bool is_const, const Expr* init, SrcLoc loc) {
    OwnRules& r = strict_own();
    if (!strict_rules || !r.mine(loc)) return;
    const StrictDecl* d = v ? strict_ann(v) : strict_.last_var ? strict_ann(strict_.last_var) : nullptr;
    if (!d) d = strict_.pending;
    const bool unsafe = (d && d->own.has(Ann::Unsafe)) || strict_.unsafe_depth || (fn_ && strict_unsafe(fn_));
    if (v && fn_) r.globals.push_back({v, loc, true, init != nullptr, unsafe, d});
    if (unsafe) return;
    if (init) r.check_initializer(init, loc);
    if (!v && !is_const)
        r.later.push_back({loc, "this compound literal is a global with no name, which two threads could change at the same time: make "
                                "its type 'const', or name it as a global that is '_Thread_local', '_Atomic' or '_Guarded_by(lock)'"});
}

void Parser::strict_own_end() {
    if (!strict_rules || !strict_ownership || cxx() || diag_errors()) return;
    OwnRules& r = strict_own();
    r.collect();
    for (usize i = 0; i < r.decls.size(); ++i) {
        const OwnFnDecl& d = r.decls[i];
        if (d.system) continue;
        const Vec<u32>& all = r.of[d.f];
        const OwnFnDecl* before = nullptr;
        for (u32 k : all)
            if (k < i) before = &r.decls[k];
        r.check_function(d, before);
    }
    r.check_globals();
    r.check_fields();
}

}
