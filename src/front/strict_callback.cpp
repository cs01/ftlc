// --strict: '__attribute__((callback(cb, user)))'. A 'static' function every use of which is as such a callback, handed one type of
// pointer, may turn its 'void *' back into that type. That takes the whole file to know, so each function's uses are collected as it is
// parsed and judged at the end.

#include "front/parser_impl.h"

namespace Ftl {
namespace {

const Expr* own_cb_peel(const Expr* e) {
    while (e && (e->kind == ExprKind::Cast || e->kind == ExprKind::Comma || (e->kind == ExprKind::AddrOf && e->a->kind == ExprKind::FuncRef)))
        e = e->kind == ExprKind::Comma ? e->b : e->a;
    return e;
}
bool own_cb_const(const Type* t) { return t->const_pointee || (t->pcv & Type::cv_const); }

struct CallbackWalk {
    Parser& p;
    OwnRules& r;
    const Func* f;
    Optional<OwnCallback> promise{};
    const Var *cb = nullptr, *user = nullptr;
    int unsafe = 0;
    UnorderedSet<const Expr*> placed{};
    SrcLoc broken{};

    void breaks(SrcLoc loc) {
        if (!unsafe && !broken.line) broken = loc.line ? loc : f->loc;
    }
    // An address already turned into the function's number is still its name.
    const Func* named(const Expr* e) const { return e->kind == ExprKind::FuncRef ? e->fn : e->kind == ExprKind::Int ? p.strict_named(e) : nullptr; }
    void stmt(const Stmt* s) {
        if (!s) return;
        const bool in = p.strict_in_unsafe(s);
        unsafe += in;
        stmt(s->init), expr(s->expr), stmt(s->body), stmt(s->else_stmt()), expr(s->step_expr());
        for (const Stmt* x : s->list()) stmt(x);
        unsafe -= in;
    }
    void expr(const Expr* e) {
        if (!e) return;
        const bool in = p.strict_in_unsafe(e);
        unsafe += in;
        if (e->kind == ExprKind::Call && e->fn) call(e);
        if (const Func* g = named(e); g && !placed.contains(e)) r.escapes.insert(g);
        if (e->kind == ExprKind::Cast && e->ty->is_ptr() && e->a->kind == ExprKind::Var) r.turned[e->a->var] += e->ty->base->kind != TypeKind::Void;
        if (e->kind == ExprKind::Var) {
            if (e->ty->is_ptr() && e->ty->base->kind == TypeKind::Void) ++r.reads[e->var];
            if (cb && (e->var == cb || e->var == user) && !placed.contains(e)) breaks(e->loc);
        }
        expr(e->a), expr(e->b), expr(e->third());
        for (const Expr* x : e->args()) expr(x);
        stmt(e->body_stmt());
        unsafe -= in;
    }
    void call(const Expr* e) {
        const auto& args = e->args();
        if (e->fn->dispatcher) {
            const Expr* to = own_cb_peel(args[e->fn->fp_id]);
            if (!cb || to->kind != ExprKind::Var || to->var != cb) return;
            placed.insert(to);
            usize k = promise->pos;
            k += k >= usize(e->fn->fp_id);
            const Expr* u = k < args.size() ? own_cb_peel(args[k]) : nullptr;
            if (u && u->kind == ExprKind::Var && u->var == user) placed.insert(u);
            else breaks(e->loc);
            return;
        }
        r.uses[e->fn].push_back({e, nullptr, ~0u, u32(e->fn->hidden), e->loc});
        const Optional<OwnCallback> c = r.callback(e->fn);
        if (!c || c->cb + e->fn->hidden >= args.size() || c->user + e->fn->hidden >= args.size()) return;
        const Expr *g = own_cb_peel(args[c->cb + e->fn->hidden]), *u = args[c->user + e->fn->hidden];
        const Func* back = named(g);
        if (back) {
            placed.insert(g);
            r.uses[back].push_back({nullptr, u, c->pos, 0, e->loc});
        }
        if (!unsafe && f && !p.strict_unsafe(f)) r.handed.push_back({e, u, back, c->pos});
        const Expr* v = own_cb_peel(u);
        if (cb && c->pos == promise->pos && (promise->later || !c->later) && g->kind == ExprKind::Var && g->var == cb && v->kind == ExprKind::Var
            && v->var == user)
            placed.insert(g), placed.insert(v);
    }
};

}

void Parser::strict_callback_function(Func* f, Stmt* body) {
    if (!strict_rules || cxx() || !f->loc.line || diag_line_in_system_header(f->loc.line)) return;
    OwnRules& r = strict_own();
    CallbackWalk w{*this, r, f};
    w.promise = r.callback(f);
    if (w.promise && !strict_unsafe(f)) w.cb = f->params[w.promise->cb + f->hidden], w.user = f->params[w.promise->user + f->hidden];
    w.stmt(body);
    if (w.broken.line)
        strict_error(w.broken, SafeC::FunctionType,
                     "'{}' is declared to call '{}' with '{}', so '{}' is only passed to '{}', and that is only called with it, or both go to "
                     "another function declared 'callback(...)': do that, or annotate '{}' '__unsafe'", String(OwnRules::name(f)),
              String(OwnRules::name(w.cb)), String(OwnRules::name(w.user)), String(OwnRules::name(w.user)), String(OwnRules::name(w.cb)),
              String(OwnRules::name(f)));
}

// A global's initializer can hold the address of a function.
void Parser::strict_callback_global(const Expr* init) {
    if (!strict_rules || cxx() || !init) return;
    CallbackWalk{*this, strict_own(), fn_}.expr(init);
}

bool Parser::strict_callback_cast(const Expr* e, Type* to, SrcLoc loc, const String& text) {
    const Var* v = e->kind == ExprKind::Var ? e->var : nullptr;
    if (cxx() || !v || !fn_ || !contains(fn_->params, v) || !strict_refuses(loc)) return false;
    strict_own().turns.push_back({fn_, v, to, loc, text});
    return true;
}

void Parser::strict_callback_end() {
    if (!strict_rules || cxx()) return;
    OwnRules& r = strict_own();
    for (const OwnFnDecl& d : r.decls)
        if (!d.system && d.cb != -1 && !r.callback(d.f))
            strict_error(d.cb_loc.line ? d.cb_loc : d.loc, SafeC::FunctionType,
                         "'callback' must name one function pointer parameter and exactly one 'void *' parameter handed to it: "
                         "write 'callback(cb, user)', with '__' for what the callback gets from elsewhere");
    UnorderedMap<const Var*, Vec<usize>> of;
    Vec<const Var*> order;
    for (usize i = 0; i < r.turns.size(); ++i) {
        if (!of.contains(r.turns[i].v)) order.push_back(r.turns[i].v);
        of[r.turns[i].v].push_back(i);
    }
    for (const Var* v : order) {
        const Vec<usize>& all = of[v];
        const OwnRules::Turn& t = r.turns[all[0]];
        const Func* f = t.f;
        const usize index = usize(std::ranges::find(f->params, v) - f->params.begin()) - f->hidden;
        auto same = [&](const Expr* a) {
            if (!a || null_ptr_const(a)) return true;
            while (a->kind == ExprKind::Cast && a->a->ty->is_ptr()) a = a->a;
            const Type* x = a->ty;
            const Type* base = x->is_ptr() || x->kind == TypeKind::Array ? x->base : nullptr;
            return base && Types::unqual(const_cast<Type*>(base)) == Types::unqual(t.to->base) && !(own_cb_const(x) && !own_cb_const(t.to));
        };
        bool ok = c_static_fns_.contains(const_cast<Func*>(f)) && !r.escapes.contains(f) && r.reads[v] == u32(all.size()) && r.turned[v] == u32(all.size());
        for (usize i : all) ok &= Types::unqual(r.turns[i].to->base) == Types::unqual(t.to->base) && own_cb_const(r.turns[i].to) == own_cb_const(t.to);
        for (const OwnRules::Use& u : r.uses[f])
            ok &= u.pos == ~0u ? index + u.skip >= u.call->args().size() || same(u.call->args()[index + u.skip]) : u.pos == index && same(u.user);
        if (ok) r.callback_users.insert(v);
        else for (usize i : all) strict_error(r.turns[i].loc, SafeC::PointerCast, "{}", r.turns[i].text);
    }
    for (const OwnRules::Handed& h : r.handed) {
        const Expr* a = h.user;
        while (a->kind == ExprKind::Cast && a->a->ty->is_ptr()) a = a->a;
        const Type* t = a->ty->is_ptr() || a->ty->kind == TypeKind::Array ? a->ty->base : nullptr;
        if (!t || t->kind == TypeKind::Void || (t->is_struct() && !t->sd->complete) || strict_plain(t, true) || null_ptr_const(a)) continue;
        const usize k = h.cb ? h.pos + h.cb->hidden : 0;
        if (h.cb && k < h.cb->params.size() && r.callback_users.contains(h.cb->params[k])) continue;
        strict_error(h.user->loc.line ? h.user->loc : h.call->loc, SafeC::PointerCast,
                     "'{}' holds pointers, and passing it as 'void *' lets '{}' write any bytes into it: give it a "
                     "'static' callback whose every use is with this type", Types::display(const_cast<Type*>(t)), String(OwnRules::name(h.call->fn)));
    }
}

}
