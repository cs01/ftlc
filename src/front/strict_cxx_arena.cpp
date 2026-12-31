// MIT License, see LICENSE
// --strict on C++ input: which memory resource a std::pmr container is on.
// The type does not say, so a container on an arena looks like any other. A
// container keeps the resource it was made with, so one walk in the order the
// body is written finds it. A field, an element of a std:: container and a
// parameter taken by value are always on the default resource, which is what
// lets other functions treat them as owners; anything that would break that is refused.

#include "front/parser_impl.h"
#include "front/strict_cxx_facts.h"

namespace Ftl {

//@names-reported (compared)
struct CxxArena {
    Parser& p;
    const Func* fn;
    CxxTypes& ty;

    struct Origin {
        Vec<const Var*> on; // arenas, and references whose container may be on any
        bool unseen = false; // a resource nothing here saw made
        bool moved = false;  // taken from another container
        SrcLoc at{};         // where the container was put on it
        bool plain() const { return on.empty() && !unseen; }
    };
    UnorderedMap<const Var*, Origin> made;
    UnorderedMap<const Var*, SrcLoc> declared;
    UnorderedMap<const Var*, const Var*> slot; // the container a place for a new element is in
    UnorderedMap<const Var*, usize> last; // the last mention of each, destructor calls included
    struct Release {
        const Var* arena;
        usize when;
        Vec<const Var*> on;
    };
    Vec<Release> releases;
    usize step = 0;
    SrcLoc now{};
    const Var* ret = nullptr;
    UnorderedSet<u64> told;

    void report(SrcLoc at, const CxxSays& s) { report(at, s.code, s.text); }
    void report(SrcLoc at, int code, const String& text) {
        if (!cxx_unit.sites.contains(CxxUnit::key(at))) at = now;
        if (!cxx_unit.sites.contains(CxxUnit::key(at)) || cxx_unit.in_unsafe(at) || diag_line_in_system_header(at.line) || !told.insert(CxxUnit::key(at)).second) return;
        cxx_error(at, code, text);
    }
    static const Expr* strip(const Expr* e) {
        while ((e->kind == ExprKind::Cast && e->a) || (e->kind == ExprKind::Comma && e->b)) e = e->kind == ExprKind::Cast ? e->a : e->b;
        return e;
    }
    bool resource(const Type* t) {
        if (t->kind == TypeKind::Ref) t = CxxTypes::bare(t->base);
        return ty.is(CxxTypes::pointee(t), CxxIs::Resource);
    }
    bool allocator(const Type* t) { return ty.is(CxxTypes::pointee(t), CxxIs::Allocator); }
    bool container(const Type* t) { return ty.on_resource(t); }
    static void add(Origin& to, const Origin& o) {
        for (const Var* v : o.on)
            if (!std::ranges::contains(to.on, v)) to.on.push_back(v);
        to.unseen |= o.unseen;
        if (!o.plain() && !to.at.line) to.at = o.at;
    }
    bool bound(const Var* v) const {
        const CxxFnFacts* f = cxx_unit.fn(fn->loc);
        for (usize i = fn->hidden; f && i < fn->params.size(); ++i)
            if (fn->params[i] == v) return f->bound >> min(i - fn->hidden + 1, usize(63)) & 1;
        return false;
    }
    bool param(const Var* v) const { return std::ranges::contains(fn->params, v); }
    SrcLoc param_loc(const Var* v) const { return ty.param_loc(fn, cxx_unit.fn(fn->loc), usize(std::ranges::find(fn->params, v) - fn->params.begin()) - usize(fn->hidden)); }
    Origin of(const Expr* e) {
        e = strip(e);
        Origin o;
        switch (e->kind) {
            case ExprKind::Var: {
                const Var* v = var_of(e->var);
                if (auto it = made.find(v); it != made.end() && !(resource(v->ty) && v->ty->kind == TypeKind::Struct)) return it->second;
                const bool refers = v->ty->kind == TypeKind::Ptr || (v->ty->kind == TypeKind::Ref && !v->ty->copy_in);
                if (resource(v->ty)) {
                    if (v->ty->kind == TypeKind::Struct || param(v)) o.on.push_back(v);
                    o.unseen = v->ty->kind != TypeKind::Struct && !(param(v) && bound(v));
                } else if (refers && param(v)) o.on.push_back(v);
                return o;
            }
            case ExprKind::Cond: add(o, of(e->b)), add(o, of(e->third())); return o;
            case ExprKind::Member: {
                const CxxClass* k = ty.cls(e->a->ty);
                return k && !k->std && !k->closure ? o : of(e->a);
            }
            case ExprKind::Deref:
            case ExprKind::AddrOf:
            case ExprKind::Add: return of(e->a);
            case ExprKind::Assign: return of(e->b);
            case ExprKind::Call: {
                if (!e->fn) return o.unseen = resource(e->ty), o;
                const CxxCallee& c = ty.callee(e->fn, e);
                if (c.does(CxxAct::DefaultResource)) return o;
                if (resource(e->ty)) return o.unseen = true, o;
                if (e->ty->kind != TypeKind::Ref && e->ty->kind != TypeKind::Ptr) return o;
                for (const Expr* a : e->args()) add(o, of(a));
                return o;
            }
            default: return o;
        }
    }
    // A temporary may be another name for what it initializes, such as the result.
    static const Var* var_of(const Var* v) {
        while (v->alias) v = v->alias;
        return v;
    }
    static const Var* whole(const Expr* e) {
        e = strip(e);
        if (e->kind == ExprKind::AddrOf) e = strip(e->a);
        return e->kind == ExprKind::Var ? var_of(e->var) : nullptr;
    }
    static const Var* root(const Expr* e) {
        for (e = strip(e); e; e = strip(e->a))
            if (e->kind == ExprKind::Var) return e->var;
            else if (!e->a) return nullptr;
        return nullptr;
    }
    static bool taken(const Type* t) { return t->copy_in || (t->kind == TypeKind::Ref && t->rref) || t->kind == TypeKind::Struct; }

    static constexpr CxxSays held_text = {26, "this holds a container that is on an arena, and nothing says so: use the std::pmr container, which gives its elements its own memory resource, or put copies in"};
    static constexpr CxxSays member_text = {214, "a std::pmr member is taken to be on the default memory resource, and this one may be on an arena: copy the elements into it"};
    void held(const Var* into) {
        const auto at = declared.find(into);
        report(at != declared.end() && !into->is_temp ? at->second : now, held_text);
    }
    bool in_aggregate(const Expr* e) {
        for (e = strip(e); e; e = e->a ? strip(e->a) : nullptr)
            if (e->kind == ExprKind::Member)
                if (const CxxClass* k = ty.cls(e->a->ty); k && (!k->std || k->is(CxxIs::Array))) return true;
        return false;
    }
    void returned(const Origin& o) {
        if (!container(ret->ty)) return;
        for (const Var* v : o.on)
            if (resource(v->ty) && param(v)) {
                if (!bound(v)) report(param_loc(v), 215, "callers do not know that the result is on this memory resource: annotate the parameter [[clang::lifetimebound]]");
            } else report(o.at, 215, resource(v->ty) ? "this container is returned, and its memory is in an arena that is destroyed when the function returns: return a copy" : "the container this is taken from may be on its caller's arena: return a copy");
    }
    // A container is built at dest.
    void built(const Expr* dest, Origin o, SrcLoc loc) {
        if (!o.plain() && !o.at.line) o.at = declared.contains(whole(dest)) ? now : loc;
        if (o.unseen) report(loc, 211, "nothing shows how long this memory resource lives: use std::pmr::get_default_resource(), an arena declared in this function, or a parameter marked [[clang::lifetimebound]]");
        o.unseen = false;
        const Var* d = whole(dest);
        if (d && d == ret) return returned(o);
        if (const auto it = slot.find(d ? d : root(dest)); it != slot.end() && it->second) {
            if (container(it->second->ty)) {
                if (!made.contains(it->second)) made[it->second] = std::move(o);
            } else if (!o.on.empty()) held(it->second);
            return;
        }
        if (d) made[d] = std::move(o);
        // A container of the library made of another one.
        else if (const Var* r = root(dest); r && container(r->ty) && !in_aggregate(dest)) add(made[r], o);
        else if (!o.on.empty()) {
            report(loc, member_text);
        }
    }
    // A variable, or what a reference parameter names.
    static bool whole_object(const Expr* e) {
        for (e = strip(e); e->kind == ExprKind::AddrOf || e->kind == ExprKind::Deref;) e = strip(e->a);
        return e->kind == ExprKind::Var && !e->var->is_temp;
    }
    void call(const Expr* e) {
        const Func* f = e->fn;
        const CxxCallee& c = ty.callee(f, e);
        const usize self = usize(max(c.sret, 0)), n = min(e->args().size(), f->ty->params.size()), first = self + c.method;
        if (c.dtor || !n) return;
        const Type* own = c.method && f->cls ? f->cls : nullptr;
        const bool on = own && container(own);
        if (c.ctor && own && (on || allocator(own) || resource(own))) {
            Origin o;
            for (usize i = first; i < n; ++i) {
                const Type* pt = f->ty->params[i];
                if (resource(pt) || allocator(pt) || (container(pt) && pt->kind == TypeKind::Ref && pt->rref)) add(o, of(e->args()[i]));
                if (container(pt) && pt->kind == TypeKind::Ref && pt->rref) o.moved = true;
            }
            return built(e->args()[self], o, e->loc);
        }
        if (c.does(CxxAct::Swaps, CxxAct::Splices)) {
            const usize y = self + 1;
            if (y < n && (on || container(f->ty->params[self]))) {
                const Origin a = of(e->args()[self]), b = of(e->args()[y]);
                const bool same = !a.unseen && !b.unseen && !(a.moved && !a.plain()) && !(b.moved && !b.plain()) && a.on.size() == b.on.size() && a.on.size() <= 1 && std::ranges::equal(a.on, b.on);
                if (!same) report(e->loc, 212, "these containers may be on different memory resources, and each would then free memory of the other: copy the elements across");
                return;
            }
        }
        if (own && resource(own) && c.does(CxxAct::Releases)) {
            for (const Var* v : of(e->args()[self]).on) {
                Release r{v, step, {}};
                for (auto& [w, o] : made)
                    if (reaches(o, v)) r.on.push_back(w);
                releases.push_back(std::move(r));
            }
        }
        for (usize i = first; i < n; ++i) {
            const Type* pt = f->ty->params[i];
            if (resource(pt) && c.std && !(own && resource(own)) && !of(e->args()[i]).plain())
                report(e->loc, 32, "this makes an object on an arena out of sight: declare the container here, from the arena");
            if (!container(pt) || !taken(pt)) continue;
            // A container on a resource gives its elements the same one, and assignment keeps the target's.
            if (on && !c.op_assign) continue;
            const Origin o = of(e->args()[i]);
            if (o.on.empty() || (on && whole_object(e->args()[self]))) continue;
            const Var* into = own && c.std ? root(e->args()[self]) : nullptr;
            const auto at = declared.find(into);
            report(at != declared.end() && !into->is_temp ? at->second : e->loc, into ? held_text : CxxSays{214, "a std::pmr parameter taken by value is on the default memory resource, and this one may be on an arena: pass a copy"});
        }
        if (c.sret) {
            Origin o;
            const bool result = container(f->ty->params[0]);
            for (usize i = self; i < n; ++i) {
                const Type* pt = f->ty->params[i];
                const bool gives = c.facts && i >= first && c.facts->bound >> min(i - first + 1, usize(63)) & 1;
                if (!result ? c.std : resource(pt) ? !c.std : container(pt) && ((pt->kind == TypeKind::Ref && pt->rref) || gives || c.std)) add(o, of(e->args()[i]));
            }
            if (!o.plain()) built(e->args()[0], o, e->loc);
        }
    }
    bool reaches(const Origin& o, const Var* arena, int depth = 0) {
        return std::ranges::any_of(o.on, [&](const Var* v) {
            if (v == arena) return true;
            auto it = made.find(v);
            return depth < 8 && it != made.end() && resource(v->ty) && reaches(it->second, arena, depth + 1);
        });
    }
    void expr(const Expr* e) {
        if (!e) return;
        ++step;
        if (e->kind == ExprKind::Var) last[e->var] = step;
        expr(e->a), expr(e->b), expr(e->third());
        for (const Expr* a : e->args()) expr(a);
        if (e->kind == ExprKind::StmtExpr) stmt(e->body_stmt());
        if (e->kind == ExprKind::Call && e->fn) call(e);
        // An aggregate's member is built in place: its address is taken, then what goes there.
        if (e->kind == ExprKind::Comma && e->a->kind == ExprKind::Assign && in_aggregate(e->a->b) && container(e->b->ty) && !of(e->b).on.empty())
            report(now, member_text);
        if (e->kind == ExprKind::Assign && !e->a->ty->is_arith()) {
            const Expr* a = strip(e->a);
            if (const Expr* b = strip(e->b); a->kind == ExprKind::Var && a->var->is_temp && a->var->ty->kind == TypeKind::Ptr) {
                const Var* r = b->kind == ExprKind::Call ? (b->args().empty() ? nullptr : root(b->args()[0])) : root(b);
                if (auto it = slot.find(r); it != slot.end()) r = it->second;
                slot[a->var] = r;
            }
            // An element is made aside, then put in the place the library gives for it.
            if (a->kind == ExprKind::Deref && container(e->a->ty) && !of(e->b).on.empty())
                if (auto it = slot.find(root(a)); it != slot.end() && it->second && !container(it->second->ty)) held(it->second);
            if (a->kind == ExprKind::Var && (a->var->is_temp || declared.contains(a->var))) {
                if (Origin o = of(e->b); !o.plain()) made[a->var] = std::move(o);
            }
        }
    }
    void stmt(const Stmt* s) {
        if (!s) return;
        const SrcLoc outer = now;
        if (s->loc.line) now = s->loc;
        if (s->kind == StmtKind::Decl && s->var) declared[s->var] = now;
        if (s->kind == StmtKind::Decl && s->var && s->var->loc.line && !s->var->is_temp) {
            const Type* t = s->var->ty;
            if (allocator(t)) report(s->var->loc, 28, "nothing follows an allocator kept on its own: give the container the memory resource");
            else if (resource(t) && t->kind == TypeKind::Ptr) report(s->var->loc, 211, "nothing follows a pointer to a memory resource: pass the arena itself where the container is declared");
        }
        stmt(s->init), expr(s->expr);
        // 'return V(&arena)' builds the result in place, as a value nothing in the tree uses.
        if (s->kind == StmtKind::Expr && ret && s->expr && s->expr->kind == ExprKind::Cast && s->expr->ty->kind == TypeKind::Void)
            if (const Expr* x = strip(s->expr); x->kind == ExprKind::Var && x->var->is_temp && CxxTypes::bare(x->ty) == CxxTypes::pointee(ret->ty)) returned(of(x));
        if (s->kind == StmtKind::Decl && s->var && s->expr && !s->var->ty->is_arith() && !made.contains(s->var))
            if (Origin o = of(s->expr); !o.plain()) made[s->var] = std::move(o);
        stmt(s->body), stmt(s->else_stmt()), expr(s->step_expr());
        for (const Stmt* x : s->list()) stmt(x);
        now = outer;
    }
    void run(const Stmt* body) {
        for (const Var* v : fn->params)
            if (v && v->name && interner().name(v->name) == "__ret") ret = v;
        stmt(body);
        for (const Release& r : releases)
            for (const Var* w : r.on)
                if (w != r.arena && last[w] > r.when) report(made[w].at, 4, "the arena this is on is released while the container is still there, and its destructor reads that memory: end the container's scope first");
    }
};
//@end

}
