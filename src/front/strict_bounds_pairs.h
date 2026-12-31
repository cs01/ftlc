// MIT License, see LICENSE
// --strict: a pointer and its count are assigned together. This reads the source, not the flow: which assignments stand
// next to each other, and which of them must.

#pragma once
#include "front/strict_bounds_rules.h"

namespace Ftl {

struct Parser::BoundsPairs : Parser::BoundsRules {
    // Assignments with nothing between them, which may replace a pointer and its count together.
    struct Run {
        Vec<const Expr*> parts;
    };
    Vec<Run> runs;
    UnorderedMap<const Expr*, Pair<u32, u32>> run_of; // the run, and the end of the group within it
    // What an assigned place is, as a name in annotations: a field or a variable.
    struct Named {
        const Expr* base = nullptr; // the struct it is in
        const StructDef* sd = nullptr;
        u32 sym = 0;
        const Var* var = nullptr;
    };
    UnorderedMap<const Var*, const Expr*> pinned; // what a temporary holds the address of

    const Expr* unpinned(const Expr* lv) const {
        if (lv->kind == ExprKind::Deref && lv->a->kind == ExprKind::Var)
            if (auto it = pinned.find(lv->a->var); it != pinned.end() && it->second) return it->second;
        return lv;
    }
    Named name_of(const Expr* lv) const {
        Named n;
        lv = unpinned(lv);
        if (lv->kind == ExprKind::Var) return n.var = lv->var, n;
        if (lv->kind != ExprKind::Member || !lv->a->ty->sd) return n;
        for (const Field& x : lv->a->ty->sd->fields)
            if (field_key(x) == field_key(lv) && x.name) return n.base = lv->a, n.sd = lv->a->ty->sd, n.sym = x.name, n;
        return n;
    }
    static void vars_in(const Expr* e, Vec<const Var*>& out) {
        if (!e) return;
        if (e->kind == ExprKind::Var) out.push_back(e->var);
        vars_in(e->a, out), vars_in(e->b, out);
    }
    // Everything that must be assigned with this: names of fields, or variables.
    struct Group {
        Vec<u32> syms;
        Vec<const Var*> vars;
        bool array = false; // the count of the array at the end of its struct
        usize size() const { return syms.size() + vars.size(); }
    };
    Group group(const Named& n) const {
        Group g;
        if (n.sd) {
            g.syms.push_back(n.sym);
            for (usize i = 0; i < g.syms.size(); ++i)
                for (const Field& x : n.sd->fields) {
                    const StrictDecl* d = x.name ? p.strict_ann(n.sd, x) : nullptr;
                    if (!d) continue;
                    Vec<const Var*> in;
                    if (const StrictNote* c = count_note(&d->type))
                        for (const Expr* e : c->exprs) vars_in(e, in);
                    for (const StrictNote* c : d->type.array.notes)
                        for (const Expr* e : c->exprs) {
                            Vec<const Var*> a;
                            vars_in(e, a);
                            for (const Var* v : a) g.array |= p.strict_field_of(v).second == n.sym;
                        }
                    Vec<u32> all;
                    for (const Var* v : in)
                        if (auto [sd, sym] = p.strict_field_of(v); sd) all.push_back(sym);
                    if (all.empty()) continue;
                    all.push_back(x.name);
                    if (!contains(all, g.syms[i])) continue;
                    for (u32 s : all)
                        if (!contains(g.syms, s)) g.syms.push_back(s);
                }
        } else if (n.var && !n.var->global) {
            g.vars.push_back(n.var);
            auto see = [&](usize i, const Var* w) {
                if (!w->ty->is_ptr()) return;
                const StrictDecl* d = p.strict_ann(w);
                const Said s = said_var(w, d ? &d->type : nullptr);
                Vec<const Var*> all;
                const auto names = [&](const Expr* e) {
                    if (e && bare(e)->kind != ExprKind::Deref) vars_in(e, all);
                };
                if (!s.note) names(s.count);
                else for (const Expr* e : s.note->exprs) names(e);
                if (all.empty()) return;
                for (const Var*& v : all)
                    if (const int k = p.strict_param_index(v); k >= 0 && !contains(f->params, v) && usize(k) + f->hidden < f->params.size())
                        v = f->params[usize(k) + f->hidden];
                all.push_back(w);
                if (!contains(all, g.vars[i])) return;
                for (const Var* v : all)
                    if (!contains(g.vars, v)) g.vars.push_back(v);
            };
            for (usize i = 0; i < g.vars.size(); ++i) {
                for (const Var* w : f->params) see(i, w);
                for (const Var* w : f->locals) see(i, w);
            }
        }
        return g;
    }
    bool same_object(const Named& a, const Named& b) const {
        if (a.var || b.var) return a.var && b.var;
        return a.base && b.base && a.sd == b.sd && same(a.base, b.base);
    }

    static bool assigns(const Expr* e) {
        return e->kind == ExprKind::Assign || e->kind == ExprKind::PreInc || e->kind == ExprKind::PostInc;
    }
    void flatten(const Expr* e, Vec<const Expr*>& out, bool& only) {
        if (e->kind == ExprKind::Cast && e->ty->kind == TypeKind::Void && (e->a->kind == ExprKind::Comma || assigns(e->a))) return flatten(e->a, out, only);
        if (e->kind == ExprKind::Comma) return flatten(e->a, out, only), flatten(e->b, out, only);
        if (assigns(e)) {
            if (e->kind == ExprKind::Assign && e->a->kind == ExprKind::Var && e->a->var->is_temp) {
                if (e->b->kind == ExprKind::AddrOf) pinned[e->a->var] = e->b->a;
                find_runs(e->b);
                return;
            }
            out.push_back(e);
            find_runs(e->a);
            if (e->b) find_runs(e->b);
            return;
        }
        only = false;
        find_runs(e);
    }
    void find_runs(const Expr* e) {
        if (!e) return;
        if (const StrictNote* n = p.strict_forge(e); n && n->kind == Ann::Take) return;
        if (assigns(e) || e->kind == ExprKind::Comma) {
            Vec<const Expr*> parts;
            bool only = true;
            flatten(e, parts, only);
            return add_run(std::move(parts));
        }
        if (e->kind == ExprKind::AddrOf) address_taken(e, false);
        if (e->kind == ExprKind::Call)
            for (const Expr* a : e->args())
                if (const Expr* x = bare(a); x->kind == ExprKind::AddrOf) address_taken(x, true, e);
        find_runs(e->a), find_runs(e->b), find_runs(e->third());
        for (const Expr* a : e->args()) find_runs(a);
        find_runs(e->body_stmt());
    }
    UnorderedSet<const Expr*> addresses;
    void address_taken(const Expr* e, bool argument, const Expr* call = nullptr) {
        if (!addresses.insert(e).second || e->a->ty->kind == TypeKind::Array) return;
        const Named n = name_of(e->a);
        const Group g = group(n);
        if (g.size() < 2 && !g.array) return;
        if (argument && call->fn) {
            const StrictDecl* d = p.strict_ann(call->fn);
            if (d && d->type.fn)
                for (const StrictType& t : d->type.fn->params)
                    if (t.levels.size() > 1 && any_of(t.levels[0].notes, [](const StrictNote*) { return true; })) return;
            if (d && d->type.fn)
                for (const StrictType& t : d->type.fn->params)
                    for (const StrictLevel& l : t.levels)
                        for (const StrictNote* c : l.notes)
                            for (const Expr* x : c->exprs)
                                if (bare(x)->kind == ExprKind::Deref) return;
        }
        deferred.push_back({e->loc, SafeC::CountChanged, "'" + text(e->a) + "' and its count or pointer are only right together, so neither can be "
                                                       "changed through an address; use a local and assign both"});
    }
    void find_runs(const Stmt* s) {
        if (!s) return;
        Vec<const Expr*> parts;
        auto close = [&] { add_run(std::move(parts)), parts = {}; };
        for (const Stmt* x : s->list()) {
            if (x->kind == StmtKind::Empty) continue;
            if (x->kind == StmtKind::Expr && x->expr) {
                bool only = true;
                const usize had = parts.size();
                flatten(x->expr, parts, only);
                if (!only && parts.size() == had) close();
                continue;
            }
            close();
            find_runs(x);
        }
        close();
        if (s->kind == StmtKind::Decl) {
            if (s->expr && s->expr->kind == ExprKind::Assign && s->expr->a->kind == ExprKind::Var) find_runs(s->expr->b);
            else find_runs(s->expr);
        } else if (s->kind != StmtKind::Block) {
            find_runs(s->expr);
        }
        find_runs(s->init), find_runs(s->body), find_runs(s->else_stmt()), find_runs(s->step_expr());
    }
    struct Later {
        SrcLoc loc;
        SafeC code;
        String msg;
    };
    Vec<Later> deferred;

    bool reads_member(const Expr* e, u32 sym) const {
        return e && ((e->kind == ExprKind::Member && name_of(e).sym == sym) || reads_member(e->a, sym) || reads_member(e->b, sym) || reads_member(e->third(), sym));
    }
    // Whether the variable the struct is reached from is set between two parts.
    bool rebased(const Vec<const Expr*>& parts, const Expr* base, u32 from, u32 to) const {
        const Var* v = base ? starts_from(base, true) : nullptr;
        for (u32 k = from + 1; v && k < to; ++k)
            if (parts[k]->a->kind == ExprKind::Var && parts[k]->a->var == v) return true;
        return false;
    }
    // A pointer and its count are set by two statements with none between them.
    void between(const Vec<const Expr*>& parts, const Vec<Named>& names) {
        const auto part = [&](u32 i) { return group(names[i]).size() > 1; };
        for (u32 i = 0; i < parts.size(); ++i) {
            const Group g = group(names[i]);
            if (g.size() < 2) continue;
            for (u32 j = i + 1; j < parts.size(); ++j) {
                if (j == i + 1 || names[j].sd != names[i].sd || names[j].sym == names[i].sym) continue;
                if (names[j].sd ? !contains(g.syms, names[j].sym) : names[j].var == names[i].var || !contains(g.vars, names[j].var)) continue;
                for (u32 k = i + 1; k < j; ++k)
                    if (!part(k) && separating.insert(parts[k]).second)
                        deferred.push_back({parts[k]->loc, SafeC::CountChanged,
                                            "this stands between a pointer and its count, which are set together: move it before or "
                                            "after them, or use '_Set'"});
            }
        }
    }
    UnorderedSet<const Expr*> separating;

    // A local that has its pointer's bounds beside it, which a parameter, a field or a '__single' has not.
    bool keeps_bounds(const Expr* e) const {
        e = bare(e);
        if (e->kind != ExprKind::Var || e->var->global || is_param(e->var)) return false;
        const StrictDecl* d = p.strict_ann(e->var);
        const Ptr::Kind k = d && !d->type.levels.empty() ? read(d->type.levels[0], e->ty).kind : Ptr::None;
        return k == Ptr::None || k == Ptr::Wide;
    }
    void add_run(Vec<const Expr*> parts) {
        if (parts.empty()) return;
        const u32 r = u32(runs.size());
        Vec<Named> names;
        for (const Expr* e : parts) names.push_back(name_of(e->a));
        between(parts, names);
        for (u32 i = 0; i < parts.size(); ++i) {
            const Group g = group(names[i]);
            const bool hidden = p.strict_in_unsafe(parts[i]);
            const String what = "'" + text(unpinned(parts[i]->a)) + "'";
            if (g.array) {
                // The count of a trailing array describes memory that already exists.
                const Expr* owner = names[i].base && names[i].base->kind == ExprKind::Deref ? names[i].base->a : nullptr;
                const bool fresh_base = owner && i > 0 && parts[i - 1]->kind == ExprKind::Assign && same(parts[i - 1]->a, owner);
                // At run time Safe C checks that the length only shrinks.
                const bool once = std::ranges::count_if(names, [&](const Named& x) { return same_object(x, names[i]) && x.sym == names[i].sym; }) == 1;
                if (owner && !fresh_base && !proven && once && keeps_bounds(owner) && parts[i]->kind == ExprKind::Assign && !reads_member(parts[i]->b, names[i].sym)) continue;
                if (owner && !fresh_base)
                    deferred.push_back({parts[i]->loc, SafeC::CountChanged,
                                        what + " is the length of the array at the end of its struct, so it can only be set right "
                                        "after the pointer to the struct is"});
                else if (owner && proven && !hidden)
                    deferred.push_back({parts[i]->loc, SafeC::NotProven,
                                        "cannot prove that the array at the end of the struct has as many elements as " + what + " says"});
            }
            if (g.size() < 2) continue;
            if (names[i].base && impure(names[i].base)) {
                deferred.push_back({parts[i]->loc, SafeC::CountChanged, "a pointer and its count are set together, through a plain variable; "
                                                   "read the struct's address into a local first"});
                continue;
            }
            // The members of the group in the statements around this one.
            u32 last = i;
            Vec<u32> syms;
            Vec<const Var*> vars;
            bool twice = false;
            for (u32 k = 0; k < parts.size(); ++k) {
                if (!same_object(names[k], names[i])) continue;
                if (names[k].sd ? !contains(g.syms, names[k].sym) : !contains(g.vars, names[k].var)) continue;
                if (rebased(parts, names[i].base, min(i, k), max(i, k))) continue;
                if (names[k].sd) twice |= contains(syms, names[k].sym), syms.push_back(names[k].sym);
                else twice |= contains(vars, names[k].var), vars.push_back(names[k].var);
                last = max(last, k);
            }
            String missing;
            for (u32 s : g.syms)
                if (!contains(syms, s)) missing = of_name(s);
            for (const Var* v : g.vars)
                if (!contains(vars, v)) missing = of_name(v->name);
            if (!missing.empty())
                deferred.push_back({parts[i]->loc, SafeC::CountChanged,
                                    "a pointer and its count are set together: assign '" + missing + "' next to " + what});
            else if (twice)
                deferred.push_back({parts[i]->loc, SafeC::CountChanged, what + " is assigned twice where a pointer and its count are set together"});
            else
                run_of[parts[i]] = {r, last};
        }
        runs.push_back({std::move(parts)});
    }
    bool grouped(const Expr* e) const { return run_of.contains(e); }
};

}
