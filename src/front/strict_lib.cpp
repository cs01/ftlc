// MIT License, see LICENSE
// --strict: what the rules need to know about the C library. The calls that
// touch memory the whole program shares, or write without a length, are
// refused by name; one that shows no pointer in its type is refused unless it
// is known to be callable from any thread.

#include "front/strict_own.h"

namespace Ftl {
namespace {

bool lib_text(const Type* t) { return t && t->is_ptr() && t->base->is_integer() && t->base->size == 1; }

// The memory an address or a pointer reads from: past conversions and offsets.
const Expr* lib_from(const Expr* e) {
    for (;;) {
        if (e->kind == ExprKind::Cast && (e->a->ty->is_ptr() || e->a->ty->kind == TypeKind::Array)) e = e->a;
        else if (e->kind == ExprKind::Add || e->kind == ExprKind::Sub) e = e->a->ty->is_ptr() || e->a->ty->kind == TypeKind::Array ? e->a : e->b;
        else return e;
    }
}

struct LibCheck {
    Parser& p;
    OwnRules& r;
    const Func* f;
    int unsafe = 0, taking = 0;
    UnorderedSet<const void*> seen{};
    UnorderedSet<const Var*> counts{};

    void refuse(SrcLoc loc, SafeC code, const String& text) {
        if (!unsafe && loc.line && !diag_line_in_system_header(loc.line)) strict_error(loc, code, "{}", text);
    }
    bool library(const Func* g) const { return g && !g->cls && !g->dispatcher && (g->runtime || !r.mine(g)); }

    // ---- Counts and tags

    static bool counted(const StrictLevel& l) {
        for (Ann a : {Ann::CountedBy, Ann::CountedByOrNull, Ann::SizedBy, Ann::SizedByOrNull, Ann::EndedBy})
            if (l.has(a)) return true;
        return false;
    }
    template <class F>
    static void count_exprs(const StrictDecl* d, F&& each) {
        if (!d) return;
        auto level = [&](const StrictLevel& l) {
            if (counted(l))
                for (const StrictNote* n : l.notes)
                    for (const Expr* e : n->exprs) each(e);
        };
        for (const StrictLevel& l : d->type.levels) level(l);
        level(d->type.array);
    }
    static bool mentions(const Expr* e, u32 name) {
        return e && ((e->kind == ExprKind::Var && e->var->name == name) || mentions(e->a, name) || mentions(e->b, name));
    }
    void find_counts() {
        for (const StrictDecl* d : p.strict_.new_vars) count_exprs(d, [&](const Expr* e) { names(e); });
        p.strict_.new_vars.clear();
    }
    void names(const Expr* e) {
        if (!e) return;
        if (e->kind == ExprKind::Var) counts.insert(e->var);
        names(e->a), names(e->b);
    }
    static const Field* field(const Expr* m) {
        const i32 i = OwnLower::field_of(m);
        return i < 0 ? nullptr : &m->a->ty->sd->fields[usize(i)];
    }
    // Whether another field of its struct is counted by this one, or by a part of it.
    bool counts_another(const Expr* m) const {
        const Field* x = field(m);
        const StructDef* sd = x ? m->a->ty->sd : nullptr;
        bool yes = false;
        if (sd)
            for (const Field& o : sd->fields) count_exprs(p.strict_ann(sd, o), [&](const Expr* e) { yes |= mentions(e, x->name); });
        return yes;
    }
    static String said(const Expr* m) {
        const Field* x = field(m);
        return "'" + String(x ? interner().name(x->name) : StringView("this")) + "'";
    }
    // 's->h.n = k' and 's->h = z', where the count is 'h.n'.
    void nested_count(const Expr* e) {
        if (e->kind != ExprKind::Member) return;
        for (const Expr* m = e; m->kind == ExprKind::Member; m = m->a)
            if (m->ty->is_struct() && counts_another(m))
                return refuse(e->loc, SafeC::CountChanged,
                              said(m) + " holds the count of another field, which this change would not be checked against: set the "
                              "whole struct at once, or keep the count in a field of its own");
    }
    void changed(const Expr* e, bool address) {
        while (e->kind == ExprKind::Cast) e = e->a;
        half(e);
        nested_count(e);
        if (e->kind != ExprKind::Member) return;
        const Field* x = field(e);
        for (const auto& t : p.strict_ban().tags)
            if (x && t.in == e->a->ty->sd && t.field == x->name)
                return refuse(e->loc, SafeC::UnionMember,
                              said(e) + " is the tag of a union, and changing it this way would leave the union holding another "
                              "member's bytes: assign it by name, together with the member");
        if (address && e->ty->is_integer() && counts_another(e))
            refuse(e->loc, SafeC::CountChanged,
                   said(e) + " is the count of another field, and a write through its address would not be checked: use a local "
                   "variable and assign the field from it");
    }

    // '__real__ z' as a place: only its value has a rule.
    void half(const Expr* e) {
        if (e->kind == ExprKind::Member && p.is_cplx(e->a->ty)) p.strict_unruled(e->loc, "__real__' or '__imag__");
    }

    // ---- Order of evaluation

    struct Effects {
        bool call = false, pointer_set = false;
    };
    static void effects(const Expr* e, Effects& x) {
        if (!e) return;
        if (e->kind == ExprKind::Call) {
            const Type* ft = e->fn ? e->fn->ty : nullptr;
            const StringView n = e->fn ? OwnRules::name(e->fn) : StringView();
            if (!n.starts_with("__ftl"))
                for (usize i = e->fn ? e->fn->hidden : 0; i < e->args().size(); ++i) {
                    const Type* t = ft && i < ft->params.size() ? ft->params[i] : e->args()[i]->ty;
                    x.call |= t->is_struct() || (t->is_ptr() && !OwnRules::to_const({t, nullptr, 0}) && t->base->kind != TypeKind::Func);
                }
        }
        if ((e->kind == ExprKind::Assign || e->kind == ExprKind::PreInc || e->kind == ExprKind::PostInc)
            && !(e->a->kind == ExprKind::Var && e->a->var->is_temp))
            x.pointer_set |= !e->a->ty->is_arith();
        effects(e->a, x), effects(e->b, x), effects(e->third(), x);
        for (const Expr* y : e->args()) effects(y, x);
    }
    struct Reads {
        bool memory = false, variable = false;
    };
    static void reads(const Expr* e, Reads& x, bool value = true) {
        if (!e) return;
        if (e->kind == ExprKind::AddrOf) return reads(e->a, x, false);
        if (value && e->ty->is_ptr() && e->is_lvalue()) (e->kind == ExprKind::Var && !e->var->global ? x.variable : x.memory) = true;
        if (e->kind == ExprKind::Member) return reads(e->a, x, false);
        reads(e->a, x), reads(e->b, x), reads(e->third(), x);
        for (const Expr* y : e->args()) reads(y, x);
    }
    void order(const Expr* a, const Expr* b, SrcLoc loc) {
        Effects x;
        effects(b, x);
        if (!x.call && !x.pointer_set) return;
        Reads y;
        reads(a, y);
        if (y.memory || (y.variable && x.pointer_set))
            refuse(loc, SafeC::OrderOfEvaluation,
                   "C does not say which side of this runs first, and one reads a pointer that the other may change or free: do it in "
                   "two statements");
    }

    // ---- Locks

    const StrictLevel* guard(const Expr* e, String& name) const {
        for (;;) {
            if (e->kind == ExprKind::Var) {
                const StrictDecl* d = p.strict_ann(e->var);
                name = String(OwnRules::name(e->var));
                return d && d->own.has(Ann::GuardedBy) ? &d->own : nullptr;
            }
            if (e->kind == ExprKind::Member) {
                const Field* x = field(e);
                const StrictDecl* d = x ? p.strict_ann(e->a->ty->sd, *x) : nullptr;
                if (d && d->own.has(Ann::GuardedBy)) return name = String(interner().name(x->name)), &d->own;
                e = e->a;
                continue;
            }
            if (e->kind != ExprKind::Deref) return nullptr;
            // 'arr[i]' and '(&hits)[0]' are in what the address was taken of.
            const Expr* q = lib_from(e->a);
            if (q->kind != ExprKind::AddrOf) return nullptr;
            e = q->a;
        }
    }
    const StrictLevel* guarded_argument(const Expr* a, String& name) const {
        for (;; a = a->a) {
            // The tree has '&arr[1]' as 'arr + 1'.
            if (auto it = p.strict_.address_of.find(a); it != p.strict_.address_of.end()) return guard(it->second, name);
            if (a->kind != ExprKind::Cast || !a->a->ty->is_ptr()) break;
        }
        if (a->kind == ExprKind::Cast && a->a->ty->kind == TypeKind::Array) return guard(a->a, name);
        return a->kind == ExprKind::AddrOf ? guard(a->a, name) : nullptr;
    }
    // A pointer into guarded data that is kept would reach it without the lock. Used on the spot it is fine: indexed,
    // compared, or handed straight to a function called by name, where the lock is checked at the call.
    UnorderedSet<const Expr*> on_the_spot{};
    UnorderedSet<u64> told{};
    void used_here(const Expr* e) {
        bool address = false;
        for (;; e = e->a) {
            address |= p.strict_.address_of.contains(e);
            if (e->kind != ExprKind::Cast || !(e->a->ty->is_ptr() || e->a->ty->kind == TypeKind::Array)) break;
        }
        // '&table[1]' is an address, 'table + 1' is arithmetic on one that was kept.
        on_the_spot.insert(address ? lib_from(e) : e);
    }
    // The parser drops an operand of 'sizeof', and what '!&hits' tests. Safe C has rules for those too.
    void dropped_addresses() {
        for (const auto& a : p.strict_.addresses)
            if (a.loc.line >= f->loc.line && (!a.address || !seen.contains(a.address))) refuse_kept(a.of, a.loc);
    }
    void kept_guarded(const Expr* e) {
        if (!on_the_spot.contains(e)) refuse_kept(e->a, e->loc);
    }
    void refuse_kept(const Expr* of, SrcLoc loc) {
        String name;
        if (guard(of, name) && told.insert(u64{loc.line} << 32 | loc.col).second)
            refuse(loc, SafeC::Guarded,
                   "'" + name + "' is guarded by a lock, and a pointer to it kept here could be used without the lock: pass '&" + name
                               + "' directly to the function that needs it");
    }
    static bool borrows(OwnT t) {
        if (!OwnRules::ptr(t) || OwnRules::fn_ptr(t)) return false;
        const OwnKind k = OwnRules::kind(t);
        return k != OwnKind::Owned && k != OwnKind::Static && k != OwnKind::Unchecked;
    }
    void locks(const Expr* e) {
        const Func* g = e->fn;
        if (!g || g->dispatcher) return;
        const auto& args = e->args();
        const OwnT ret{g->ty->base, p.strict_return(g), 0};
        bool first = borrows(ret) || (g->hidden && r.view(args[0]->ty->base));
        const StrictDecl* d = p.strict_ann(g);
        const StrictNote* gives = d ? d->own.get(Ann::Releases) : nullptr;
        for (usize i = g->hidden, k = 0; i < args.size() && i < g->ty->params.size(); ++i, ++k) {
            String name;
            const StrictLevel* by = guarded_argument(args[i], name);
            const OwnLib kind = OwnRules::library(OwnRules::name(g));
            if (first && borrows(r.param(g, k)) && !(k == 0 && kind == OwnLib::InsideSecond)) {
                first = false;
                if (by)
                    refuse(args[i]->loc, SafeC::Guarded,
                           "'" + name + "' is guarded by a lock, and this call returns a pointer that may be into it, which would "
                           "outlive the lock: copy the value out while the lock is held");
            }
            if (!by || !gives) continue;
            for (const Expr* l : gives->exprs)
                for (const Expr* m : by->get(Ann::GuardedBy)->exprs)
                    if (const Var *a = lock(l), *b = lock(m); a && a == b)
                        return refuse(args[i]->loc, SafeC::Guarded, "'" + name + "' is guarded by a lock that '" + String(OwnRules::name(g))
                                                        + "' gives back, so it could use this pointer after unlocking: pass a copy of the value");
        }
    }
    static const Var* lock(const Expr* e) {
        while (e->kind == ExprKind::AddrOf || e->kind == ExprKind::Cast) e = e->a;
        return e->kind == ExprKind::Var ? e->var : nullptr;
    }

    // ---- The walk. 'used': the value is kept, not only tested or thrown away.

    void stmt(const Stmt* s) {
        if (!s || !seen.insert(s).second) return;
        const bool in = p.strict_in_unsafe(s);
        unsafe += in;
        if (s->kind == StmtKind::Return && s->expr) returned(s->expr);
        // '_Take' is a macro with a pointer to the owner in it.
        if (s->kind == StmtKind::Decl && s->var && !s->var->global && !s->var->is_temp && !(taking && OwnRules::name(s->var) == "__safec_p"))
            r.check_local(s->var, s->var->loc.line ? s->var->loc : s->loc);
        if (s->kind == StmtKind::Decl && s->var && s->var->cleanup()) p.strict_unruled(s->loc.line ? s->loc : s->var->loc, "cleanup");
        const bool kept = s->kind == StmtKind::Return || s->kind == StmtKind::Decl || s->kind == StmtKind::Switch;
        stmt(s->init), expr(s->expr, kept), stmt(s->body), stmt(s->else_stmt()), expr(s->step_expr(), false);
        for (const Stmt* x : s->list()) stmt(x);
        unsafe -= in;
    }
    // One 'char' is all a plain 'char *' result says it points at.
    void returned(const Expr* e) {
        const Type* t = f->ty->base;
        const StrictType* a = p.strict_return(f);
        if (!lib_text(t) || f->hidden || (a && !a->levels.empty() && (a->levels[0].set & ~(u64{1} << u32(Ann::Nullable) | u64{1} << u32(Ann::Nonnull)))))
            return;
        if (allocates) return;
        while (e->kind == ExprKind::Cast && e->a->ty->is_ptr()) e = e->a;
        if (e->kind == ExprKind::Add || e->kind == ExprKind::Sub)
            refuse(e->loc.line ? e->loc : f->loc, SafeC::LengthUnknown,
                   "this returns a pointer into a buffer as a pointer to one 'char', so its caller can't read the rest: return an index, "
                   "or say how long it is with '__counted_by(n)' or '__null_terminated'");
    }
    void expr(const Expr* e, bool used) {
        if (!e || !seen.insert(e).second) return;
        const bool in = p.strict_in_unsafe(e);
        unsafe += in;
        const StrictNote* forge = e->kind == ExprKind::Cast ? p.strict_forge(e) : nullptr;
        const bool take = forge && forge->kind == Ann::Take;
        taking += take;
        node(e, used);
        const ExprKind k = e->kind;
        const bool tests = k == ExprKind::LogNot || k == ExprKind::LogAnd || k == ExprKind::LogOr || k == ExprKind::Eq || k == ExprKind::Ne;
        const bool thrown = k == ExprKind::Cast && (e->ty->kind == TypeKind::Void || e->ty->kind == TypeKind::Bool);
        const bool same = k == ExprKind::Cast && !thrown;
        expr(e->a, tests || thrown || k == ExprKind::Cond || k == ExprKind::Comma ? false : same ? used : true);
        expr(e->b, tests ? false : k == ExprKind::Cond || k == ExprKind::Comma ? used : true);
        expr(e->third(), used);
        for (const Expr* x : e->args()) expr(x, true);
        stmt(e->body_stmt());
        taking -= take;
        unsafe -= in;
    }
    void node(const Expr* e, bool used) {
        switch (e->kind) {
            case ExprKind::Var: return library_variable(e);
            case ExprKind::Comma: // where 'table[f()] += 1' keeps its place, but not '(int *){&hits}'
                if (const Expr* set = e->a; set->kind == ExprKind::Assign && set->a->kind == ExprKind::Var && set->a->var->is_temp
                                            && !(e->b->kind == ExprKind::Var && e->b->var == set->a->var))
                    used_here(set->b);
                return;
            case ExprKind::Lt:
            case ExprKind::Le:
            case ExprKind::Gt:
            case ExprKind::Ge:
            case ExprKind::Eq:
            case ExprKind::Ne: return used_here(e->a), used_here(e->b);
            case ExprKind::AddrOf:
                kept_guarded(e);
                if (e->a->kind == ExprKind::Var && !e->a->var->global && !e->a->var->is_temp && counts.contains(e->a->var))
                    refuse(e->loc.line ? e->loc : e->a->loc, SafeC::CountChanged,
                           "'" + String(OwnRules::name(e->a->var)) + "' is the count of another pointer, and a write through its address "
                           "would not be checked: use another variable and assign this one from it");
                return changed(e->a, true);
            case ExprKind::PreInc:
            case ExprKind::PostInc: return changed(e->a, false);
            case ExprKind::Assign:
                nested_count(e->a), half(e->a);

                if (e->a->ty->is_struct() && r.holds_sync(e->a->ty) && copies(e->b)) sync(e->loc, e->a->ty);
                read_only(e->b, e->a->ty);
                kept_text(e);
                if (!unsafe && e->a->kind == ExprKind::Var && !e->a->var->is_temp && !e->a->var->global && e->a->ty->atomic && e->a->ty->is_ptr())
                    r.later.push_back({e->a->var->loc.line ? e->a->var->loc : e->loc, SafeC::NoOwnershipRule,
                                       "a pointer in an '_Atomic' has no ownership rule: keep an index, or guard the pointer with a lock"});
                length(e);
                return;
            case ExprKind::InitList:
                for (const Expr* x : e->args())
                    if (x && x->ty && x->ty->is_struct() && r.holds_sync(x->ty) && copies(x)) sync(x->loc, x->ty);
                return;
            case ExprKind::Member:
                if (e->a->ty->atomic && e->a->ty->is_struct())
                    refuse(e->loc, SafeC::AtomicBypassed,
                           "a member of an '_Atomic' struct is read or written without the atomic operation: load the whole struct, change "
                           "the copy, and store it");
                return;
            case ExprKind::Add:
            case ExprKind::Sub:
                if (!e->ty->is_ptr()) return;
                return e->a->ty->is_ptr() ? order(e->a, e->b, e->loc) : order(e->b, e->a, e->loc);
            case ExprKind::Deref:
                if (e->spelled) on_the_spot.insert(lib_from(e->a));
                if (lib_from(e->a)->kind == ExprKind::AddrOf)
                    if (const Expr* m = lib_from(e->a)->a; m->kind == ExprKind::Member && m->a->ty->is_struct() && !m->a->ty->sd->fields.empty()
                                                           && interner().name(m->a->ty->sd->fields.back().name) == "__ftl_vlanes")
                        return lane(e);
                if (e->vec_elem) lane(e);
                return;
            case ExprKind::Call:
                locks(e);
                if (e->fn && !e->fn->dispatcher)
                    for (const Expr* a : e->args()) used_here(a);
                if (e->fn && OwnRules::name(e->fn) == "__builtin_unreachable") p.strict_unruled(e->loc, "__builtin_unreachable");
                return call(e, used);
            default: return;
        }
    }
    void sync(SrcLoc loc, const Type* t) {
        refuse(loc, SafeC::AtomicBypassed,
               "'" + Types::display(t) + "' holds an '_Atomic' or a lock, and copying, assigning or clearing it whole touches them without "
               "the atomic operations or the lock: use its fields one by one");
    }
    static bool copies(const Expr* e) {
        while (e->kind == ExprKind::Cast || e->kind == ExprKind::Comma) e = e->kind == ExprKind::Cast ? e->a : e->b;
        if (e->kind == ExprKind::Var) return !e->var->is_temp;
        return e->kind == ExprKind::Member || e->kind == ExprKind::Deref;
    }
    // main's argument strings: any thread may be handed one.
    bool argument_string(const Expr* e) const {
        if (!is_main) return false;
        while (e->kind == ExprKind::Cast && e->a->ty->is_ptr()) e = e->a;
        if (!lib_text(e->ty) || e->kind != ExprKind::Deref) return false;
        const Expr* q = lib_from(e->a);
        return q->kind == ExprKind::Var && std::ranges::find(f->params, q->var) != f->params.end();
    }
    void read_only(const Expr* e, const Type* to) {
        if (to->is_ptr() && !OwnRules::to_const({to, nullptr, 0}) && argument_string(e))
            refuse(e->loc.line ? e->loc : f->loc, SafeC::SharedMutable,
                   "main's argument strings are read only, since any thread may be handed one: make this pointer's type "
                   "'const char *', or change a copy");
    }
    bool frees(const Func* g) const {
        return g && (r.library(OwnRules::name(g)) == OwnLib::Frees || r.any_decl(g, [](const OwnFnDecl& d) { return !d.takes.empty(); }));
    }
    void parameters() {
        for (usize i = f->hidden; i < f->params.size(); ++i) {
            const Var* v = f->params[i];
            const Type* t = v->ty;
            const SrcLoc loc = v->loc.line ? v->loc : f->loc;
            if (v->restrict_ptr) refuse(loc, SafeC::Restrict,
                                        "'restrict' promises that no other pointer reaches this memory, and nothing checks it: leave it out");
            while (t->is_ptr()) t = t->base;
            for (; t->kind == TypeKind::Array; t = t->base)
                if (t->vla()) {
                    refuse(loc, SafeC::LengthUnknown,
                           "a parameter whose row length is another parameter is not checked: pass one row at a time, or a flat array with "
                           "'__counted_by(rows * cols)'");
                    break;
                }
        }
        if (!is_main) return;
        for (usize i = f->hidden; i < f->params.size(); ++i) {
            const Var* v = f->params[i];
            const StrictDecl* d = p.strict_ann(v);
            if (!d || d->type.levels.empty()) continue;
            const SrcLoc loc = v->loc.line ? v->loc : f->loc;
            if (counted(d->type.levels[0])) {
                const StrictNote* n = nullptr;
                for (const StrictNote* x : d->type.levels[0].notes)
                    if (!x->exprs.empty()) n = x;
                const Expr* c = n && n->kind == Ann::CountedBy ? n->exprs[0] : nullptr;
                while (c && c->kind == ExprKind::Cast) c = c->a;
                if (i != 1 || !c || c->kind != ExprKind::Var || c->var->name != f->params[0]->name)
                    refuse(loc, SafeC::LengthUnknown, "the only count 'main' is given is 'argc'");
            }
            const bool said = counted(d->type.levels[0]) || (d->type.levels.size() > 1 && d->type.levels[1].set);
            if (i && said && v->ty->is_ptr() && lib_text(v->ty->base) && !OwnRules::to_const({v->ty->base, nullptr, 0}))
                refuse(loc, SafeC::SharedMutable,
                       "the strings in '" + String(OwnRules::name(v)) + "' are read only, since any thread may be handed one: write "
                       "'const char' in its type");
        }
    }
    // An array whose length is known only when it runs is not zeroed.
    void lengths() {
        for (const auto& [v, t] : p.vla_types_) {
            if (v->loc.line < f->loc.line || diag_line_in_system_header(v->loc.line) || !r.vlas.insert(v).second) continue;
            const Type* e = t;
            while (e->kind == TypeKind::Array) e = e->base;
            if (!p.strict_plain(const_cast<Type*>(e), true))
                refuse(v->loc, SafeC::NotZeroed,
                       "a variable-length array is not zeroed, and '" + Types::display(e) + "' holds pointers, so reading one before it is "
                       "set reads whatever was there: use a constant length, or 'calloc'");
        }
    }
    // A string a function made, kept as a plain 'char *', which may be written past its end.
    void kept_text(const Expr* e) {
        const Var* v = e->a->kind == ExprKind::Var && !e->a->var->is_temp && lib_text(e->a->ty) ? e->a->var : nullptr;
        const StrictDecl* d = v ? p.strict_ann(v) : nullptr;
        if (!d || d->type.levels.empty() || std::ranges::find(f->params, v) != f->params.end()) return;
        const StrictLevel& l = d->type.levels[0];
        if (!l.has(Ann::Owned) || l.has(Ann::NullTerminated) || l.has(Ann::TerminatedBy) || l.has(Ann::Single) || counted(l)) return;
        const Expr* c = e->b;
        while (c->kind == ExprKind::Cast && c->a->ty->is_ptr()) c = c->a;
        if (c->kind != ExprKind::Call || !c->fn || !library(c->fn)) return;
        const StringView n = OwnRules::plain(OwnRules::name(c->fn));
        if (n != "strdup" && n != "strndup" && n != "realpath") return;
        // What it says it owns is lost in a block that says '__unsafe' as well.
        if (p.strict_unsafe(f)) return;
        r.later.push_back({v->loc.line ? v->loc : e->loc, SafeC::MayLeak,
                           "'" + String(OwnRules::name(v)) + "' is '_Owned', but as a local 'char *' it is a buffer with bounds, and '"
                                                  + String(n) + "' makes a string: declare it '__null_terminated' too"});
    }
    static const Type* run_length(const Type* t) {
        if (!t->is_ptr()) return nullptr;
        for (t = t->base; t->kind == TypeKind::Array; t = t->base)
            if (t->vla()) return t;
        return nullptr;
    }
    void length(const Expr* e) {
        if (e->a->kind != ExprKind::Var || e->a->var->is_temp || !run_length(e->a->ty)) return;
        refuse(e->a->var->loc.line ? e->a->var->loc : e->loc, SafeC::LengthUnknown,
               "the array length in this pointer's type is known only at run time, and is not checked "
               "against what it points to: point to the first element, with a count");
    }
    bool is_main = false;
    // Only the parser knows a lane index that is constant: the tree has it as an offset.
    void lane(const Expr* e) {
        const Expr* at = e->a;
        i64 off = 0;
        while (at->kind == ExprKind::Add || at->kind == ExprKind::Cast) {
            if (at->kind == ExprKind::Add) {
                if (at->b->kind != ExprKind::Int) return bad_lane(e);
                off += at->b->ival;
            }
            at = at->a;
        }
        if (at->kind == ExprKind::AddrOf && (off < 0 || off + i64(e->ty->size) > i64(at->a->ty->size))) bad_lane(e);
    }
    void bad_lane(const Expr* e) {
        refuse(e->loc, SafeC::LengthUnknown,
               "the lane index of a vector is not checked: use a constant below its number of lanes, or store the vector into an array first");
    }
    void library_variable(const Expr* e) {
        const Var* v = e->var;
        if (!v->global || v->tls || v->is_temp || r.own_vars.contains(v)) return;
        if (r.mine(v->loc) && !contains(Libc::variables, OwnRules::name(v))) return;
        const Type* t = v->ty;
        while (t->kind == TypeKind::Array) t = t->base;
        if (t->atomic || (t->cv & Type::cv_const) || v->is_const || (v->cv & Var::obj_const)) return;
        const StringView n = OwnRules::name(v);
        if (n.starts_with("__ftl") || n == "stdin" || n == "stdout" || n == "stderr") return;
        refuse(e->loc, SafeC::SharedMutable,
               "'" + String(n) + "' is a variable of the C library that any thread may change, so two threads could race on it: use it "
               "only inside '__unsafe', while one thread runs");
    }
    void call(const Expr* e, bool used) {
        const Func* g = e->fn;
        if (!g) return;
        const auto& args = e->args();
        const bool gone = frees(g);
        for (usize i = g->hidden; i < args.size() && i < g->ty->params.size(); ++i) {
            const Type *to = g->ty->params[i], *was = to->is_ptr() ? original_pointee(args[i]) : nullptr;
            read_only(args[i], to);
            if (!was || gone) continue;
            const StructDef *x = was->is_struct() ? was->sd : nullptr, *y = to->base->is_struct() ? to->base->sd : nullptr;
            if (x != y && x && r.holds_sync(was)) sync(args[i]->loc, was);
        }
        for (usize i = g->hidden; i < args.size() && !g->dispatcher; ++i) {
            const StrictType* a = p.strict_param(g, i - g->hidden);
            if (!a || a->levels.empty() || !(counted(a->levels[0]) || a->levels[0].has(Ann::Indexable) || a->levels[0].has(Ann::BidiIndexable)))
                continue;
            for (usize k = g->hidden; k < args.size(); ++k)
                if (k != i) order(args[i], args[k], args[i]->loc);
        }
        // What fgets and getcwd return is the buffer, which can still be changed.
        if (!used || !library(g) || !lib_text(g->ty->base) || OwnRules::to_const({g->ty->base, nullptr, 0})) return;
        const StringView n = OwnRules::plain(OwnRules::name(g));
        if (n != "fgets" && n != "getcwd") return;
        if (!args.empty() && Parser::null_ptr_const(args[0])) return;
        refuse(e->loc, SafeC::Terminator,
               "the result of '" + String(n) + "' is a string inside a buffer that can still be changed: only test it, and read the "
               "buffer itself");
    }
    bool allocates = false;
};

}

// Declared by the C library, not by some other library's header.
static bool lib_header(const Func* f) {
    if (f->runtime) return true;
    const char* file = nullptr;
    u32 line = 0;
    return diag_line_file(f->loc.line, &file, &line) && file && StringView(file).contains("/usr/include/");
}

// Something the ownership rules have nothing to say about, so a block that says '__unsafe' does not allow it: only a whole function does.
void Parser::strict_unruled(SrcLoc loc, StringView op) {
    if (!strict_rules || cxx() || soft_depth || in_runtime() || !fn_ || strict_unsafe(fn_) || diag_line_in_system_header(loc.line)) return;
    if (op == "a variable-length array")
        return strict_own().later.push_back({loc, SafeC::NoOwnershipRule,
                                             "a variable-length array has no ownership rule: give the array a constant size, or use 'malloc'"});
    const bool believed = op == "__builtin_assume" || op == "__builtin_unreachable" || op == "unreachable";
    strict_own().later.push_back({loc, believed ? SafeC::TrustedPromise : SafeC::NoOwnershipRule, "'" + String(op) + (believed
        ? "' is believed, and nothing checks it: call 'abort()' where the program must not get to"
        : "' has no ownership rule: use it in a small function annotated '__unsafe'")});
}

Expr* Parser::strict_address(Expr* of, Expr* address, SrcLoc loc) {
    if (soft_depth || in_runtime() || !address->ty->is_ptr()) return address;
    if (of->kind == ExprKind::Deref) {
        // '&*p' is given a node of its own, so that a check of 'p' itself is not one of this.
        const SrcLoc at = address->loc;
        address = un(ExprKind::Cast, address->ty, address);
        address->loc = at;
    }
    strict_.addresses.push_back({of, address, loc});
    strict_.address_of[address] = of;
    return address;
}

// A call by name of a function of the C library, before the tree loses which one it was.
void Parser::strict_library_call(const Func* f, const Vec<Expr*>& args, SrcLoc loc) {
    const StringView n = interner().name(f->name);
    OwnRules& r = strict_own();
    if ((!f->runtime && r.mine(f)) || f->is_static || (f->attrs & FnAttr::Internal)) return;
    auto refuse = [&](SrcLoc l, SafeC code, const String& text) {
        if (!l.line) l = loc;
        if (strict_refuses(l)) strict_error(l, code, "{}", text);
    };
    const String name(n);
    auto null_at = [&](usize i) { return i < args.size() && null_ptr_const(args[i]); };
    const Libc::Fn* known = Libc::find(n);
    if (known && known->ban != Libc::Ban::None) {
        if ((n == "realpath" || n == "setlocale" || n == "accept" || n == "accept4") && null_at(1)) return;
        if (n == "recvfrom" && null_at(4)) return;
        return refuse(loc, Libc::reasons[usize(known->ban)].code, "'" + name + "' " + String(Libc::reasons[usize(known->ban)].why) + ": " + String(Libc::reasons[usize(known->ban)].instead));
    }
    auto is_ptr = [](const Type* t) { return t->is_ptr() || t->kind == TypeKind::Ref; };
    if (!f->runtime && !f->hidden && !f->ty->variadic && !is_ptr(f->ty->base) && none_of(f->ty->params, is_ptr) && !(f->attrs & FnAttr::Const)
        && !OwnRules::compiler_knows(n) && !Libc::has(n, Libc::AnyThread)
        && !r.any_decl(f, [](const OwnFnDecl& d) { return d.types_file; }))
        return refuse(loc, SafeC::UncheckedCall,
                      "'" + name + "' may use memory the whole program shares, and nothing says that any thread may call it: declare it in "
                      "a types file, or call it from a small '__unsafe' function");
    if (const usize named = f->ty->params.size(); known && (known->facts & Libc::MayCreate) && args.size() == named) {
        i64 flags = Libc::creates;
        if (constant_int(args.back(), &flags); flags & Libc::creates)
            return refuse(loc, SafeC::UncheckedCall,
                          "'" + name + "' may create the file here and reads its mode from an argument that is not passed: add it ('0600'), or "
                          "'0' if the file is never created");
    }
    if (n == "fcntl" && args.size() > 2 && args[2]->ty->is_ptr())
        return refuse(loc, SafeC::UncheckedCall,
                      "nothing says how much memory 'fcntl' accesses with this command: call it from a small '__unsafe' function that checks it");
    // Its header says nothing about a buffer it is given, and no rule here does.
    if (OwnRules::library(n) == OwnLib::None && !OwnRules::compiler_knows(n) && !n.starts_with("__") && lib_header(f)
        && !r.any_decl(f, [](const OwnFnDecl& d) { return d.types_file; }))
        for (usize i = 0; i < args.size() && i < f->ty->params.size(); ++i) {
            const Type* t = f->ty->params[i];
            const bool writes = t->is_ptr() && !t->const_pointee && !(t->pcv & Type::cv_const) && !(t->base->cv & Type::cv_const);
            if (!writes || null_ptr_const(args[i]) || !(t->base->kind == TypeKind::Void || lib_text(t))) continue;
            return refuse(loc, SafeC::UncheckedCall,
                          "nothing says how much memory '" + name + "' writes, so this call can't be checked: declare it with its sizes in a "
                          "types file, or call it from a small '__unsafe' function that checks them");
        }
    if (n.starts_with("strto") && args.size() > 1 && f->ty->params[1]->is_ptr() && f->ty->params[1]->base->is_ptr() && !null_at(1)) {
        // What the text was before it became a 'const char *'.
        auto fixed = [&](auto& self, const Expr* e) -> bool {
            while (e->kind == ExprKind::Cast && (e->a->ty->is_ptr() || e->a->ty->kind == TypeKind::Array)) e = e->a;
            if (e->kind == ExprKind::Cond) return self(self, e->b) || self(self, e->third());
            if (e->kind == ExprKind::Add || e->kind == ExprKind::Sub) return self(self, e->a);
            if (string_literal_type(e) || e->kind == ExprKind::Str) return true;
            const Expr* o = e->kind == ExprKind::AddrOf ? e->a : e;
            while (o->ty->kind == TypeKind::Array && o->kind == ExprKind::Member) o = o->a;
            if (o->kind == ExprKind::Var && !o->ty->is_ptr() && (o->var->is_const || (o->var->cv & Var::obj_const))) return true;
            const Type* t = e->ty;
            return t->is_ptr() ? OwnRules::to_const({t, nullptr, 0}) || (e->kind == ExprKind::Var && (e->var->cv & Var::pointee_const))
                               : t->kind == TypeKind::Array && (t->base->cv & Type::cv_const);
        };
        if (fixed(fixed, args[0]))
            refuse(loc, SafeC::ConstRemoved, "'" + name + "' would set a pointer that can write to text that must not change: pass NULL for the end");
    }
    if (one_of(n, {"frexp", "frexpf", "frexpl", "modf", "modff", "modfl", "remquo", "remquof", "remquol"}) && !args.empty())
        strict_out_argument(args.back(), n);
    if (one_of(n, {"free", "realloc", "reallocf"}) && !args.empty())
        if (const Type* t = original_pointee(args[0]);
            t && t->kind == TypeKind::Struct && one_of(interner().name(t->sd->name), {"__ftl_FILE", "_IO_FILE", "__dirstream", "__ftl_DIR"}))
            refuse(loc, SafeC::WrongDeallocator, "a '" + Types::display(t) + "' is closed, not freed: call 'fclose', 'pclose' or 'closedir'");
    // A struct the library's own header leaves incomplete, as FILE, is its business.
    auto named_here = [&](u32 tag) {
        if (one_of(interner().name(tag), {"FILE", "_IO_FILE", "__ftl_FILE", "DIR", "__dirstream"})) return false;
        for (usize k = user_start_; k < pos_; ++k)
            if (toks_[k].kind == Tok::Ident && toks_[k].sym == tag && diag_line_in_system_header(toks_[k].line)) return false;
        return true;
    };
    if (one_of(n, {"fwrite", "fread"}))
        for (const Expr* a : args)
            if (const Type* t = a->ty->is_ptr() || a->ty->kind == TypeKind::Array ? original_pointee(a) : nullptr;
                t && t->kind == TypeKind::Struct && !t->sd->complete && named_here(t->sd->name))
                refuse(a->loc, SafeC::LengthUnknown,
                       "'" + Types::display(t) + "' is not complete here, so nothing says how much memory this points to");
}

// A number the compiler or library writes whole through a pointer nothing checks.
void Parser::strict_out_argument(const Expr* a, StringView name) {
    const Expr* e = a;
    while (e->kind == ExprKind::Cast && e->a->ty->is_ptr()) e = e->a;
    const Var* v = e->kind == ExprKind::AddrOf && e->a->kind == ExprKind::Var ? e->a->var : nullptr;
    if (v && !v->global && v->ty->is_arith()) return;
    if (strict_refuses(a->loc))
        strict_error(a->loc, SafeC::UncheckedCall,
                     "'{}' writes through this pointer unchecked: pass '&variable' of a plain local variable, and copy the value where it "
                     "belongs after the call", String(name));
}

// A definition with the name of a library function replaces it for the whole program.
void Parser::strict_library_definition(const Func* f, SrcLoc loc) {
    const StringView n = interner().name(f->name);
    OwnRules& r = strict_own();
    // In C++ an overload with the same name is another function.
    if (f->is_static || decl_internal_ || (cxx() && !f->extern_c)) return;
    const bool by_name = (OwnRules::library(n) != OwnLib::None && !(OwnRules::library(n) == OwnLib::Stops && !n.starts_with("__assert")))
        || Libc::has(n, Libc::NotYours);
    const bool by_prefix = std::ranges::any_of(std::initializer_list<StringView>{"_Z", "__cxa_", "__gxx_", "_Unwind_", "__assert", "__stack_chk",
                                                                            "__chk_fail", "pthread_"}, [&](StringView x) { return n.starts_with(x); });
    if (by_name || by_prefix)
        return strict_error(loc, SafeC::TrustedPromise,
                            "'{}' is the C library's, and code that calls it relies on what that one does: use another name, or define it "
                            "'__unsafe'", String(n));
    r.any_decl(f, [&](const OwnFnDecl& d) {
        if (!d.system || OwnRules::legacy_file(d.loc)) return false;
        const char* file;
        u32 line;
        map_line(d.loc.line, &file, &line, false);
        const StringView path(file);
        strict_error(loc, SafeC::TrustedPromise,
                     "'{}' is declared in a system header ('{}'), and code that calls it relies on what the library's does: use another name, "
                     "or define it '__unsafe'", String(n), String(path.substr(path.rfind('/') + 1)));
        return true;
    });
}

void Parser::strict_library_function(Func* f, Stmt* body) {
    if (!strict_rules || cxx()) return;
    struct Forget {
        Parser& p;
        ~Forget() { p.strict_.addresses.clear(), p.strict_.address_of.clear(); }
    } forget{*this};
    if (strict_unsafe(f) || f->body_errors || !f->loc.line || diag_line_in_system_header(f->loc.line)) return;
    LibCheck c{*this, strict_own(), f};
    c.is_main = OwnRules::name(f) == "main";
    c.parameters();
    c.lengths();
    c.allocates = strict_ban().promises[f].bits & PromAllocSize;
    c.find_counts();
    c.stmt(body);
    c.dropped_addresses();
}

// A pthread mutex that starts as anything but its initializer may lock nothing.
void Parser::strict_library_global(const Var* v, const Expr* init, SrcLoc loc) {
    OwnRules& r = strict_own();
    if (!strict_rules || cxx() || soft_depth) return;
    if (!in_runtime()) r.own_vars.insert(v);
    if (init && r.mine(loc)) LibCheck{*this, r, nullptr}.expr(init, true);
    if (v->tls || !r.mine(loc)) return;
    const Type* t = v->ty;
    while (t->kind == TypeKind::Array) t = t->base;
    if (!r.capability(t)) return;
    const Entry* m = lookup(interner().intern("pthread_mutex_t"));
    const Type* mutex = m && m->kind == EntryKind::Type ? static_cast<const Type*>(m->p) : nullptr;
    // Whether every mutex in a value of this type starts as PTHREAD_MUTEX_INITIALIZER. A braced list has an element for each field.
    auto ready = [&](auto& self, const Type* x, const Expr* e) -> bool {
        const auto part = [&](usize i) { return e && e->kind == ExprKind::InitList && i < e->args().size() ? e->args()[i] : nullptr; };
        if (x->kind == TypeKind::Array) {
            const Type* one = x->base;
            while (one->kind == TypeKind::Array) one = one->base;
            if (!one->is_struct() || self(self, one, nullptr)) return true;
            for (i64 i = 0; i < x->count; ++i)
                if (!self(self, x->base, part(usize(i)))) return false;
            return true;
        }
        if (!x->is_struct() || !x->sd) return true;
        if (x->sd == mutex->sd) return part(0) && strict_.lock_inits.contains(part(0));
        for (usize i = 0; i < x->sd->fields.size(); ++i)
            if (!self(self, x->sd->fields[i].ty, part(i))) return false;
        return true;
    };
    if (!mutex || !mutex->is_struct()) return;
    if (!ready(ready, v->ty, init))
        strict_error(loc, SafeC::LockUnknown,
                     "'{}' is a lock, and a lock that is not initialized may lock nothing: write '= MUTEX_INIT'", String(interner().name(v->name)));
}

// ---- Types files

// Whether the struct body here describes one a system header already defined.
bool Parser::strict_restates(const StructDef* sd) const {
    return !cxx() && !soft_depth && !in_runtime() && sd->complete && sd->def_pos && sd->def_pos != pos_
        && diag_line_in_system_header(toks_[sd->def_pos].line) && !diag_line_in_system_header(toks_[pos_].line);
}
// Parsed as a struct of its own, so that the library's stays as the library wrote it.
void Parser::strict_restated_body(Type* st, u32 name) {
    const SrcLoc loc = toks_[pos_ - 1].loc();
    Type* now = arena().make<Type>();
    now->kind = TypeKind::Struct;
    now->sd = arena().make<StructDef>();
    now->sd->name = name, now->sd->is_union = st->sd->is_union, now->sd->def_pos = u32(pos_), now->sd->def_unit = u32(tu_count_);
    strict_.frames.emplace_back();
    class_body(now, name);
    strict_struct_end(now, false);
    strict_struct_notes(now, pos_, pos_);
    if (!strict_adopt(st, now, String(interner().name(name)), loc))
        strict_error(loc, SafeC::TrustedPromise,
                     "this describes 'struct {}' differently from the library, whose fields have other names, types or places: copy its "
                     "definition and add only annotations", String(interner().name(name)));
}
Type* Parser::strict_restated_typedef(u32 name, Type* t, SrcLoc loc) {
    if (cxx() || soft_depth || in_runtime() || diag_line_in_system_header(loc.line)) return t;
    const Entry* e = lookup(name);
    if (!e || e->kind != EntryKind::Type || !e->p) return t;
    Type* was = static_cast<Type*>(e->p);
    if (was == t || !was->is_struct() || !was->sd->def_pos || !diag_line_in_system_header(toks_[was->sd->def_pos].line)) return t;
    const StructDef* now = t->is_struct() ? t->sd : t->is_ptr() && t->base->is_struct() ? t->base->sd : nullptr;
    auto unnamed = [](const StructDef* sd) { return !sd->name || interner().name(sd->name).starts_with("__anon"); };
    if (!now || !unnamed(now)) return t;
    if (!t->is_struct() || !unnamed(was->sd) || !strict_adopt(was, t, String(interner().name(name)), loc))
        strict_error(loc, SafeC::TrustedPromise,
                     "this describes '{}' differently from the library, whose fields have other names, types or places: copy its definition "
                     "and add only annotations", String(interner().name(name)));
    return was;
}
// Moves what the restatement says of each field to the library's struct. False if they are not laid out alike.
bool Parser::strict_adopt(Type* was, Type* now, const String& name, SrcLoc loc) {
    StructDef *a = was->sd, *b = now->sd;
    OwnRules& r = strict_own();
    if (!r.types_file(loc)) {
        strict_error(loc, SafeC::TrustedPromise,
                     "this restatement of '{}' is believed as the library's contract, and nothing checks it: put it in a types file, a header "
                     "that starts with '#pragma clang safe_c types'", name);
        return true;
    }
    auto alike = [](const Type* x, const Type* y) {
        while (x->kind == TypeKind::Array && y->kind == TypeKind::Array && x->count == y->count) x = x->base, y = y->base;
        if (x->is_ptr() && y->is_ptr()) return x->base->kind == y->base->kind && x->base->size == y->base->size;
        return x->kind == y->kind && x->size == y->size && x->atomic == y->atomic && (!x->is_struct() || x->sd == y->sd || x->sd->name != y->sd->name);
    };
    if (a->is_union != b->is_union || a->fields.size() != b->fields.size() || was->size != now->size) return false;
    for (usize i = 0; i < a->fields.size(); ++i) {
        const Field &x = a->fields[i], &y = b->fields[i];
        if (x.name != y.name || x.offset != y.offset || x.bit_width != y.bit_width || x.bit_offset != y.bit_offset || !alike(x.ty, y.ty))
            return false;
    }
    if (auto it = strict_.fields.find(b); it != strict_.fields.end()) {
        auto said = it->second;
        strict_.fields[a] = std::move(said);
    }
    if (auto it = strict_.structs.find(b); it != strict_.structs.end())
        for (StrictNote* n : Vec<StrictNote*>(it->second.notes))
            if (!strict_.structs[a].has(n->kind)) strict_.structs[a].add(n);
    for (auto& [v, in] : strict_.field_of)
        if (in.first == b) in.first = a;
    for (auto& t : strict_ban().tags)
        if (t.in == b) t.in = a;
    r.described.insert(a), r.restated.insert(b);
    return true;
}

}
