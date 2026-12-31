// MIT License, see LICENSE
// --strict: a local number is read only once every path has given it a value.
// Pointers are strict_null.cpp's: one that was given nothing is null there.
//
// Follows clang's -Wuninitialized, whose verdicts these must match: the address of
// a variable counts as giving it a value, and an error is on the branch that skips
// the assignment when that branch always leads to the read, else on the read.

#include "front/parser_impl.h"

namespace Ftl {

struct Parser::StrictInit {
    Parser& p;
    Func* f;

    enum Has : u8 { Value, Maybe, Nothing };
    struct Known {
        const Var* var;
        Has has = Nothing;
        SrcLoc branch{}; // Maybe: the condition whose one side gave no value
        u32 depth = 0;   // how many conditions deep the paths met
        bool operator==(const Known& o) const { return var == o.var && has == o.has; }
    };
    struct State {
        bool live = true;
        Vec<Known> vars; // declared and not certain to have a value
    };
    State st{};
    UnorderedMap<const void*, State> kept;
    UnorderedMap<i64, State> labels;
    Vec<i64> all_labels;
    Vec<State*> breaks, continues;
    Vec<const State*> switches;
    UnorderedSet<const Var*> told;
    bool settled = false, changed = false, any = false;
    int quiet = 0;
    u32 depth = 0;
    int switch_depth = 0;
    Vec<Known> skippable, declared; // locals whose declaration a 'case' may pass by, and the others

    static bool tracked(const Var* v) {
        return v && v->name && !v->global && !v->tls && !v->is_temp && v->ty->is_arith() && !v->ty->vol && !interner().name(v->name).starts_with("__");
    }
    static State dead() {
        State s;
        s.live = false;
        return s;
    }
    void join(State& a, const State& b, SrcLoc branch = {}) const {
        if (!b.live) return;
        if (!a.live) return void(a = b);
        for (Known& x : a.vars) {
            auto y = find(b.vars, x.var, &Known::var);
            const Has other = y == b.vars.end() ? Value : y->has;
            if (x.has == Nothing && other == Nothing) continue;
            if (x.has != Maybe && other != Maybe) x.branch = branch, x.depth = depth;
            else if (x.has != Maybe) x.branch = y->branch, x.depth = y->depth;
            x.has = Maybe;
        }
        for (const Known& y : b.vars)
            if (find(a.vars, y.var, &Known::var) == a.vars.end())
                a.vars.push_back({y.var, Maybe, y.has == Maybe ? y.branch : branch, y.has == Maybe ? y.depth : depth});
    }
    static bool same(const State& a, const State& b) {
        return a.live == b.live && a.vars.size() == b.vars.size() && std::ranges::all_of(a.vars, [&](const Known& x) { return contains(b.vars, x); });
    }
    void arrive(State& at) {
        State was = at;
        join(at, st);
        changed |= !same(was, at);
    }

    void given(const Var* v) {
        erase_if(st.vars, [&](const Known& x) { return x.var == v; });
    }
    void read(const Expr* e) {
        auto x = find(st.vars, e->var, &Known::var);
        if (x == st.vars.end() || !st.live) return;
        const Known k = *x;
        given(e->var);
        if (!settled || quiet || !told.insert(e->var).second) return;
        const String name(interner().name(e->var->name));
        if (k.has == Maybe && k.branch.line && k.depth == depth)
            strict_error(k.branch, SafeC::ReadBeforeSet,
                         "'{}' has no value on one side of this condition, and it is read after it: give it a value where it is declared", name);
        else
            strict_error(e->loc, SafeC::ReadBeforeSet, "'{}' {} read here: give it a value where it is declared", name,
                         k.has == Maybe ? "may have no value when it is" : "has no value when it is");
    }

    void eval(const Expr* e) {
        if (!e) return;
        switch (e->kind) {
            case ExprKind::Var: return read(e);
            case ExprKind::AddrOf:
                if (p.strict_.asm_reads.contains(e->a)) eval(e->a);
                if (e->a->kind == ExprKind::Var) return given(e->a->var);
                break;
            case ExprKind::Cast:
                if (e->ty->kind == TypeKind::Void && e->a->kind == ExprKind::Var) return;
                break;
            case ExprKind::Assign:
                if (e->a->kind != ExprKind::Var) break;
                if (p.strict_.asm_reads.contains(e->a)) eval(e->a);
                eval(e->b);
                return given(e->a->var);
            case ExprKind::LogNot:
            case ExprKind::LogAnd:
            case ExprKind::LogOr:
            case ExprKind::Cond: {
                State no;
                split(e, no);
                return join(st, no);
            }
            case ExprKind::StmtExpr: return stmt(e->body_stmt()), eval(e->a);
            default: break;
        }
        eval(e->a), eval(e->b), eval(e->third());
        for (const Expr* a : e->args()) eval(a);
        if (e->kind == ExprKind::Call && e->fn && never_returns(e->fn)) st.live = false;
    }

    void split(const Expr* e, State& no) {
        switch (e->kind) {
            case ExprKind::LogNot: {
                State yes;
                split(e->a, yes);
                no = std::move(st), st = std::move(yes);
                return;
            }
            case ExprKind::LogAnd:
            case ExprKind::LogOr: {
                State skipped;
                split(e->a, skipped);
                const bool both = e->kind == ExprKind::LogAnd;
                if (!both) swap(st, skipped);
                ++depth, split(e->b, no), --depth;
                return join(both ? no : st, skipped, e->a->loc);
            }
            case ExprKind::Cond: {
                State other, no_b, no_c;
                split(e->a, other);
                ++depth;
                split(e->b, no_b);
                State yes = exchange(st, std::move(other));
                split(e->c, no_c);
                --depth;
                join(st, yes, e->a->loc), join(no_b, no_c, e->a->loc);
                no = std::move(no_b);
                return;
            }
            case ExprKind::Comma: return eval(e->a), split(e->b, no);
            case ExprKind::Cast:
                if (e->ty->is_scalar() && e->a->ty->is_scalar()) return split(e->a, no);
                break;
            case ExprKind::Int:
                no = st;
                (e->ival ? no : st).live = false;
                return;
            case ExprKind::Eq:
            case ExprKind::Ne:
                if (e->b->kind == ExprKind::Int && !e->b->ival && e->a->ty->is_scalar()) {
                    split(e->a, no);
                    if (e->kind == ExprKind::Eq) swap(st, no);
                    return;
                }
                break;
            default: break;
        }
        eval(e);
        no = st;
    }

    void stmt(const Stmt* s) {
        if (!s) return;
        const bool covered = p.strict_in_unsafe(s);
        quiet += covered;
        run(s);
        quiet -= covered;
    }
    void loop(const Stmt* s, const Expr* cond, const Stmt* body, const Expr* step, bool test_first) {
        State out = dead(), again = dead(), no = dead();
        State& head = kept.try_emplace(s, dead()).first->second;
        arrive(head);
        st = head;
        if (test_first && cond) split(cond, no), join(out, no);
        ++depth;
        breaks.push_back(&out), continues.push_back(&again);
        stmt(body);
        breaks.pop_back(), continues.pop_back();
        join(st, again);
        if (!test_first && cond) split(cond, no), join(out, no);
        if (step) eval(step);
        --depth;
        arrive(kept.find(s)->second);
        st = std::move(out);
    }
    void run(const Stmt* s) {
        switch (s->kind) {
            case StmtKind::Block:
                for (const Stmt* x : s->list()) stmt(x);
                return;
            case StmtKind::Expr: return eval(s->expr);
            case StmtKind::Decl:
                if (s->expr) {
                    eval(s->expr);
                    if (s->var) given(s->var);
                } else if (tracked(s->var)) {
                    given(s->var);
                    st.vars.push_back({s->var});
                }
                return;
            case StmtKind::If: {
                stmt(s->init);
                State no;
                split(s->expr, no);
                ++depth;
                stmt(s->body);
                State yes = exchange(st, std::move(no));
                stmt(s->else_stmt());
                --depth;
                return join(st, yes, s->expr->loc);
            }
            case StmtKind::While: return stmt(s->init), loop(s, s->expr, s->body, nullptr, true);
            case StmtKind::DoWhile: return loop(s, s->expr, s->body, nullptr, false);
            case StmtKind::For: return stmt(s->init), loop(s, s->expr, s->body, s->step_expr(), true);
            case StmtKind::Return: return eval(s->expr), void(st.live = false);
            case StmtKind::Break:
                if (!breaks.empty()) join(*breaks.back(), st);
                return void(st.live = false);
            case StmtKind::Continue:
                if (!continues.empty()) join(*continues.back(), st);
                return void(st.live = false);
            case StmtKind::Switch: {
                stmt(s->init), eval(s->expr);
                const State in = st;
                State out = dead();
                st.live = false;
                ++depth;
                breaks.push_back(&out), switches.push_back(&in);
                stmt(s->body);
                breaks.pop_back(), switches.pop_back();
                --depth;
                join(st, out);
                if (std::ranges::none_of(s->list(), [](const Stmt* x) { return x->is_default; })) join(st, in);
                return;
            }
            case StmtKind::Case:
                if (!switches.empty()) join(st, *switches.back());
                return;
            case StmtKind::Goto:
                if (s->expr) {
                    eval(s->expr);
                    for (i64 l : all_labels) arrive(labels.try_emplace(l, dead()).first->second);
                } else {
                    arrive(labels.try_emplace(s->label, dead()).first->second);
                }
                return void(st.live = false);
            case StmtKind::Label: {
                State& at = labels.try_emplace(s->label, dead()).first->second;
                arrive(at);
                st = at;
                return;
            }
            case StmtKind::Try:
                for (const Stmt* x : s->list()) stmt(x);
                return stmt(s->body);
            case StmtKind::Empty: return;
        }
    }

    void look(const Stmt* s) {
        if (!s) return;
        if (s->kind == StmtKind::Label) all_labels.push_back(s->label);
        if (s->kind == StmtKind::Decl && tracked(s->var)) {
            any |= !s->expr;
            (switch_depth ? skippable : declared).push_back({s->var});
        }
        switch_depth += s->kind == StmtKind::Switch;
        look_in(s->expr), look_in(s->step_expr());
        look(s->init), look(s->body), look(s->else_stmt());
        switch_depth -= s->kind == StmtKind::Switch;
        for (const Stmt* x : s->list()) look(x);
    }
    void look_in(const Expr* e) {
        if (!e) return;
        look(e->body_stmt());
        look_in(e->a), look_in(e->b), look_in(e->third());
        for (const Expr* a : e->args()) look_in(a);
    }
    void function(const Stmt* body) {
        look(body);
        // A 'goto' or a 'case' may jump into the scope of a variable past its declaration, so these have no value until it.
        if (!all_labels.empty()) skippable.insert(skippable.end(), declared.begin(), declared.end());
        if (!any && skippable.empty()) return;
        State start;
        start.vars = std::move(skippable);
        // A variable only goes from having a value to not at a kept state, so this ends.
        for (int i = 0; i < 1000; ++i) {
            changed = false;
            st = start, stmt(body);
            if (changed) continue;
            settled = true;
            st = start, stmt(body);
            return;
        }
        strict_error(f->loc, SafeC::NoOwnershipRule, "this function is too complicated to check that its variables have values; split it up");
    }
};

void Parser::strict_init_function(Func* f, Stmt* body) {
    if (!strict_rules || cxx() || strict_unsafe(f) || f->body_errors) return;
    StrictInit{*this, f}.function(body);
}

// ---- The address of a local kept past it

// The local an lvalue is a part of, with no pointer on the way.
static const Var* init_local(const Expr* e) {
    for (;;) {
        while (e->kind == ExprKind::Cast) e = e->a;
        if (e->kind == ExprKind::Member) e = e->a;
        else if (e->kind == ExprKind::Var) return e->var->global || e->var->tls || e->var->ty->kind == TypeKind::Ref ? nullptr : e->var;
        else if (e->kind == ExprKind::Deref) {
            const Expr* a = e->a;
            while (a->kind == ExprKind::Cast || ((a->kind == ExprKind::Add || a->kind == ExprKind::Sub) && a->ty->is_ptr())) a = a->a;
            if (a->kind != ExprKind::AddrOf) return nullptr;
            e = a->a;
        } else {
            return nullptr;
        }
    }
}

// 'l = r': the address of a local goes only to a local. Follows the assignment
// alone, so it is told even where the ownership check does not run.
void Parser::strict_kept_address(const Expr* l, const Expr* r, SrcLoc loc) {
    if (!strict_rules || cxx() || soft_depth || in_runtime() || !fn_ || strict_.unsafe_depth || strict_unsafe(fn_) || diag_line_in_system_header(loc.line)) return;
    while (r->kind == ExprKind::Cast) r = r->a;
    const bool array = r->ty->kind == TypeKind::Array;
    if (!array && (r->kind != ExprKind::AddrOf || !r->ty->is_ptr())) return;
    const Var* v = init_local(array ? r : r->a);
    if (!v || v->is_temp || init_local(l)) return;
    strict_error(loc, SafeC::OutlivesReferent,
                 "this keeps the address of local '{}' where it lasts longer than '{}' does: return the value, or allocate the object",
                 interner().name(v->name), interner().name(v->name));
}

}
