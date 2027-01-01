// MIT License, see LICENSE
// --strict on C++ input: rules on a class as a whole (its fields, its bases,
// and the classes that guard themselves with a mutex).

#include "front/parser_impl.h"
#include "front/strict_cxx_facts.h"

namespace Ftl {

// What the walks share that read a class, or a body once in the order it is written.
struct CxxWritten {
    bool by_line; // one error a line, or one a place
    SrcLoc now{};
    UnorderedSet<u64> told{};
    // The first error at a place. 'covered' says that __unsafe holds there and does not matter.
    void report(SrcLoc at, int code, const String& text, bool covered = false) {
        if (!cxx_unit.sites.contains(CxxUnit::key(at)) && !covered) at = now; // code the front end made has no place of its own
        if (!cxx_unit.sites.contains(CxxUnit::key(at)) || (!covered && cxx_unit.in_unsafe(at)) || diag_line_in_system_header(at.line) || !told.insert(by_line ? at.line : CxxUnit::key(at)).second) return;
        cxx_error(at, code, text);
    }
    void report(SrcLoc at, const CxxSays& s) { report(at, s.code, s.text); }
    static const Expr* strip(const Expr* e) {
        while ((e->kind == ExprKind::Cast && e->a) || (e->kind == ExprKind::Comma && e->b)) e = e->kind == ExprKind::Cast ? e->a : e->b;
        return e;
    }
    static const Expr* object(const Expr* e) { return e = strip(e), e->kind == ExprKind::AddrOf ? strip(e->a) : e; }
};

struct CxxClassRules : CxxWritten {
    Parser& p;
    CxxTypes& ty;

    // The class's own members, not those of a class or function inside it.
    template <typename F> void each_token(const StructDef* sd, const F& f) {
        const auto& t = p.toks_;
        usize i = sd->body_begin;
        if (t[i - 1].kind != Tok::LBrace) {
            while (i < sd->body_end && t[i].kind != Tok::LBrace) ++i;
            ++i;
        }
        for (; i < sd->body_end; ++i) {
            if (t[i].kind == Tok::LBrace || t[i].kind == Tok::LParen || t[i].kind == Tok::LBrack) {
                i = p.closer(i);
                continue;
            }
            f(i);
        }
    }
    SrcLoc field_at(const StructDef* sd, u32 name) {
        SrcLoc r = p.toks_[sd->def_pos].loc();
        bool found = false, value = false;
        each_token(sd, [&](usize i) {
            const auto& t = p.toks_;
            if (t[i].kind == Tok::Semi || t[i].kind == Tok::Comma) value = false;
            if (t[i].kind == Tok::Assign) value = true;
            if (found || value || t[i].kind != Tok::Ident || t[i].sym != name || t[i - 1].kind == Tok::ColonColon) return;
            switch (t[i + 1].kind) {
                case Tok::Semi: case Tok::Comma: case Tok::Assign: case Tok::LBrace: case Tok::LBrack: case Tok::Colon: r = t[i].loc(), found = true; break;
                // What an attribute written after the name became.
                default: if (cxx_unit.names.contains(CxxUnit::key(t[i].loc())) && t[i + 1].kind != Tok::LParen && t[i + 1].kind != Tok::ColonColon && t[i + 1].kind != Tok::Lt && t[i + 1].kind != Tok::Ident) r = t[i].loc(), found = true;
            }
        });
        return r;
    }
    static bool raw_pointer(const Type* t) { return t->kind == TypeKind::Ptr && t->base->kind != TypeKind::Func; }
    // A view or iterator, held by value.
    bool view(const Type* t) {
        const CxxClass* k = t->kind == TypeKind::Ref ? nullptr : ty.cls(t);
        return k && !k->closure && k->borrows && (k->view || (!k->std && ty.view_class(CxxTypes::bare(t)->sd)));
    }
    void fields(const StructDef* sd, const CxxClass& k, bool viewing) {
        const String cls = "'" + String(interner().name(sd->name)) + "'";
        if (k.facts && k.facts->owner && !k.unsafe && !sd->polymorphic && sd->nonpub.empty() && std::ranges::none_of(sd->methods, [](const Func* m) { return m->is_ctor && !m->implicit; }))
            report(ty.p.toks_[sd->def_pos].loc(), 192, "braces could set what the owner class " + cls + " holds from outside it: give it a constructor");
        for (const Field& x : sd->fields) {
            if (!x.name) continue;
            const SrcLoc at = field_at(sd, x.name);
            if (interner().name(x.name).starts_with("__")) {
                if (ty.token_of(x.name, at)) report(at, CxxTypes::says_reserved);
                continue;
            }
            const String n = "'" + String(interner().name(x.name)) + "'";
            const Type* t = CxxTypes::bare(x.ty);
            const bool borrows = ty.borrows(t);
            // An __unsafe class may have fields a checked one may not.
            if (k.unsafe && (borrows || !ty.unlisted(t).empty())) continue;
            if (!x.init && !x.init_pos && ty.starts_unset(t) && !(x.in_union && k.facts && k.facts->owner))
                report(at, 16, "field " + n + " has no value until something sets it: give it one here, as in 'int n = 0;'");
            if (k.unsafe) continue;
            if (ty.holds_pmr(t)) report(at, 214, "nothing says which memory resource the containers inside " + n + " are on: use a std::pmr container for it too");
            if (const String bad = ty.unlisted(t); !bad.empty()) report(at, 28, "'" + bad + "' is not on the list of library classes known to be safe: use another class");
            if (ty.compares_writing(t)) report(at, 20, "the library may give this function one element as both arguments, and it can write through one of them: take const references");
            if (viewing) {
                if (t->kind == TypeKind::Ref && ty.borrows(t->base)) report(at, 189, "this refers to a view, which may be a temporary: hold the view itself");
                else if (t->kind == TypeKind::Array) report(at, 19, "a class that holds a view holds views and plain values only: move this array into a class of its own");
                else if (t->is_struct() && !view(t)) report(at, 19, "a class that holds a view holds views and plain values only, because a copy of it would still point into the old one: move " + n + " into a class of its own");
                continue;
            }
            if ((borrows || ty.hides_function(t)) && !(k.owner && raw_pointer(t)) && !(k.facts && k.facts->field_lifetime.contains(x.name)))
                report(at, 14, "nothing follows what " + n + " points to once it is stored in an object: hold the value, a reference or view of its own, or an index");
        }
    }
    void view_members(const StructDef* sd) {
        auto plain = [&](SrcLoc at, StringView what) { report(at, 19, "a class that holds a view is copied and dropped without its code being followed, and this has " + String(what) + ": leave it to the compiler"); };
        for (const Func* m : sd->methods) {
            if (m->implicit || m->defaulted) continue;
            const Type* last = m->ty->params.size() == usize(m->hidden) + 1 ? m->ty->params.back() : nullptr;
            if (m->method == S_dtor) plain(m->loc, "a destructor");
            else if (m->is_ctor && last && last->kind == TypeKind::Ref && !last->copy_in && CxxTypes::pointee(last)->is_struct() && CxxTypes::pointee(last)->sd == sd) plain(m->loc, "a copy or move constructor");
            else if (cxx_operator(interner().name(m->method)) == CxxOp::Assign) plain(m->loc, "an assignment operator");
            else if (m->is_virtual) plain(m->loc, "a virtual method");
        }
        if (!sd->bases.empty()) plain(p.toks_[sd->def_pos].loc(), "a base class");
    }
    // Two objects would free what a class frees through a raw pointer, had the compiler written the copy.
    void copies(const StructDef* sd, const CxxClass& k) {
        const bool frees = sd->dtor && !sd->dtor->implicit && !sd->dtor->defaulted, owner = k.facts && k.facts->owner;
        if (!(owner && frees) && !((owner || frees) && std::ranges::any_of(sd->fields, [](const Field& x) { return raw_pointer(x.ty); }))) return;
        // Out of the class, as a function of a class template is too, '= default' leaves nothing behind but its tokens.
        int declared = 0;
        bool written = false;
        for (const Func* m : sd->methods)
            if ((m->is_ctor || cxx_operator(interner().name(m->method)) == CxxOp::Assign) && !m->implicit && m->ty->params.size() == usize(m->hidden) + 1 && m->ty->params.back()->kind == TypeKind::Ref && CxxTypes::pointee(m->ty->params.back())->sd == sd)
                ++declared, written |= m->defaulted;
        if ((owner && written) || (declared < 4 && !sd->deleted_members && !(sd->sm.declared && sd->sm.deleted)))
            report(p.toks_[sd->def_pos].loc(), owner ? 193 : 15, "a copy the compiler writes would copy the raw pointer, and both destructors would free it: declare the copy and move constructors and assignments, or '= delete' them");
    }
    static bool has_field(const StructDef* sd, u32 name) { return std::ranges::contains(sd->fields, name, &Field::name); }
    // What a member's initializer, at tokens b to e, uses of the object: the members are built in the order they are declared.
    // The fields from 'own' on and the bases from 'base' on are not built.
    void unbuilt(const StructDef* sd, usize own, usize base, usize b, usize e, const UnorderedSet<u32>& hidden) {
        const auto& t = p.toks_;
        for (usize k = b; k < e; ++k) {
            if (t[k].kind != Tok::Ident) continue;
            if (t[k].sym == S_this) return report(t[k].loc(), 156, "'this' is used in a member initializer, where the object is not built yet: name the member, or use a parameter");
            if (hidden.contains(t[k].sym) || t[k - 1].kind == Tok::Dot || t[k - 1].kind == Tok::Arrow || t[k - 1].kind == Tok::ColonColon || t[k + 1].kind == Tok::ColonColon) continue;
            for (usize b = base; b < sd->bases.size(); ++b)
                if (const Type* of = sd->bases[b].ty; of && of->sd && cxx_has(of->sd, [&](const StructDef* in) { return has_field(in, t[k].sym); }))
                    return report(t[k].loc(), 156, "'" + String(interner().name(t[k].sym)) + "' is built after this, so it holds nothing yet: use a parameter");
            if (t[k + 1].kind == Tok::LParen && cxx_has(sd, [&](const StructDef* in) { return std::ranges::any_of(in->methods, [&](const Func* m) { return m->method == t[k].sym && !m->is_static && !m->is_ctor; }); })) return report(t[k].loc(), 155, "the members after this one are not built yet, and this method could read them: call it in the constructor's body");
            for (usize i = own; i < sd->fields.size(); ++i)
                if (sd->fields[i].name == t[k].sym) return report(t[k].loc(), 156, "'" + String(interner().name(t[k].sym)) + "' is built after this, so it holds nothing yet: use a parameter, or declare it first");
        }
    }
    // A constructor's initializers are not kept in the tree by name, so they are read as written.
    void constructors(const StructDef* sd) {
        const auto& t = p.toks_;
        for (const Func* m : sd->methods) {
            if (!m->is_ctor || m->implicit || m->defaulted) continue;
            usize i = cxx_token(t, p.user_start_, m->loc);
            // The place is the name, or what follows the parameters.
            while (i && i < t.size() && t[i].kind != Tok::LParen && t[i].kind != Tok::Semi && t[i].kind != Tok::Colon && t[i].kind != Tok::LBrace) i += t[i].kind == Tok::ColonColon ? 2 : 1;
            if (!i || i >= t.size() || t[i].kind == Tok::Semi) continue;
            if (t[i].kind == Tok::LParen) i = p.closer(i) + 1;
            while (i < t.size() && t[i].kind != Tok::Colon && t[i].kind != Tok::LBrace && t[i].kind != Tok::Semi && t[i].kind != Tok::Assign) i = t[i].kind == Tok::LParen ? p.closer(i) + 1 : i + 1;
            if (i >= t.size() || t[i].kind == Tok::Semi || t[i].kind == Tok::Assign) continue;
            UnorderedSet<u32> set;
            if (t[i].kind == Tok::Colon)
                for (++i; i < t.size();) {
                    u32 last = 0;
                    int angles = 0;
                    for (; i < t.size() && (angles > 0 || (t[i].kind != Tok::LParen && t[i].kind != Tok::LBrace)); ++i) {
                        if (t[i].kind == Tok::Lt) ++angles;
                        else if (t[i].kind == Tok::Gt) --angles;
                        else if (t[i].kind == Tok::Shr) angles -= 2;
                        else if (t[i].kind == Tok::Ident && !angles) last = t[i].sym;
                    }
                    if (i >= t.size()) break;
                    set.insert(last);
                    usize own = usize(std::ranges::find(sd->fields, last, &Field::name) - sd->fields.begin());
                    usize base = 0;
                    if (own < sd->fields.size()) base = sd->bases.size();
                    else if (own = 0; last != sd->name)
                        while (base < sd->bases.size() && !(sd->bases[base].ty && sd->bases[base].ty->sd && sd->bases[base].ty->sd->name == last)) ++base;
                    UnorderedSet<u32> params;
                    for (const Var* v : m->params)
                        if (v) params.insert(v->name);
                    unbuilt(sd, own, base, i + 1, p.closer(i), params);
                    i = p.closer(i) + 1;
                    while (i < t.size() && t[i].kind == Tok::Ellipsis) ++i;
                    if (i >= t.size() || t[i].kind != Tok::Comma) break;
                    ++i;
                }
            if (set.contains(sd->name)) { // another constructor does the work
                if (const CxxClass& k = ty.cls(sd); k.facts && !k.facts->lifetimes.empty()) report(m->loc, 8, "what this constructor's parameters are to the class's lifetimes is not followed into another constructor: set the fields here");
                continue;
            }
            for (const Field& x : sd->fields)
                if (x.name && CxxTypes::bare(x.ty)->is_scalar() && !x.init && !x.init_pos && !set.contains(x.name) && !cxx_unit.in_unsafe(field_at(sd, x.name))) {
                    report(m->loc, 16, "this constructor leaves '" + String(interner().name(x.name)) + "' unset: give the field a default, or set it in the initializer list");
                    break;
                }
        }
    }
    void guarded(const StructDef* sd) {
        const SrcLoc me = p.toks_[sd->def_pos].loc();
        int mutexes = 0;
        for (const Field& x : sd->fields) {
            mutexes += ty.mutex(x.ty);
            const auto hidden = std::ranges::find_if(sd->nonpub, [&](auto& n) { return n.first == x.name; });
            if (hidden == sd->nonpub.end() || hidden->second != 2) report(field_at(sd, x.name), 208, "'" + String(interner().name(x.name)) + "' is guarded by this class's mutex, and code outside could reach it without the lock: make it private");
        }
        if (mutexes > 1) report(me, 183, "two mutexes in one class can be locked in either order, and then neither thread goes on: use one, or split the class");
        if (!sd->bases.empty()) report(me, 207, "a base class could reach what the mutex guards without the lock: hold it as a member");
        bool friends = false, nested = false;
        SrcLoc inner = me;
        each_token(sd, [&](usize i) {
            const auto& t = p.toks_;
            friends |= t[i].kind == Tok::Ident && interner().name(t[i].sym) == "friend";
            if ((t[i].kind == Tok::KwStruct || t[i].kind == Tok::KwClass) && t[i + 1].kind == Tok::Ident && (t[i + 2].kind == Tok::LBrace || t[i + 2].kind == Tok::Colon || t[i + 2].kind == Tok::Semi)) nested = true, inner = t[i + 1].loc();
        });
        if (friends) report(me, 206, "a friend could reach what the mutex guards without the lock: use a method");
        if (nested) report(inner, 184, "a class inside this one could reach what the mutex guards without the lock: declare it outside");
        for (const Func* m : sd->methods)
            if (!m->implicit && !m->defaulted && m->is_static) report(m->loc, 209, "a static method could reach what the mutex guards of any object without its lock: make it a function outside the class");
    }
    // Whether a compiler can build a global of this type at compile time from what is written after its name, at p.toks_[at].
    static bool ready_made(const Parser& p, CxxTypes& ty, const Type* t, usize at, const UnorderedSet<const Var*>& built) {
        bool any = false;
        for (++at; p.toks_[at].kind != Tok::Semi; ++at)
            switch (p.toks_[at].kind) {
                case Tok::Assign: case Tok::LBrack: case Tok::RBrack: case Tok::LBrace: case Tok::RBrace: case Tok::LParen: case Tok::RParen: case Tok::Comma: case Tok::Minus: break;
                case Tok::StrLit:
                    // What fits inside the string object itself.
                    if (p.lx_.strings[p.toks_[at].str].size() > 22) return false;
                    any = true;
                    break;
                case Tok::IntLit: case Tok::FloatLit: case Tok::CharLit: case Tok::KwNullptr: any = true; break;
                case Tok::Ident:
                    any = true;
                    if (interner().name(p.toks_[at].sym) == "nullptr" || interner().name(p.toks_[at].sym) == "true" || interner().name(p.toks_[at].sym) == "false") break;
                    if (std::ranges::none_of(p.prog_.globals, [&](const Var* v) { return v && v->name == p.toks_[at].sym && v->ty->kind != TypeKind::Ref && !built.contains(v) && (v->is_const || (v->cv & Var::obj_const) || CxxTypes::is_const(v->ty) || (v->ty->kind == TypeKind::Array && CxxTypes::is_const(v->ty->base))); })) return false;
                    break;
                default: return false;
            }
        std::function<bool(const Type*, int)> fits = [&](const Type* x, int depth) {
            x = CxxTypes::bare(x);
            while (x->kind == TypeKind::Array) x = CxxTypes::bare(x->base);
            const CxxClass* k = ty.cls(x);
            if (!k) return x->is_scalar();
            if (depth > 6) return false;
            if (k->is(CxxIs::Array)) return fits(CxxTypes::element_of(x), depth + 1);
            if (k->std) return !any || k->is(CxxIs::Text);
            return std::ranges::none_of(x->sd->methods, [](const Func* m) { return m->is_ctor && !m->implicit && !m->defaulted; }) && std::ranges::all_of(x->sd->fields, [&](const Field& f) { return fits(f.ty, depth + 1); });
        };
        return fits(t, 0);
    }
    // A call through the base goes by what the base's method says its result borrows.
    void overrides(const Func* m, const Type* base, int depth) {
        if (!base || !base->sd || depth > 16) return;
        static const CxxFnFacts none;
        for (const Func* v : base->sd->methods) {
            if (!v->is_virtual || !Parser::overrides(const_cast<Func*>(m), const_cast<Func*>(v))) continue;
            const CxxFnFacts *a = cxx_unit.fn(m->loc), *b = cxx_unit.fn(v->loc);
            for (usize i = 0; i <= m->ty->params.size() - m->hidden; ++i)
                if ((a ? a : &none)->borrows_from(i) != (b ? b : &none)->borrows_from(i))
                    return report(m->loc, 163, "a call through the base class goes by its [[clang::lifetimebound]], and this method's differ: annotate the same parameters");
            for (usize i = m->hidden; i < min(m->ty->params.size(), v->ty->params.size()); ++i) {
                const Type* t = m->ty->params[i];
                const bool takes = CxxTypes::takes_empty(m, i), given = CxxTypes::takes_empty(v, i);
                // One that the method may write to is also what the caller has afterwards.
                if (given != takes && (given || (t->kind == TypeKind::Ref && !t->copy_in && !t->rref && !CxxTypes::is_const(t->base))))
                    return report(m->loc, 216, "a call through the base class goes by its _Nullable, and this method's differs: declare the same parameters _Nullable");
            }
        }
        for (const BaseSpec& b : base->sd->bases) overrides(m, b.ty, depth + 1);
    }
    // A constructor or destructor runs while the object is only of its own class, so a virtual call goes to that class's own
    // method, and there is none for a pure one. The calls are followed through the methods it calls on the same object.
    void unfinished(const StructDef* sd) {
        for (const Func* m : sd->methods) {
            if ((!m->is_ctor && m->method != S_dtor) || !m->body || !m->cls) continue;
            Vec<Func*> pure;
            p.collect_unoverridden_pures(m->cls, pure, 0);
            if (pure.empty()) return;
            Vec<const Func*> seen{m};
            for (usize i = 0; i < seen.size(); ++i) {
                const Func* f = seen[i];
                const Var* self = f->hidden ? f->params[usize(f->hidden) - 1] : nullptr;
                bool told = false;
                cxx_each(f->body, [&](const Expr* e) {
                    if (told || e->kind != ExprKind::Call || !e->fn || !e->fn->cls || e->fn->is_static) return;
                    const usize at = usize(max(ty.callee(e->fn).sret, 0));
                    const Expr* o = at < e->args().size() ? bare_expr(e->args()[at]) : nullptr;
                    if (!o || o->kind != ExprKind::Var || o->var != self) return;
                    const Func* const virt = e->fn->dispatch_of();
                    const Func* to = virt ? virt : e->fn;
                    if (virt && std::ranges::any_of(pure, [&](Func* x) { return x == to || Parser::overrides(const_cast<Func*>(to), x); })) {
                        told = true;
                        report(e->loc, 155, "'" + String(interner().name(to->method)) + "' is pure virtual, and this runs while " + (m->is_ctor ? "the constructor" : "the destructor") + " of '"
                            + String(interner().name(sd->name)) + "' does, when there is no method to call: call it after the object is made, or pass in what it computes");
                    } else if (to->body && !std::ranges::contains(seen, to)) seen.push_back(to);
                });
            }
        }
    }
    void check(const StructDef* sd) {
        const CxxClass& k = ty.cls(sd);
        const SrcLoc at = p.toks_[sd->def_pos].loc();
        if (k.std || sd->is_closure || sd->is_union || !sd->def_pos || sd->def_pos < p.user_start_ || diag_line_in_system_header(at.line) || cxx_unit.in_unsafe(at)) return;
        const bool viewing = !k.unsafe && ty.view_class(sd);
        fields(sd, k, viewing);
        constructors(sd);
        copies(sd, k);
        if (sd->polymorphic) unfinished(sd);
        for (usize i = 0; i < sd->fields.size(); ++i)
            if (usize b = sd->fields[i].init_pos) {
                const auto& t = p.toks_;
                usize e = b;
                while (e < t.size() && t[e].kind != Tok::Semi && t[e].kind != Tok::Comma) e = t[e].kind == Tok::LParen || t[e].kind == Tok::LBrace ? p.closer(e) + 1 : e + 1;
                unbuilt(sd, i, sd->bases.size(), b, e, {});
            }
        if (viewing) view_members(sd);
        if (ty.monitor(sd)) guarded(sd);
        for (const Func* m : sd->methods)
            if (m->is_virtual && !m->implicit)
                for (const BaseSpec& b : sd->bases) overrides(m, b.ty, 0);
        for (const BaseSpec& b : sd->bases) {
            const CxxClass* of = b.ty ? ty.cls(b.ty) : nullptr;
            if (k.unsafe && of && !of->unsafe) report(at, 200, "as an object of its base class, this one would no longer be known to borrow, and the base's own code could change what its __unsafe code relies on: hold it as a member");
            if (of && of->is(CxxIs::Traits)) report(at, 185, "the library would trust this class for lengths and memory: use the standard one");
            if (b.ty && b.ty->sd && ty.monitor(b.ty->sd)) report(at, 182, "a class derived from one with a mutex could reach what the mutex guards without the lock: hold it as a member");
            if (of && of->is(CxxIs::Resource)) report(at, 211, "a container on a memory resource written here would run code nothing follows: use std::pmr::monotonic_buffer_resource or a pool resource as it is");
            if (const String bad = b.ty && !k.unsafe ? ty.unlisted(b.ty) : String(); !bad.empty()) report(at, 28, "'" + bad + "' is not on the list of library classes known to be safe: use another class");
        }
    }

    // ---- Methods of a class with a mutex

    // Where the body's opening brace is. The front end puts a body in blocks of its own.
    usize opening(const Stmt* body) {
        usize i = cxx_token(p.toks_, p.user_start_, body->loc);
        return i && i < p.toks_.size() && p.toks_[i].kind == Tok::LBrace ? i : 0;
    }
    // 'std::lock_guard g(mu_);' first: more arguments could leave the mutex unlocked.
    bool locks_first(const Func* f, const Stmt* body) {
        const Stmt* s = CxxFlow::first_of(body);
        if (!s || s->kind != StmtKind::Decl || !s->var) return false;
        if (!ty.is(s->var->ty, CxxIs::Lock)) return false;
        const auto& t = p.toks_;
        usize i = cxx_token(t, p.user_start_, s->var->loc);
        // A block written first in the body would let the lock go before the rest runs.
        const usize open = opening(body);
        if (!open || t[open + 1].kind == Tok::LBrace) return false;
        if (!i || i + 4 >= t.size()) return false;
        if (t[i].kind == Tok::Ident && t[i].sym != s->var->name) ++i;
        if (t[++i].kind != Tok::LParen && t[i].kind != Tok::LBrace) return false;
        const usize end = p.closer(i);
        if (t[i + 1].kind == Tok::Ident && t[i + 1].sym == S_this && t[i + 2].kind == Tok::Arrow) i += 2;
        return i + 2 == end && t[i + 1].kind == Tok::Ident && std::ranges::any_of(f->cls->sd->fields, [&](const Field& x) { return x.name == t[i + 1].sym && ty.mutex(x.ty); });
    }
    // Waiting lets other threads in, which may change what was read before it.
    void waits_first(const Func* f, const Stmt* body) {
        const auto& t = p.toks_;
        usize i = opening(body);
        if (!i) return;
        const usize end = p.closer(i);
        // Nothing holds the mutex while the object is made or destroyed.
        int before = f->is_ctor || f->method == S_dtor ? 2 : 0;
        for (++i; i < end; ++i) {
            before += t[i].kind == Tok::Semi;
            if (before > 1 && t[i].kind == Tok::Ident && (t[i - 1].kind == Tok::Dot || t[i - 1].kind == Tok::Arrow) && t[i - 2].kind == Tok::Ident && cxx_lib_acts("condition_variable", interner().name(t[i].sym)).any(CxxAct::Waits)
                && std::ranges::any_of(f->cls->sd->fields, [&](const Field& x) { return x.name == t[i - 2].sym && ty.is(x.ty, CxxIs::Condition); }))
                return report(t[i].loc(), 39, "waiting lets other threads change the object, and what this method read before is out of date: wait right after taking the lock");
        }
    }
    static const Expr* bare_expr(const Expr* e) {
        while (e && (e->kind == ExprKind::Cast || e->kind == ExprKind::AddrOf || e->kind == ExprKind::Deref) && e->a) e = e->a;
        return e;
    }
    void method(const Func* f, const Stmt* body) {
        if (!f->cls || !f->cls->sd) return;
        const StructDef* sd = f->cls->sd;
        // The author of an __unsafe class answers for what it guards, but not for what its checked methods read before a wait.
        if (ty.cls(sd).unsafe && !sd->is_closure && !f->is_static && !f->is_ctor && f->method != S_dtor && std::ranges::any_of(sd->fields, [&](const Field& x) { return ty.mutex(x.ty); })) waits_first(f, body);
        if (!ty.monitor(sd) || cxx_unit.in_unsafe(p.toks_[sd->def_pos].loc())) return;
        const CxxFnFacts* facts = cxx_unit.fn(f->loc);
        const bool instance = !f->is_static && !f->is_ctor && f->method != S_dtor;
        const Type* r = ty.callee(f).sret > 0 ? f->ty->params[0]->base : f->ty->base;
        if (instance && r->kind != TypeKind::Void && (ty.borrows(r) || !ty.sendable(r))) report(f->loc, 168, "what this returns is used after the lock is let go, by any thread: return a value");
        for (usize i = f->hidden; i < f->ty->params.size(); ++i)
            if (const Type* t = f->ty->params[i]; ty.cls(CxxTypes::pointee(t)) && (!ty.sendable(t) || CxxTypes::pointee(t)->sd == sd))
                report(ty.param_loc(f, facts, i - f->hidden), 210, "this could reach what another thread changes, without its lock: pass a value");
        waits_first(f, body);
        if (f->is_static || f->method == S_dtor) return;
        const bool locked = instance && locks_first(f, body);
        const Var* self = f->hidden ? f->params[usize(f->hidden) - 1] : nullptr;
        int names = 0; // where the object is used, other than to call a method of the class on it
        cxx_each(body, [&](const Expr* e) {
            names += e->kind == ExprKind::Var && e->var == self;
            if (e->kind == ExprKind::Member && e->a && CxxTypes::pointee(e->a->ty)->is_struct() && CxxTypes::pointee(e->a->ty)->sd == sd)
                if (const Expr* o = bare_expr(e->a); !(o && o->kind == ExprKind::Var && o->var == self)) report(e->loc, 38, "this reads what a mutex guards through another name, and nothing shows that object's mutex is the one held: use the field of this object");
            if (e->kind == ExprKind::Call && e->fn && e->fn->cls && !e->fn->is_static && !e->args().empty()) {
                const usize at = usize(max(ty.callee(e->fn).sret, 0));
                const Expr* o = at < e->args().size() ? bare_expr(e->args()[at]) : nullptr;
                if (o && o->kind == ExprKind::Var && o->var == self && e->fn->cls->sd == sd) {
                    if (locked) report(e->loc, 166, "this method locks the mutex this one already holds, and waits for ever: move the shared work into a function outside the class");
                    --names;
                }
            }
        });
        if (instance && !locked && names) report(f->loc, 169, "another thread may be in this object: make 'std::lock_guard lock(mu_);' the first statement");
    }
};

void Parser::strict_cxx_classes() {
    CxxTypes ty{*this, {}, {}};
    CxxClassRules rules{{false}, *this, ty};
    for (const StructDef* sd : strict_cxx_made_) rules.check(sd);
}

}
