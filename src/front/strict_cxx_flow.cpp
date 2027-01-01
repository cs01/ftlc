// MIT License, see LICENSE
// --strict on C++ input: what each reference, view and iterator points into,
// followed through a function body. A change to an object ends the borrows of
// what it holds, and a borrow that is used after it ended is refused.

#include "front/parser_impl.h"
#include "front/strict_cxx_facts.h"

namespace Ftl {

// ---- What the declarations say about types and functions

// "std::vector<int>::push_back" without its template arguments.
static String cxx_bare_name(StringView s) {
    String out;
    int depth = 0;
    for (usize i = 0; i < s.size(); ++i) {
        if (!depth && s.substr(i).starts_with("operator")) {
            usize e = i + 8;
            while (e < s.size() && StringView("<>=-!+*/%&|^~[]()").find(s[e]) != StringView::npos) {
                if (s[e] == '<' && e > i + 8 && s[e - 1] != '<') break;
                ++e;
            }
            out += s.substr(i, e - i);
            i = e - 1;
            continue;
        }
        if (s[i] == '<') ++depth;
        else if (s[i] == '>') --depth;
        else if (!depth) out += s[i];
    }
    return cxx_plain_name(std::move(out));
}

// Where a token of the unit is, by its place.
static usize cxx_token(const Vec<Token>& t, usize from, SrcLoc l) {
    static thread_local UnorderedMap<u64, u32> at;
    static thread_local const Token* of = nullptr;
    static thread_local usize seen = 0;
    if (of != t.data() || seen != t.size()) {
        at.clear(), of = t.data(), seen = t.size();
        for (usize i = from; i < t.size(); ++i) at.try_emplace(CxxUnit::key(t[i].loc()), u32(i));
    }
    auto it = at.find(CxxUnit::key(l));
    return it == at.end() ? 0 : it->second;
}

// Whether 'has' holds for a class or for one it is made from.
static bool cxx_has(const StructDef* sd, const auto& has, int depth = 0) {
    return has(sd) || (depth < 16 && std::ranges::any_of(sd->bases, [&](const BaseSpec& b) { return b.ty && b.ty->sd && cxx_has(b.ty->sd, has, depth + 1); }));
}

struct CxxClass {
    String name;
    bool std = false, owner = false, view = false, closure = false, unsafe = false;
    bool borrows = false; // may hold a reference, pointer or view
    bool writes = false;  // ... through which what it points to can change
    bool plain = false;   // copying it moves nothing
    bool keeps_all = false; // nothing says what it keeps of what it is given, so everything
    const CxxLibClass* lib = nullptr;
    const CxxClassFacts* facts = nullptr;
    CxxTraits traits;
    bool is(auto... x) const { return traits.any(x...); }
    bool nullable(const Field& f) const { return facts && facts->nullable_fields.contains(f.name); }
};

// A field, and the class that declares it, which may be a base of the one asked.
struct CxxFieldAt {
    const Field* f = nullptr;
    const CxxClass* in = nullptr;
    explicit operator bool() const { return f; }
    const Field* operator->() const { return f; }
    // Whether code that reads it takes it to hold something, so that nothing may empty it.
    bool relied() const { return f && !in->closure && !in->std && !in->nullable(*f); }
    // The lifetime of its class that it is annotated with, if any.
    const u32* lifetime() const {
        if (!f || !in->facts) return nullptr;
        const auto it = in->facts->field_lifetime.find(f->name);
        return it == in->facts->field_lifetime.end() ? nullptr : &it->second;
    }
};

struct CxxCallee {
    String cls, member; // "std::vector", "push_back"
    const StructDef* on = nullptr; // the library class it is called on, when a base of it written for sharing code declares it
    bool std = false, method = false, op_assign = false, dtor = false, ctor = false, unsafe = false, system = false;
    int sret = 0;
    CxxEffect effect = CxxEffect::Unknown;
    CxxOp op = CxxOp::None;
    CxxActs acts;        // empty for a function of the program
    bool ranges = false; // of std::ranges, called through its object or not
    const CxxFnFacts* facts = nullptr;
    bool does(auto... a) const { return acts.any(a...); }
    // Whether it hands out what a smart pointer or an optional holds.
    bool reaches() const { return std && (op == CxxOp::Star || op == CxxOp::Arrow || does(CxxAct::Reaches)); }
};

// Every expression in one, or in a statement, the outer before the inner, and every statement in one.
template <class F> static void cxx_each_stmt(const Stmt* s, const F& f) {
    if (!s) return;
    f(s);
    cxx_each_stmt(s->init, f), cxx_each_stmt(s->body, f), cxx_each_stmt(s->else_stmt(), f);
    for (const Stmt* x : s->list()) cxx_each_stmt(x, f);
}
template <class F> static void cxx_each(const Stmt* s, const F& f);
template <class F> static void cxx_each(const Expr* e, const F& f) {
    if (!e) return;
    f(e);
    cxx_each(e->a, f), cxx_each(e->b, f), cxx_each(e->third(), f);
    for (const Expr* x : e->args()) cxx_each(x, f);
    cxx_each(e->body_stmt(), f);
}
template <class F> static void cxx_each(const Stmt* s, const F& f) {
    cxx_each_stmt(s, [&](const Stmt* x) { cxx_each(x->expr, f), cxx_each(x->step_expr(), f); });
}

struct CxxTypes {
    const Parser& p;
    UnorderedMap<const StructDef*, CxxClass> classes;
    OrderedMap<Pair<const Func*, const StructDef*>, CxxCallee> callees;

    static const Type* bare(const Type* t) {
        while (t && t->cv && t->unq) t = t->unq;
        return t;
    }
    static const Type* pointee(const Type* t) { return t->kind == TypeKind::Ref || t->kind == TypeKind::Ptr ? bare(t->base) : bare(t); }
    static bool is_const(const Type* t) { return t->cv & Type::cv_const; }

    // The rules know what the front end and the library declare by names that start with __, which are theirs alone.
    static constexpr CxxSays says_reserved = {28, "names that start with '__' are the library's, and the checks trust them: use another name"};
    // The token that declares this name in the program, which is not there for what the front end makes.
    usize token_of(u32 name, SrcLoc at) const {
        String own(interner().name(name));
        own.resize(min(own.find('.'), own.size()));
        if (const usize cut = own.rfind("::"); cut != String::npos) own = own.substr(cut + 2);
        // The place is the declarator's, which may start before the name.
        const usize from = at.line ? cxx_token(p.toks_, p.user_start_, at) : 0;
        for (usize i = from; i && i < from + 64 && p.toks_[i].kind != Tok::Semi && p.toks_[i].kind != Tok::Eof; ++i)
            if (p.toks_[i].kind == Tok::Ident && interner().name(p.toks_[i].sym) == own) return diag_line_in_system_header(p.toks_[i].line) ? 0 : i;
        return 0;
    }
    void reserved(const Var* v, const auto& say) const {
        if (!v->name || !v->loc.line) return;
        const StringView n = interner().name(v->name);
        const usize cut = n.rfind("::");
        if (!n.substr(cut == n.npos ? 0 : cut + 2).starts_with("__")) return;
        if (const usize i = token_of(v->name, v->loc)) say(p.toks_[i].loc());
    }
    // Defined in a system header.
    bool in_library(const StructDef* sd) const {
        // An instance of a template has no place of its own until it is complete.
        const TemplateDef* td = sd->tmpl ? sd->tmpl : sd->spec_of;
        const usize at = sd->def_pos ? sd->def_pos : td ? td->pos : 0;
        return at && at < p.toks_.size() && diag_line_in_system_header(p.toks_[at].line);
    }
    // A base that an owner of a library keeps its representation in: checked code cannot name it.
    static bool own_base(const StructDef* sd, const BaseSpec& b) { return !b.is_public && (b.access == 2 || sd->is_final); }

    const CxxClass& cls(const StructDef* sd) {
        auto [it, made] = classes.try_emplace(sd);
        if (!made) return it->second;
        CxxClass c;
        const TemplateDef* td = sd->tmpl ? sd->tmpl : sd->spec_of;
        const String s = cxx_bare_name(interner().name(td ? td->name : sd->name));
        const usize cut = s.rfind("::");
        const String last = cut == String::npos ? s : s.substr(cut + 2);
        c.name = sd->outer && sd->outer->sd ? cls(sd->outer->sd).name + "::" + last : cxx_plain_name(p.ns_prefix(sd->ns)) + last;
        // The built-in library's classes are declared outside any namespace.
        if (!sd->is_closure && built_in(sd) && !c.name.starts_with("std::")) {
            if (StringView n = cxx_public_class(c.name); !n.empty()) c.name = String(n);
            if (td || !sd->methods.empty() || cxx_lib_class(c.name) || cxx_lib_type_listed(c.name)) c.name = "std::" + c.name;
        }
        c.std = c.name.starts_with("std::");
        c.closure = sd->is_closure;
        // A class of the program is not the library's for having its name.
        if (c.std || in_library(sd)) c.traits = cxx_lib_traits(c.name);
        if (auto f = cxx_unit.classes.find(c.name); f != cxx_unit.classes.end()) c.facts = &f->second;
        // The table leaves out std::, and std::pmr has the same members.
        if (c.std) c.lib = cxx_lib_class(StringView(c.name).substr(c.name.starts_with("std::pmr::") && !cxx_lib_class(c.name.substr(5)) ? 10 : 5));
        c.owner = (c.facts && c.facts->owner) || (c.lib && c.lib->kind == 'o');
        c.view = c.is(CxxIs::View) || (c.facts && c.facts->view) || (c.lib && (c.lib->kind == 'v' || c.lib->kind == 'w'));
        c.unsafe = c.facts && c.facts->unsafe;
        c.borrows = c.view || (c.facts && !c.facts->lifetimes.empty()) || (c.lib && c.lib->kind == 'n');
        c.writes = c.view && (c.std || sd->fields.empty()) && !(c.lib && c.lib->kind == 'w') && !c.is(CxxIs::TextView);
        // A task's frame keeps the coroutine's arguments.
        if (cxx_unit.coroutine_types.contains(c.name)) c.borrows = c.writes = true;
        // Which memory resource a container is on is not followed.
        if (c.name.starts_with("std::pmr::") && !c.is(CxxIs::TextView)) c.view = c.borrows = c.writes = false;
        c.plain = (!sd->dtor || sd->dtor->defaulted) && !(c.std && c.owner);
        bool arg_const = false, through = false; // a const object of a class can write through what it borrows
        each_bound(sd, [&](const Type* a) {
            // A class made for a borrowing type counts as holding one, whatever its fields are.
            if (!c.closure) c.borrows |= borrows(a), c.writes |= writes(a);
            arg_const |= is_const(a) || (a->kind == TypeKind::Ptr && !writes(a));
            through |= bare(a)->is_struct() && writes(a);
        });
        if (arg_const && c.view) c.writes = through;
        const bool library = in_library(sd);
        if (!c.std && !c.owner)
            for (const Field& f : sd->fields) {
                if (const CxxClass* k = f.ty->kind == TypeKind::Ref ? nullptr : cls(f.ty)) c.plain &= k->plain;
                c.writes |= writes(f.ty);
                // Where checked code holds a raw pointer, that is refused.
                if (f.ty->kind != TypeKind::Ptr || c.closure || library) c.borrows |= borrows(f.ty);
            }
        // What an owner's raw storage holds is what it owns.
        if (!c.std && c.owner)
            for (const Field& f : sd->fields) c.borrows |= f.ty->kind == TypeKind::Ptr && cls(f.ty->base) && borrows(f.ty->base);
        // A class whose constructor says that the object borrows an argument, whatever its fields are.
        if (!c.std && !c.owner)
            for (const Func* m : sd->methods)
                if (const CxxFnFacts* said = m && m->is_ctor ? cxx_unit.fn(m->loc) : nullptr) c.borrows |= said->says_borrows();
        // An __unsafe class may keep whatever it is given, and write through it. [[gsl::Owner]] promises that it does not.
        c.keeps_all = c.unsafe && !c.std && !c.owner && !c.closure;
        if (!c.std && !c.closure && c.unsafe) each_bound(sd, [&](const Type* a) { c.keeps_all |= cls(a) && cls(a)->keeps_all; });
        if (c.keeps_all) c.borrows = c.writes = true;
        // What a described library class keeps of its constructor's arguments is not stated, so all of it.
        if (c.facts && c.facts->noted && !c.std)
            for (const Field& f : sd->fields) c.borrows |= f.ty->kind == TypeKind::Ptr || borrows(f.ty);
        for (const BaseSpec& b : sd->bases)
            if (!c.std && b.ty && b.ty->sd) {
                const CxxClass& bc = cls(b.ty->sd);
                if (c.owner && own_base(sd, b)) continue;
                c.borrows |= bc.borrows, c.writes |= bc.writes, c.owner |= bc.owner && bc.std;
            }
        if (strict_dump) std::printf("class %s std=%d view=%d borrows=%d owner=%d lib=%d\n", c.name.c_str(), c.std, c.view, c.borrows, c.owner, bool(c.lib));
        return classes[sd] = std::move(c);
    }
    // A container whose allocator is a std::pmr one.
    bool on_resource(const Type* t) {
        t = pointee(t);
        const CxxClass* k = cls(t);
        return k && k->std && !k->is(CxxIs::Allocator) && any_bound(t->sd, [&](const Type* a) { return is(a, CxxIs::Allocator); });
    }
    // Another library class around one: its elements may be on any arena, and nothing in its type says so.
    bool holds_pmr(const Type* t) {
        const CxxClass* k = cls(pointee(t));
        if (!k || !k->std || k->view || on_resource(t) || (t->kind == TypeKind::Ref && k->is(CxxIs::Pair)) || !k->is(CxxIs::Holder)) return false;
        return any_bound(pointee(t)->sd, [&](const Type* a) { return on_resource(a) || holds_pmr(a); });
    }
    // Whether it can be told what the views inside a library object of this type point to. A map or a set hashes and
    // compares them in code nothing follows, and a tuple or a smart pointer has no rule for them.
    bool followed(const Type* t, int depth = 0) {
        if (holds_pmr(t)) return false;
        t = pointee(t);
        const CxxClass* k = cls(t);
        // A class written here that holds a borrow and does not say so.
        if (k && !k->std && k->borrows && !k->closure && !k->unsafe && t->sd->def_pos >= p.user_start_ && !in_library(t->sd) && !view_class(t->sd)
            && !(k->facts && !k->facts->field_lifetime.empty()) && !cxx_unit.coroutine_types.contains(k->name)) return false;
        if (!k || !k->std || !k->borrows || k->view || k->closure || depth > 64 || (k->lib && k->lib->kind == 'n') || k->is(CxxIs::NoViews)) return true;
        if (t->sd->fields.empty() && t->sd->bases.empty()) return true;
        // An object that holds a borrow, on the heap: the rules for its class apply.
        if (const CxxClass* q = cls(element_of(t)); k->is(CxxIs::Smart) && q && !q->std) return true;
        if (!k->is(CxxIs::Followed)) return !cxx_lib_type_listed(StringView(k->name).substr(5)) && !k->lib;
        return !any_bound(t->sd, [&](const Type* a) {
            const CxxClass* q = cls(bare(a));
            return borrows(a) && !(q && !(k->is(CxxIs::Pair) && q->writes) && (q->view ? !q->is(CxxIs::Iterator, CxxIs::Refused, CxxIs::InitList) : followed(bare(a), depth + 1)));
        });
    }
    // Whether an object of this type, or anything it is made of, is what 'f' looks for. 'f' is asked of each class: Look goes on
    // to what a library class or an owner is given, and to the fields and bases of a class written in the program.
    enum Part { No, Yes, Look };
    template <class F> bool any_part(const Type* t, const F& f, usize deepest = 16) {
        t = bare(t);
        while (t->kind == TypeKind::Array) t = bare(t->base);
        const CxxClass* k = cls(t);
        if (!k || asked.size() > deepest) return k;
        return look_into(t, false, [&] {
            const Part own = f(t, *k);
            bool any = own == Yes;
            const auto in = [&](const Type* a) { any = any || (a && any_part(a, f, deepest)); };
            if (own == Look && (k->std || k->owner)) each_bound(t->sd, in);
            if (own != Look || k->std) return any;
            for (const Field& x : t->sd->fields) in(x.ty);
            for (const BaseSpec& b : t->sd->bases) in(b.ty);
            return any;
        });
    }
    Vec<const StructDef*> asked; // classes being looked into, for a class that holds its own type
    template <class F> bool look_into(const Type* t, bool again, F&& f) {
        if (std::ranges::contains(asked, t->sd)) return again;
        asked.push_back(t->sd);
        const bool r = f();
        asked.pop_back();
        return r;
    }
    // The first library class in t that is not on the list.
    String unlisted(const Type* t, int depth = 0) {
        t = pointee(t);
        while (t->kind == TypeKind::Array || t->kind == TypeKind::Ptr) t = bare(t->base);
        const CxxClass* k = cls(t);
        if (!k || !k->std || listed.contains(t->sd)) return {};
        if (depth > 64) return "a type nested this deeply";
        const String last = k->name.substr(k->name.rfind(':') + 1);
        if (k->is(CxxIs::Refused) || (!k->view && !k->closure && !cxx_reserved(last) && !cxx_lib_type_listed(last))) return k->name;
        String r;
        each_bound(t->sd, [&](const Type* a) { if (r.empty()) r = unlisted(a, depth + 1); });
        if (r.empty()) listed.insert(t->sd);
        return r;
    }
    UnorderedSet<const StructDef*> listed;
    // A std::function inside another library object: nothing says what it captured, and no annotation can.
    bool hides_function(const Type* t) {
        return !is(t, CxxIs::Function) && any_part(t, [](const Type*, const CxxClass& k) { return !k.std ? No : k.is(CxxIs::Function) ? Yes : Look; });
    }
    // An __unsafe object whose destructor may use a borrow. A container of several ends them in an order nothing checks.
    bool drops_borrow(const Type* t) {
        return any_part(t, [](const Type* t, const CxxClass& k) { return k.unsafe ? (t->sd->dtor && !(k.facts && k.facts->owner) ? Yes : No) : k.std || k.owner ? Look : No; });
    }
    bool drops_several(const Type* t) {
        t = pointee(t);
        if (t->kind == TypeKind::Array) return drops_borrow(t);
        const CxxClass* k = cls(t);
        if (!k || k->unsafe || !(k->is(CxxIs::Holder) || (!k->std && k->owner))) return false;
        return any_bound(t->sd, [&](const Type* a) { return k->is(CxxIs::Single, CxxIs::Weak, CxxIs::Choice) ? drops_several(a) : drops_borrow(a); });
    }
    // The rule that keeps a field to the __unsafe code of its class; 0 when any code of the class may name it.
    int raw_field(const CxxClass& k, const Field& f) {
        const Type* t = bare(f.ty);
        if (k.facts && k.facts->owner && (f.in_union || (t->kind == TypeKind::Ptr && t->base->kind != TypeKind::Func))) return 203;
        if (!k.unsafe) return 0;
        // Its own objects of an __unsafe class are followed as a local that holds them is.
        const CxxClass *h = cls(t), *e = h && h->is(CxxIs::Smart, CxxIs::Counted) && !h->is(CxxIs::Shared) ? cls(element_of(t)) : nullptr;
        const bool owned = e && e->unsafe && h->owner && !drops_several(t);
        return f.in_union || f.is_mutable || k.facts->unsafe_fields.contains(f.name) || (borrows(t) && !owned) || !unlisted(t).empty() ? 202 : 0;
    }
    // Whether a static of this type is destroyed without any code of the program running.
    bool plain_static(const Type* t) {
        return !any_part(t, [](const Type* t, const CxxClass& k) {
            if (k.std) return k.is(CxxIs::Smart, CxxIs::Weak, CxxIs::Function) ? Yes : Look;
            return (t->sd->dtor && (t->sd->polymorphic || !(t->sd->dtor->implicit || t->sd->dtor->defaulted))) ? Yes : Look;
        });
    }
    struct CxxSite site(const Expr* e);
    // The type a call gives back, by value or not.
    static const Type* result(const Func* f, const CxxCallee& c) { return pointee(c.sret > 0 ? f->ty->params[0] : f->ty->base); }
    // The object that a constructor, or a library function that builds one from its arguments, makes; null for other calls.
    static const Type* constructed(const Func* f, const CxxCallee& c) {
        if (c.ctor) return bare(f->cls);
        if (!c.does(CxxAct::Makes, CxxAct::Builds)) return nullptr;
        return c.sret > 0 ? element_of(pointee(f->ty->params[0])) : f->cls ? element_of(f, c) : element_of(pointee(f->ty->base));
    }
    // Whether this is what a std::move() or a cast to T&& names.
    static bool moved_here(const Expr* e) { return e->xvalue || ((e->kind == ExprKind::Var || e->kind == ExprKind::Member) && cxx_unit.taken.contains(CxxUnit::key(e->loc))); }
    // An iterator of a map, set, list or deque, which does not check its own bounds.
    bool unchecked_iterator(const Type* t) {
        const CxxClass* k = cls(pointee(t));
        return k && k->view && k->is(CxxIs::Unchecked);
    }
    static constexpr CxxSays no_bounds = {145, "nothing checks an iterator of this container against its end: use a range-for loop or std::ranges functions, look a key up with contains() and at(), or erase by key"};
    bool lock(const Type* t) { return is(pointee(t), CxxIs::HandedOn); }
    static constexpr CxxSays lock_taken = {111, "whoever takes this lock could let it go while this function still relies on it: end its scope, and lock again where it is needed"};
    static constexpr CxxSays not_followed = {26, "this library class holds a borrow, and nothing follows it there: keep the view in a variable of its own, or hold copies"};
    // A class that holds a reference or a view is one itself, marked so or not.
    bool view_class(const StructDef* sd, int depth = 0) {
        const CxxClass& k = cls(sd);
        if (k.view || (k.facts && !k.facts->lifetimes.empty())) return true;
        if (k.std || k.owner || k.unsafe || k.closure || sd->is_union || depth > 64 || (k.facts && !k.facts->field_lifetime.empty())) return false;
        return std::ranges::any_of(sd->fields, [&](const Field& f) {
            const Type* t = bare(f.ty);
            return t->kind == TypeKind::Ref || (t->is_struct() && t->sd && cls(t->sd).borrows && (cls(t->sd).view || (!cls(t->sd).std && view_class(t->sd, depth + 1))));
        });
    }
    const CxxClass* cls(const Type* t) {
        t = bare(t);
        return t && t->is_struct() && t->sd ? &cls(t->sd) : nullptr;
    }
    bool is(const StructDef* sd, auto... x) { return cls(sd).is(x...); }
    bool is(const Type* t, auto... x) {
        const CxxClass* k = cls(t);
        return k && k->is(x...);
    }
    // The types a class template is given, those of a pack included; of a function type its result, since nothing holds its parameters.
    template <typename F> static void each_bound(const StructDef* sd, const F& f) {
        const auto one = [&](const Type* t) { f(t->kind == TypeKind::Func ? t->base : t); };
        // A specialization's bindings are those of its pattern.
        for (auto& [n, a] : sd->primary_args.empty() ? sd->bindings : sd->primary_args) {
            if (!a.ty) continue;
            if (!a.ty->pack) one(a.ty);
            else
                for (const Type* t : a.ty->params) one(t);
        }
    }
    template <typename F> static bool any_bound(const StructDef* sd, const F& f) {
        bool any = false;
        each_bound(sd, [&](const Type* t) { any = any || f(t); });
        return any;
    }
    bool borrows(const Type* t) {
        t = bare(t);
        while (t->kind == TypeKind::Array) t = bare(t->base);
        if (t->kind == TypeKind::Ref) return !t->copy_in || borrows(t->base);
        if (t->kind == TypeKind::Ptr) return t->base->kind != TypeKind::Func;
        const CxxClass* c = cls(t);
        return c && c->borrows;
    }
    bool writes(const Type* t) {
        t = bare(t);
        // A const view, or an object with one in it, still leads to what the view can write to.
        if (t->kind == TypeKind::Ref || t->kind == TypeKind::Ptr) return (!is_const(t->base) && !t->const_pointee && !(t->pcv & 1)) || (cls(t->base) && writes(t->base));
        const CxxClass* c = cls(t);
        return c && c->writes;
    }
    // A view or pointer itself, which a library function given it to change could make point at something shorter-lived.
    bool repointed(const Type* t) {
        t = bare(t);
        if (t->kind == TypeKind::Ref) t = bare(t->base);
        if (t->kind == TypeKind::Ptr) return CxxTypes::bare(t->base)->kind != TypeKind::Func;
        const CxxClass* k = cls(t);
        return k && k->borrows && !k->closure && (!k->std || k->view || k->is(CxxIs::Repointed));
    }
    static constexpr CxxSays repoints = {34, "this could make a view point at something shorter-lived where nothing follows it: assign the views one at a time, with a third variable"};
    Vec<std::unique_ptr<CxxFnFacts>> both; // of functions with annotations and API notes
    // The field at this offset.
    CxxFieldAt field_at(const StructDef* sd, u32 at) {
        for (const Field& f : sd->fields)
            if (f.offset == at) return {&f, &cls(sd)};
        for (const BaseSpec& b : sd->bases)
            if (at >= b.offset && b.ty && b.ty->sd)
                if (const CxxFieldAt f = field_at(b.ty->sd, at - b.offset)) return f;
        return {};
    }
    // Whether another thread may take over a value of this type.
    bool sendable(const Type* t) {
        t = pointee(t);
        const CxxClass* k = cls(t);
        return !k || look_into(t, true, [&] { return parts_sendable(t, k); });
    }
    // An owner of this class may hold any class made from it, whose fields the owner's type does not show.
    bool may_be_derived(const Type* t) {
        t = bare(t);
        return t->is_struct() && t->sd && t->sd->polymorphic && !t->sd->is_final && !cls(t)->std;
    }
    bool parts_sendable(const Type* t, const CxxClass* k) {
        if (k->facts && k->facts->one_thread) return false;
        bool ok = !k->is(CxxIs::OneThread);
        each_bound(t->sd, [&](const Type* a) {
            if (k->is(CxxIs::Smart, CxxIs::Shared, CxxIs::Weak) && may_be_derived(a)) ok = false;
            if ((k->is(CxxIs::Shared, CxxIs::Weak) && (is_const(a) ? raced_through_const(a) : !shareable(a))) || ((k->std || k->view || k->owner || k->is(CxxIs::Movable)) && !sendable(a))) ok = false;
        });
        if (!ok) return false;
        if (k->std || k->view || k->owner || k->unsafe || k->is(CxxIs::Movable)) return true;
        return std::ranges::all_of(t->sd->fields, [&](const Field& f) { return sendable(f.ty); }) && std::ranges::all_of(t->sd->bases, [&](const BaseSpec& b) { return !b.ty || sendable(b.ty); });
    }
    bool mutex(const Type* t) { return t->kind != TypeKind::Ref && is(t, CxxIs::Mutex); }
    // A class of the program that locks a mutex of its own in every method.
    bool monitor(const StructDef* sd) {
        if (!sd || sd->is_closure) return false;
        const CxxClass& k = cls(sd);
        if (k.std || k.unsafe || built_in(sd) || (sd->def_pos && diag_line_in_system_header(p.toks_[sd->def_pos].line))) return false;
        return std::ranges::any_of(sd->fields, [&](const Field& f) { return mutex(f.ty); });
    }
    // Whether several owners or threads may change an object of this class: it sees to it that they take turns.
    bool shareable(const Type* t) {
        t = pointee(t);
        const CxxClass* k = cls(t);
        if (k && k->is(CxxIs::SharesReads) && any_bound(t->sd, [&](const Type* a) { return raced_through_const(a); })) return false;
        return k && ((k->facts && k->facts->shareable) || k->is(CxxIs::Atomic, CxxIs::TakesTurns) || monitor(t->sd));
    }
    // Whether two threads that each only read one object of this type could still write the same memory.
    bool raced_through_const(const Type* t) {
        t = bare(t);
        while (t->kind == TypeKind::Array) t = bare(t->base);
        const CxxClass* k = cls(t);
        if (!k || shareable(t) || k->closure) return false;
        return look_into(t, false, [&] {
            if (k->is(CxxIs::TakesTurns)) return true;
            if (const Type* a = element_of(t); k->is(CxxIs::Smart, CxxIs::Weak)) return is_const(a) ? raced_through_const(a) : !shareable(a);
            if (k->std) return any_bound(t->sd, [&](const Type* a) { return raced_through_const(a); });
            if (k->unsafe) return false;
            return std::ranges::any_of(t->sd->fields, [&](const Field& f) { return (f.is_mutable && !shareable(f.ty) && !mutex(f.ty)) || raced_through_const(f.ty); }) || std::ranges::any_of(t->sd->bases, [&](const BaseSpec& b) { return b.ty && raced_through_const(b.ty); });
        });
    }
    // A method that only hands on what the method of the same name of one member returns: '{ return member.begin(); }'. That member's
    // name, or 0. The body is read as written: a method in a class is walked after those that use the class.
    u32 handed_on(const Func* m) {
        const auto& t = p.toks_;
        if (!m->cls || m->is_virtual || !std::ranges::contains(cxx_range_members, interner().name(m->method))) return 0;
        usize i = cxx_token(t, p.user_start_, m->loc);
        while (i && t[i].kind != Tok::LBrace && t[i].kind != Tok::Semi && t[i].kind != Tok::Eof) ++i;
        if (!i || t[i].kind != Tok::LBrace || t[++i].kind != Tok::KwReturn) return 0;
        if (t[i + 1].kind == Tok::Ident && t[i + 1].sym == S_this) i += 2;
        const u32 field = t[++i].kind == Tok::Ident ? t[i].sym : 0;
        return t[i + 1].kind == Tok::Dot && t[i + 2].sym == m->method && t[i + 3].kind == Tok::LParen && t[i + 4].kind == Tok::RParen && t[i + 5].kind == Tok::Semi ? field : 0;
    }
    // One whose author, or the member it asks, says how much there is without changing the object.
    bool range_access(const Func* m) {
        if (!m->cls || m->ty->params.size() != m->hidden || !std::ranges::contains(cxx_range_members, interner().name(m->method))) return false;
        if (const CxxFnFacts* f = cxx_unit.fn(m->loc); f && f->unsafe) return true;
        const u32 name = handed_on(m);
        const auto x = std::ranges::find_if(m->cls->sd->fields, [&](const Field& y) { return y.name == name; });
        return name && x != m->cls->sd->fields.end() && cls(x->ty) && cls(x->ty)->std;
    }
    static const Type* element_of(const Type* t) {
        if (t->is_struct() && t->sd)
            for (auto& [n, a] : t->sd->bindings)
                if (a.ty) return a.ty;
        return t;
    }
    // The elements that a range or an iterator goes over.
    const Type* elements(const Type* t) {
        const Type* of = element_of(t);
        // std::reverse_iterator and the like are made from an iterator or a pointer.
        for (int d = 0; d < 8; ++d)
            if (is(of, CxxIs::Iterator)) of = element_of(of);
            else if (of->kind == TypeKind::Ptr) of = of->base;
        return of;
    }
    // What the class a method is called on holds.
    static const Type* element_of(const Func* f, const CxxCallee& c) {
        if (c.on)
            for (auto& [n, a] : c.on->bindings)
                if (a.ty) return a.ty;
        return element_of(bare(f->cls));
    }
    // Left as it was in memory when nothing gives it a value.
    bool starts_unset(const Type* t, int depth = 0) {
        t = bare(t);
        if (t->kind == TypeKind::Ref || depth > 64) return false;
        if (t->kind == TypeKind::Array) return starts_unset(t->base, depth + 1);
        if (const CxxClass* k = cls(t)) {
            if (k->is(CxxIs::Array)) return element_of(t) != t && starts_unset(element_of(t), depth + 1);
            return k->is(CxxIs::Unset) || (k->is(CxxIs::Atomic) && diag_cxx_std() < 2020); // C++20 made it start at zero
        }
        return t->is_scalar();
    }
    // The library view at this offset of a static's value.
    const Type* view_at(const Type* t, u32 at) {
        t = bare(t);
        if (t->kind == TypeKind::Array) return view_at(t->base, at % max(u32(bare(t->base)->size), u32(1)));
        if (is(t, CxxIs::Counted, CxxIs::TextView)) return at ? nullptr : t;
        if (t->is_struct() && t->sd)
            for (const Field& f : t->sd->fields)
                if (f.ty && at >= f.offset && at < f.offset + f.ty->size) return view_at(f.ty, at - f.offset);
        return nullptr;
    }
    // Whether a view in a static, made when compiling, says that it is longer than what it points into.
    bool overlong(const Var* v) {
        return std::ranges::any_of(v->relocs(), [&](const Var::Reloc& r) {
            const Type* t = view_at(v->ty, r.offset);
            const i64 there = r.string_index >= 0 ? i64((*p.prog_.strings)[usize(r.string_index)].size()) : r.target ? i64(r.target->ty->size) : 0;
            i64 n = 0;
            if (!t || usize(r.offset) + 16 > v->data().size() || t->sd->fields.empty() || !t->sd->fields[0].ty->is_ptr()) return false;
            std::memcpy(&n, v->data().data() + r.offset + 8, sizeof n);
            return n * i64(bare(t->sd->fields[0].ty->base)->size) > there - r.addend;
        });
    }
    static constexpr CxxSays says_longer = {30, "this view says that it is longer than what it points to: leave the length out"};
    // Whether changing a value of this type can free memory.
    bool owns(const Type* t) {
        return any_part(t, [](const Type*, const CxxClass& k) { return k.view ? No : k.owner && !k.is(CxxIs::Inline) ? Yes : Look; });
    }
    // Whether destroying an object of this type may read what it borrows.
    bool drop_reads(const Type* t) {
        return any_part(t, [](const Type*, const CxxClass& k) {
            if (!k.borrows || k.closure || (!k.std && k.plain)) return No;
            return !k.std || k.is(CxxIs::Lock) ? Yes : Look;
        });
    }
    // Whether an object reached through a const value of this type can still be changed, other than a number or an enum:
    // a const std::shared_ptr<T> hands out a T&.
    bool open_through_const(const Type* t) {
        t = bare(t);
        while (t->kind == TypeKind::Array) t = bare(t->base);
        if (t->kind == TypeKind::Ref || t->kind == TypeKind::Ptr) return !is_const(t->base) && !t->const_pointee && t->base->kind != TypeKind::Func;
        const CxxClass* k = cls(t);
        // What a std::function calls was looked at when it was put in.
        if (!k || k->is(CxxIs::Function)) return false;
        return look_into(t, false, [&] {
            if (k->unsafe) return true;
            const bool hands_out = k->view || k->is(CxxIs::Smart, CxxIs::Weak);
            if (k->std) return any_bound(t->sd, [&](const Type* a) { return (hands_out && !is_const(a) && bare(a)->is_struct()) || open_through_const(a); });
            return std::ranges::any_of(t->sd->fields, [&](const Field& f) { return f.is_mutable || open_through_const(f.ty); }) || std::ranges::any_of(t->sd->bases, [&](const BaseSpec& b) { return b.ty && open_through_const(b.ty); });
        });
    }
    // A view through which memory can be freed.
    bool freeing_view(const Type* t) {
        const CxxClass* k = cls(pointee(t));
        return k && k->view && k->writes && std::ranges::any_of(pointee(t)->sd->bindings, [&](auto& x) { return x.second.ty && owns(x.second.ty); });
    }
    // A container that may hold two such views.
    bool freeing_views(const Type* t) {
        const CxxClass* k = cls(pointee(t));
        return k && k->std && k->owner && !k->is(CxxIs::Single) && std::ranges::any_of(pointee(t)->sd->bindings, [&](auto& x) { return x.second.ty && freeing_view(x.second.ty); });
    }
    // Declared by the built-in library, whose tokens come before the unit's.
    bool built_in(const StructDef* sd) const {
        if (const TemplateDef* td = sd->tmpl ? sd->tmpl : sd->spec_of) return td->runtime;
        return sd->outer && sd->outer->sd ? built_in(sd->outer->sd) : !sd->is_closure && sd->def_pos < p.user_start_;
    }
    // Whether the library makes a 'to' from this by copying or moving one: from the class itself or one derived from it, or from
    // what holds or points to them.
    bool carries(const Type* t, const Type* to, int depth = 0) {
        t = pointee(t), to = bare(to);
        if (!t->is_struct() || !t->sd || !to->is_struct() || depth > 8) return false;
        if (t->sd == to->sd || std::ranges::any_of(t->sd->bases, [&](const BaseSpec& b) { return b.ty && carries(b.ty, to, depth + 1); })) return true;
        return cls(t)->std && element_of(t) != t && carries(element_of(t), to, depth + 1);
    }
    // Whether a constructor that is no copy constructor could take an object of its own class: a template can win over the
    // copy constructor.
    static bool takes_any(const StructDef* sd) {
        return sd->inherit_ctors || std::ranges::any_of(sd->member_templates, [](const TemplateDef* t) { return t && t->is_ctor; });
    }
    // A pair or tuple of values, which has copies of the numbers it is made from.
    bool of_values(const Type* t) {
        bool values = is(t, CxxIs::Pair, CxxIs::Tuple);
        if (values) each_bound(pointee(t)->sd, [&](const Type* p) { values &= p->is_scalar() || is(p, CxxIs::Text, CxxIs::TextView); });
        return values;
    }
    // Whether every constructor for n arguments takes argument k as a reference to const.
    static bool taken_const(const StructDef* sd, usize k, usize n) {
        bool any = false;
        for (const Func* m : sd->methods)
            if (m && m->is_ctor && !m->implicit && m->ty->params.size() == usize(m->hidden) + n && k < n) {
                const Type* p = m->ty->params[usize(m->hidden) + k];
                if (p->kind != TypeKind::Ref || !(is_const(p->base) || (p->pcv & 1) || p->const_pointee)) return false;
                any = true;
            }
        return any && !takes_any(sd);
    }
    // Whether building a 'to' from argument k of n, a 'from', may bind a reference to a temporary converted from it.
    bool converts(const Type* to, const Type* from, usize k, usize n) {
        to = bare(to), from = pointee(from);
        if (!cls(to) || cls(to)->std || cls(to)->closure || to == from) return false;
        const auto differs = [&](const Type* p) {
            return p->kind == TypeKind::Ref && !p->copy_in && (p->rref || is_const(p->base) || (p->pcv & 1) || p->const_pointee) && pointee(p) != from
                && !(from->is_struct() && pointee(p)->is_struct() && from->sd && std::ranges::any_of(from->sd->bases, [&](const BaseSpec& b) { return b.ty == pointee(p); }));
        };
        if (std::ranges::any_of(to->sd->methods, [&](const Func* m) {
                const usize at = m ? usize(m->hidden) + k : 0;
                return m && m->is_ctor && !m->implicit && at < m->ty->params.size() && n <= m->ty->params.size() - usize(m->hidden) && pointee(m->ty->params[at]) != to && differs(m->ty->params[at]);
            })) return true;
        return to->sd->inherit_ctors && converts(to->sd->inherit_ctors, from, k, n);
    }
    // A lambda that captured nothing, or only such lambdas.
    static bool captures_none(const Type* t) {
        t = pointee(t);
        return t->is_struct() && t->sd && t->sd->is_closure && std::ranges::all_of(t->sd->fields, [](const Field& f) { return f.ty->kind != TypeKind::Ref && captures_none(f.ty); });
    }
    // Whether an object has anything of its own, and not only references and views.
    bool holds_state(const Type* t) {
        t = pointee(t);
        const CxxClass* k = cls(t);
        if (!k) return false;
        if (k->std) return k->is(CxxIs::Function);
        return !t->sd->bases.empty() || std::ranges::any_of(t->sd->fields, [&](const Field& f) { return f.ty->kind != TypeKind::Ref && !(k->closure && f.ty->kind == TypeKind::Ptr); });
    }
    // Whether calls made on a copy of this can hand out a borrow of what it holds itself: through what they return, or
    // into an object given to them to write to. References and views in it hand out what they refer to.
    bool lends_itself(const Type* t, int depth = 0) {
        t = bare(t->kind == TypeKind::Ref && t->copy_in ? t->base : t);
        const CxxClass* k = cls(t);
        if (!k || depth > 8) return k;
        const auto lends = [&](const Type* sig, usize hidden) {
            return borrows(sig->base) || std::ranges::any_of(sig->params.begin() + isize(hidden), sig->params.end(), [&](const Type* q) { return type_writes(q) && borrows(pointee(q)); });
        };
        if (k->std) {
            const Type* sig = wrapped(t);
            return k->is(CxxIs::Function) && (!sig || lends(sig, 0));
        }
        return holds_state(t) && (p.generic_lambdas_.contains(t->sd) // it has no signature yet
            || std::ranges::any_of(t->sd->methods, [&](const Func* m) { return m && !m->is_static && !m->is_ctor && m->method != S_dtor && cxx_operator(interner().name(m->method)) != CxxOp::Assign && lends(m->ty, usize(m->hidden)); })
            || std::ranges::any_of(t->sd->bases, [&](const BaseSpec& b) { return b.ty && lends_itself(b.ty, depth + 1); }));
    }
    // Whether the type of something in it is known only when the program runs.
    bool erases(const Type* t) {
        return any_part(pointee(t), [](const Type*, const CxxClass& k) { return !k.std || k.is(CxxIs::Function) ? No : k.is(CxxIs::Erased) ? Yes : Look; });
    }
    // Whether code of the program can run when an object of this type ends.
    // 'derived' also asks what an owner by pointer could hold: an object of a class derived from the one it names.
    bool ends_with_code(const Type* t, bool derived = false) {
        return any_part(t, [&](const Type* t, const CxxClass& k) {
            bool any = !k.std && t->sd->dtor && !t->sd->dtor->implicit && !t->sd->dtor->defaulted;
            if (derived && k.is(CxxIs::Smart)) each_bound(t->sd, [&](const Type* a) { any |= bare(a)->is_struct() && bare(a)->sd && bare(a)->sd->polymorphic; });
            return any ? Yes : Look;
        });
    }
    bool built_in_var(const Var* v) const { return !cxx_unit.sites.contains(CxxUnit::key(v->loc)); }
    bool built_in_call(const Func* f) const { return built_in(f) || (f->cls && f->cls->sd && built_in(f->cls->sd)); }
    static bool built_in(const Func* f) { return f->runtime || (f->inst_of && f->inst_of->runtime); }
    // The part of a library object its class shares with others: std::map's copy and move are written as that part's.
    bool shared_base(const Expr* e) const {
        if (e->kind != ExprKind::Member || !e->a || !bare(e->a->ty)->is_struct() || !bare(e->ty)->is_struct()) return false;
        const StructDef* in = bare(e->a->ty)->sd;
        return built_in(in) && std::ranges::any_of(in->bases, [&](const BaseSpec& b) { return b.ty && b.ty->sd == bare(e->ty)->sd; });
    }
    // The built-in std::map gets most members from a base shared with std::set: what is known of them goes by the object's class.
    const StructDef* called_on(const Func* f, const Expr* call) {
        if (!call || !f->cls || f->is_static || !f->hidden || !built_in(f->cls->sd) || call->args().size() < f->hidden) return nullptr;
        return whole_object(call->args()[usize(f->hidden) - 1], f->cls->sd);
    }
    // The library class of the object o refers to, when 'declared' is a part of it; null when it is all of it.
    const StructDef* whole_object(const Expr* o, const StructDef* declared) const {
        while (o->kind == ExprKind::Cast && o->a) o = o->a;
        const Type* t = pointee(o->ty);
        if (o->kind == ExprKind::AddrOf)
            for (o = o->a; shared_base(o);) o = o->a, t = bare(o->ty);
        for (int depth = 0; t->is_struct() && t->sd && depth < 8; ++depth) {
            if (t->sd == declared) return nullptr;
            if (built_in(t->sd)) return t->sd;
            if (t->sd->bases.size() != 1 || !t->sd->bases[0].ty) return nullptr;
            t = bare(t->sd->bases[0].ty);
        }
        return nullptr;
    }
    // The class of an argument, by what is handed over when the parameter is a part std::map and others share.
    const CxxClass* arg_class(const Type* param, const Expr* arg) {
        const CxxClass* k = cls(pointee(param));
        if (k && k->name.starts_with("std::__ftl_") && !k->view)
            if (const StructDef* sd = whole_object(arg, pointee(param)->sd)) return &cls(sd);
        return k;
    }
    static usize param_index(const Func* f, const Var* v) { return usize(std::ranges::find(f->params, v) - f->params.begin()); }
    // Whether v is a parameter for which the function's annotation has its bit set.
    static bool annotated(const Func* f, const Var* v, u64 CxxFnFacts::*bits) {
        const CxxFnFacts* said = cxx_unit.fn(f->loc);
        const usize i = param_index(f, v);
        return said && i >= f->hidden && i < f->params.size() && said->*bits >> min(i - f->hidden + 1, usize(63)) & 1;
    }
    // Whether parameter i, counted from the hidden ones, is _Nullable. The variables are only there once the body is.
    static bool takes_empty(const Func* f, usize i) {
        const CxxFnFacts* said = cxx_unit.fn(f->loc);
        return said && said->nullable_params >> min(i - f->hidden + 1, usize(63)) & 1;
    }
    // A coroutine's body, which the front end gives its promise as a parameter.
    static bool coroutine(const Func* f) {
        return std::ranges::any_of(f->params, [](const Var* v) { return v && v->name && interner().name(v->name) == "__ftl_pr"; });
    }
    static bool is_main(const Func* f) { return !f->cls && interner().name(f->name) == "main"; }
    // A constant for the whole program that is, or points to, a string literal.
    static bool constant_text(const Var* v) {
        const Type* t = v->ty;
        if (!v->global || !(is_const(t) || v->is_const || (v->cv & Var::obj_const) || (t->kind == TypeKind::Array && is_const(t->base)))) return false;
        if (t->kind == TypeKind::Array) return t->base->is_integer() && v->data().size() >= t->base->size && std::ranges::all_of(v->data().end() - isize(t->base->size), v->data().end(), [](u8 b) { return !b; });
        return t->is_ptr() && v->relocs().size() == 1 && v->relocs()[0].string_index >= 0 && !v->relocs()[0].addend;
    }
    // Text the C library can read up to its terminator, which a view or an array of char need not have. Casts are already off a.
    bool ends_in_zero(const Expr* a, bool lasts = false) {
        return a->kind == ExprKind::Str || a->kind == ExprKind::Int || a->ty->nullp || (a->kind == ExprKind::Var && constant_text(a->var)) || (a->kind == ExprKind::Call && a->fn && callee(a->fn, a).does(lasts ? CxxAct::Lasting : CxxAct::Terminated));
    }
    const CxxCallee& callee(const Func* f, const Expr* call = nullptr) {
        const StructDef* on = called_on(f, call);
        auto [it, made] = callees.try_emplace({f, on});
        if (!made) return it->second;
        CxxCallee c;
        c.on = on;
        String n = cxx_bare_name(interner().name(f->name));
        if (f->cls && f->cls->sd) c.cls = cls(on ? on : f->cls->sd).name;
        // The last '::' before any 'operator', whose name may hold a type.
        usize op = n.find("operator"), cut = n.rfind("::", op);
        c.member = cut == String::npos ? n : n.substr(cut + 2);
        if (c.member.ends_with(".dispatch")) c.member.resize(c.member.size() - 9); // the front end's virtual call
        if (!f->cls) c.cls = cut == String::npos ? (f->ns ? p.ns_prefix(f->ns) : String()) : n.substr(0, cut);
        while (c.cls.ends_with(":")) c.cls.pop_back();
        c.cls = cxx_plain_name(c.cls);
        if (!f->cls && built_in(f) && !f->c_runtime && !c.cls.starts_with("std")) {
            if (StringView pub = cxx_public_function(c.member); !pub.empty()) c.member = String(pub);
            if (!c.member.starts_with("__ftl_")) c.cls = c.cls.empty() ? String("std") : "std::" + c.cls;
        }
        c.std = c.cls == "std" || c.cls.starts_with("std::");
        c.method = f->cls && !f->is_static;
        c.sret = f->hidden - (c.method ? 1 : 0);
        c.op = cxx_operator(c.member);
        c.op_assign = c.op == CxxOp::Assign;
        c.dtor = c.member.starts_with("~");
        c.ctor = f->is_ctor;
        // The built-in library counts its lines from 1, as the unit does.
        c.system = f->c_runtime || !f->loc.line || built_in(f) || (f->cls && f->cls->sd && !f->cls->sd->is_closure && built_in(f->cls->sd)) || diag_line_in_system_header(f->loc.line);
        // An algorithm of std::ranges is an object of a class with its name in it, or '__ranges_' and the name.
        const StringView range = cxx_range_algorithm(c.cls, c.member), does = range.empty() ? StringView(c.member) : range;
        const bool front_end = c.member.starts_with("__ftl_");
        c.ranges = !range.empty();
        if (c.std || front_end || (c.system && c.cls.empty())) c.acts = cxx_lib_acts(c.method && !c.ranges ? StringView(c.cls).substr(min(c.cls.size(), usize(5))) : StringView(), does);
        else if (c.system && !f->cls && cxx_vouched_namespace(c.cls)) c.acts = cxx_lib_acts(c.cls, does);
        c.facts = cxx_unit.fn(f->loc);
        if (auto n = cxx_unit.noted.find(c.cls.empty() ? c.member : c.cls + "::" + c.member); c.system && n != cxx_unit.noted.end()) {
            both.push_back(std::make_unique<CxxFnFacts>(c.facts ? *c.facts : CxxFnFacts()));
            both.back()->add(n->second);
            c.facts = both.back().get();
        }
        const CxxClass* k = f->cls && f->cls->sd ? &cls(on ? on : f->cls->sd) : nullptr;
        c.unsafe = (c.facts && c.facts->unsafe) || (k && k->unsafe);
        if (c.facts && (c.std || c.system)) c.effect = c.facts->effect; // of code that is checked, its body says it
        if (k && k->lib && c.effect == CxxEffect::Unknown)
            if (auto m = k->lib->members.find(interner().intern(c.member)); m != k->lib->members.end()) c.effect = m->second;
        if (strict_dump) std::printf("callee %s :: %s effect=%d facts=%d\n", c.cls.c_str(), c.member.c_str(), int(c.effect), bool(c.facts));
        return callees[{f, on}] = std::move(c);
    }
    // A method of a described library class that its description leaves out.
    static bool unknown_member(const CxxCallee& c, const CxxClass* on) {
        return c.std && on && !c.ctor && !c.dtor && c.op == CxxOp::None && c.effect == CxxEffect::Unknown && on->lib && !(on->facts && on->facts->unsafe) && !on->lib->members.empty();
    }
    // A method written for const and non-const objects alike hands out a reference and changes nothing.
    static bool const_twin(const Func* f) {
        return std::ranges::any_of(f->cls->sd->methods, [&](const Func* m) {
            return m != f && m->method == f->method && m->const_method && m->ty->params.size() - usize(m->hidden) == f->ty->params.size() - usize(f->hidden);
        });
    }
    // Whether a method f overrides says its result may be empty.
    bool overrides_nullable(const Func* f, const Type* in = nullptr) {
        if (!f->cls || !f->is_virtual) return false;
        for (const BaseSpec& b : (in ? in : f->cls)->sd->bases) {
            if (!b.ty || !b.ty->sd) continue;
            for (const Func* m : b.ty->sd->methods)
                if (m->method == f->method && callee(m).facts && callee(m).facts->nullable) return true;
            if (overrides_nullable(f, b.ty)) return true;
        }
        return false;
    }
    // Where parameter i of the function is written: facts know it for annotated functions, the tokens for the others.
    SrcLoc param_loc(const Func* fn, const CxxFnFacts* facts, usize i) {
        if (facts) return i < facts->param_locs.size() ? facts->param_locs[i] : fn->loc;
        const auto& t = p.toks_;
        usize k = cxx_token(t, p.user_start_, fn->loc);
        while (k && k < t.size() && t[k].kind != Tok::LParen && t[k].kind != Tok::Semi) ++k;
        if (!k || k >= t.size() || t[k].kind != Tok::LParen) return fn->loc;
        SrcLoc at = fn->loc;
        int depth = 0, angles = 0;
        for (++k; k < t.size(); ++k) {
            const Tok w = t[k].kind;
            if (!depth && !angles && (w == Tok::Comma || w == Tok::RParen)) {
                if (!i-- || w == Tok::RParen) return at;
                continue;
            }
            depth += (w == Tok::LParen || w == Tok::LBrace || w == Tok::LBrack) - (w == Tok::RParen || w == Tok::RBrace || w == Tok::RBrack);
            angles += w == Tok::Lt ? 1 : w == Tok::Gt ? -1 : w == Tok::Shr && angles ? -min(angles, 2) : 0;
            if (w == Tok::Ident && !depth && !angles) at = t[k].loc();
        }
        return fn->loc;
    }
    const Func* call_operator(const StructDef* sd, int depth = 0) {
        for (const Func* m : sd->methods)
            if (cxx_operator(interner().name(m->method)) == CxxOp::Call) return m;
        for (const BaseSpec& b : sd->bases)
            if (const Func* m = b.ty && b.ty->sd && depth < 64 ? call_operator(b.ty->sd, depth + 1) : nullptr) return m;
        return nullptr;
    }
    // Whether a generic lambda can write through one of two or more elements it is given. It has no types before the library
    // calls it, so its parameters are read as they are written.
    bool generic_writes(const StructDef* sd, bool element_writes) const {
        const auto g = p.generic_lambdas_.find(const_cast<StructDef*>(sd));
        if (g == p.generic_lambdas_.end()) return false;
        int depth = 0, commas = 0;
        bool fixed = false, refers = false, writes = false;
        for (usize i = g->second->param_pos; i < p.toks_.size(); ++i) {
            const Tok k = p.toks_[i].kind;
            if (k == Tok::LParen || k == Tok::LBrace) ++depth;
            const bool closes = k == Tok::RParen || k == Tok::RBrace;
            if (depth == 1 && (k == Tok::Comma || closes)) writes |= refers ? !fixed : element_writes, commas += k == Tok::Comma, fixed = refers = false;
            fixed |= k == Tok::KwConst, refers |= k == Tok::Amp || k == Tok::AmpAmp;
            if (closes && !--depth) break;
        }
        return commas && writes;
    }
    // The signature a std::function is called with, or a class that converts to a function pointer; null for any other.
    const Type* wrapped(const Type* t) {
        if (is(t, CxxIs::Function)) return t->base && t->base->kind == TypeKind::Func ? t->base : nullptr;
        if (!t->is_struct() || !t->sd || t->sd->is_closure) return nullptr;
        for (const Func* m : t->sd->methods)
            if (const Type* to = bare(m->ty->base); interner().name(m->method).starts_with("operator ") && to->kind == TypeKind::Ptr && to->base->kind == TypeKind::Func) return to->base;
        for (const BaseSpec& b : t->sd->bases)
            if (const Type* sig = b.ty ? wrapped(bare(b.ty)) : nullptr) return sig;
        return nullptr;
    }
    // A library class made for a function that can write through one of the two elements it is given to compare.
    bool compares_writing(const Type* t) {
        return any_part(t, [&](const Type* t, const CxxClass& k) {
            if (k.std && !k.is(CxxIs::Function)) return Look;
            const Func* g = k.std ? nullptr : call_operator(t->sd);
            if (!g || g->ty->params.size() < usize(g->hidden) + 2) return No;
            for (usize i = g->hidden; i < g->ty->params.size(); ++i)
                if (param_writes(g, i)) return Yes;
            return No;
        });
    }
    // Whether an object made from a 'from' would refer to a temporary: its constructor keeps a reference to another type.
    bool keeps_converted(const Type* to, const Type* from) {
        const CxxClass* k = cls(to);
        return k && !k->std && k->borrows && bare(to)->sd != bare(from)->sd && std::ranges::any_of(bare(to)->sd->methods, [&](const Func* m) {
            if (!m->is_ctor || m->ty->params.size() != usize(m->hidden) + 1) return false;
            const Type* x = m->ty->params.back();
            return x->kind == TypeKind::Ref && !x->copy_in && bare(x->base) != bare(from) && bare(x->base)->sd != bare(to)->sd && !(pointee(x)->is_struct() && bare(from)->is_struct());
        });
    }
    // Whether a reference to a 'to' can refer to a part of this. What a pointer or view in it is to is not a part.
    bool leads_to(const Type* t, const Type* to) {
        const Type* one = pointee(to);
        if (to->kind != TypeKind::Ref || !one->is_struct() || pointee(t)->sd == one->sd || !cls(pointee(t)) || borrows(pointee(t)) || cls(one)->borrows) return true;
        return any_part(pointee(t), [&](const Type* p, const CxxClass& k) { return p->sd == one->sd || k.unsafe || k.is(CxxIs::Erased, CxxIs::Function) ? Yes : Look; });
    }
    // Moving such an element over another leaves two that can write to, and free, the same memory.
    bool writes_to_owner(const Type* t) { return is(t, CxxIs::Span) && writes(t) && owns(element_of(t)); }
    // The function that runs when the library calls this argument, if it is one.
    const Func* called(const Expr* e, const Type* t) {
        while ((e->kind == ExprKind::Cast || e->kind == ExprKind::AddrOf || e->kind == ExprKind::Deref || e->kind == ExprKind::Comma) && e->a) e = e->kind == ExprKind::Comma ? e->b : e->a;
        if (e->kind == ExprKind::FuncRef) return e->fn;
        t = pointee(t);
        return t->is_struct() && t->sd ? call_operator(t->sd) : nullptr;
    }
    bool type_writes(const Type* q) { return q->kind == TypeKind::Ref && !q->copy_in ? (!q->rref && !is_const(q->base) && !q->const_pointee && !(q->pcv & 1)) || writes(q->base) : writes(q->copy_in ? q->base : q); }
    // Whether what the library calls through this argument can change what it is handed. A generic lambda has no one signature.
    // 'borrows_too' asks for one that can leave a borrow in what it is handed.
    bool called_writes(const Expr* e, const Type* t, bool borrows_too = false) {
        const Func* g = called(e, t);
        t = pointee(t);
        if (t->kind == TypeKind::Ptr) t = bare(t->base);
        const CxxClass* k = cls(t);
        if (k && k->std && !k->is(CxxIs::Function)) return false;
        if (const Type* sig = wrapped(t)) t = sig, g = nullptr;
        const auto stores = [&](const Type* q) { return !borrows_too || borrows(pointee(q)); };
        if (!g && t->kind == TypeKind::Func) return std::ranges::any_of(t->params, [&](const Type* q) { return type_writes(q) && stores(q); });
        if (!g) return k && (k->closure || k->std);
        // What a std::function holds is not known, only the signature it is called with.
        for (usize j = g->hidden; j < g->ty->params.size(); ++j)
            if (const Type* q = g->ty->params[j]; !(q->copy_in && !borrows(pointee(q))) && (param_writes(g, j) || (!borrows_too && type_writes(q))) && stores(q)) return true;
        return false;
    }
    // Whether f may write through its parameter i (counting hidden ones).
    bool param_writes(const Func* f, usize i) {
        const Type* t = f->ty->params[i];
        if (t->kind != TypeKind::Ref && t->kind != TypeKind::Ptr) return writes(t);
        if (t->copy_in) return writes(t->base);
        const u8 cv = f->param_cv.size() == f->ty->params.size() ? f->param_cv[i] : 0;
        if (const CxxCallee& c = callee(f); c.std && c.op_assign && i && !t->rref) return false; // o = x copies x, also as an 'U&&'
        return !(is_const(t->base) || (t->pcv & 1) || t->const_pointee || (cv & (t->kind == TypeKind::Ref ? Var::obj_const : Var::pointee_const)));
    }
};

// ---- The state at one point of a body

// A place: a variable, then fields (their offsets), what an owner holds, or
// what a reference parameter refers to.
struct CxxPlace {
    static constexpr u32 elem = ~0u, target = ~0u - 1, inside = ~0u - 2; // inside: anywhere in it, at any depth
    const Var* root = nullptr;
    Vec<u32> path;
    bool operator==(const CxxPlace&) const = default;
    bool operator<(const CxxPlace& o) const { return root != o.root ? root < o.root : path < o.path; }
    CxxPlace step(u32 s) const {
        CxxPlace r = *this;
        if (r.path.size() < 8 && !(s == elem && inner_elem())) r.path.push_back(s);
        return r;
    }
    // Three elements deep, a place also stands for everything deeper: what a call returned from inside
    // what a call returned would otherwise be a new place each time a loop goes round.
    bool inner_elem() const { return path.size() >= 3 && std::all_of(path.end() - 3, path.end(), any_elem); }
    bool cut_short() const { return path.size() >= 8 || inner_elem() || std::ranges::contains(path, inside); }
    // Whether it may be part of o, given that what is past the end of a place cut short is not known.
    bool maybe_within(const CxxPlace& o) const {
        return within(o) || (cut_short() && root == o.root && path.size() < o.path.size() && std::equal(path.begin(), path.end(), o.path.begin(), meets));
    }
    // The element a range-for visits in this pass, and those of the passes before it, which are other elements.
    static constexpr u32 passes = 0xC0000000u;
    static u32 pass(u32 id) { return passes | id * 2; }
    static u32 earlier(u32 id) { return pass(id) + 1; }
    static bool any_elem(u32 s) { return s >= passes && s != target; }
    static bool meets(u32 a, u32 b) {
        if (a == b) return true;
        if (a == inside || b == inside) return a != target && b != target;
        return any_elem(a) && any_elem(b) && (a ^ b) != 1;
    }
    bool within(const CxxPlace& o) const {
        return root == o.root && path.size() >= o.path.size() && std::equal(o.path.begin(), o.path.end(), path.begin(), meets);
    }
    // Whether it is storage that o manages, not part of o itself.
    bool held_by(const CxxPlace& o) const {
        // What a call found inside an object may be the object itself.
        if (!o.path.empty() && o.path.back() == inside) {
            CxxPlace whole = o;
            whole.path.pop_back();
            return held_by(whole);
        }
        return maybe_within(o) && (cut_short() || std::any_of(path.begin() + isize(o.path.size()), path.end(), any_elem));
    }
    bool from_caller() const { return !path.empty() && path[0] == target; }
};

struct CxxLoan {
    CxxPlace place;
    SrcLoc at;
    bool iter = false;  // an iterator, which ends when elements are added
    bool writes = true; // what it points to can change through it
    u8 frozen = 0;      // reached through 1: a const unique_ptr, 2: a shared_ptr, 3: a reference already refused
    SrcLoc made{};      // where a borrow through a reference was made, for messages: two that differ only in this are the same
    bool operator==(const CxxLoan& o) const {
        return place == o.place && CxxUnit::key(at) == CxxUnit::key(o.at) && iter == o.iter && writes == o.writes && frozen == o.frozen;
    }
};

enum class CxxEnd : u8 { Live, Changed, Scope, Temporary, Moved, Handler, Call };

// The call that changes an object, and the argument the object was. No function: not a call's doing.
struct CxxChanger {
    const Func* f = nullptr;
    u32 param = 0;
    bool object = false, library = false; // the object its method is called on; a function of the library
};
struct CxxHeld {
    CxxLoan loan;
    CxxEnd end = CxxEnd::Live;
    SrcLoc why{};
    SrcLoc site{}; // the call that made the view
    CxxChanger by{};
    u32 lifetime = 0; // which of its class's lifetime parameters it is held under, if one is known
    bool operator==(const CxxHeld& o) const { return loan == o.loan && end == o.end && lifetime == o.lifetime; }
};
using CxxLoans = Vec<CxxHeld>;
// What a change is made through, which it leaves valid: the reference it was read from, and the views that refer to it.
struct CxxVia {
    const Var* read = nullptr;
    const CxxLoans* views = nullptr;
    CxxVia(const Var* v = nullptr, const CxxLoans* o = nullptr) : read(v), views(o) {}
    bool spares(const Var* holder, const CxxPlace& held, const CxxPlace& changed) const {
        return views && held == changed && std::ranges::any_of(*views, [&](const CxxHeld& h) { return h.loan.place.root == holder; });
    }
};

// Set when something was left out of what is followed: the function is refused then, as nothing else would say so.
static bool cxx_gave_up = false;
static void cxx_add(CxxLoans& to, const CxxLoans& from) {
    for (const CxxHeld& h : from)
        if (!std::ranges::contains(to, h)) {
            if (to.size() >= 64) return void(cxx_gave_up = true);
            to.push_back(h);
        }
}

// Two borrows that were different can be the same once both have ended. Left twice, each round of a loop adds one more.
static void cxx_once(CxxLoans& l) {
    for (usize i = 1; i < l.size();)
        if (std::find(l.begin(), l.begin() + isize(i), l[i]) != l.begin() + isize(i)) l.erase(l.begin() + isize(i));
        else ++i;
}

struct CxxUnset {
    bool maybe = false;
    SrcLoc at{}; // the branch that leaves it unset
};

// For __bounds_proven: what tests have shown of how long containers are.
struct CxxSizes {
    OrderedMap<CxxPlace, i64> least;  // size() is at least this
    OrderedMap<CxxPlace, bool> asked; // empty() was false
    OrderedMap<Pair<Pair<const Var*, i64>, CxxPlace>, bool> below; // the variable plus the number is less than size()
    OrderedMap<const Var*, i64> under; // the variable is less than this
    bool operator==(const CxxSizes&) const = default;
    bool enough(const CxxPlace& x, i64 n) const {
        auto it = least.find(x);
        return it != least.end() && it->second >= n;
    }
    void at_least(const CxxPlace& x, i64 n) {
        auto [it, first] = least.try_emplace(x, n);
        if (!first) it->second = max(it->second, n);
    }
    void drop(const CxxPlace& o) {
        std::erase_if(least, [&](auto& x) { return x.first.within(o); });
        std::erase_if(asked, [&](auto& x) { return x.first.within(o); });
        std::erase_if(below, [&](auto& x) { return x.first.second.within(o) || x.first.first.first == o.root; });
        under.erase(o.root);
    }
    void drop_around(const CxxPlace& o) {
        std::erase_if(least, [&](auto& x) { return o.within(x.first); });
        std::erase_if(asked, [&](auto& x) { return o.within(x.first); });
        std::erase_if(below, [&](auto& x) { return o.within(x.first.second); });
    }
    void join(const CxxSizes& o) {
        std::erase_if(asked, [&](auto& x) { return !o.asked.contains(x.first); });
        std::erase_if(below, [&](auto& x) { return !o.below.contains(x.first); });
        std::erase_if(least, [&](auto& x) { return !o.least.contains(x.first); });
        std::erase_if(under, [&](auto& x) { return !o.under.contains(x.first); });
        for (auto& [x, n] : least) n = min(n, o.least.find(x)->second);
        for (auto& [x, n] : under) n = max(n, o.under.find(x)->second);
    }
};

struct CxxState {
    bool dead = false; // no path gets here
    bool unnamed = false; // only a value that its enum has no name for gets here
    OrderedMap<const Var*, CxxLoans> held;
    OrderedMap<CxxPlace, SrcLoc> moved;
    OrderedMap<const Var*, CxxUnset> unset;
    OrderedMap<const Var*, bool> strayed;       // iterators that may be past the end or before the start, where comparing with the end says nothing
    OrderedMap<const Var*, const Var*> walks;   // iterators made by begin() of what this variable names
    OrderedMap<const Var*, bool> in_range; // iterators of the built-in library compared with their end since they last moved
    OrderedMap<CxxPlace, bool> some; // containers of the built-in library known to hold an element
    CxxSizes sizes;
    OrderedMap<CxxPlace, u8> fill; // whether a smart pointer or optional holds something (CxxFlow::Full...)
    bool same(const CxxState& o) const {
        auto keys = [](auto& a, auto& b) {
            return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](auto& x, auto& y) { return x.first == y.first; });
        };
        // Which borrow was found first says nothing: compared in order, two rounds that only swap them never settle.
        const auto loans = [](auto& x, auto& y) {
            return x.first == y.first && x.second.size() == y.second.size() && std::ranges::all_of(x.second, [&](const CxxHeld& h) { return std::ranges::contains(y.second, h); });
        };
        return dead == o.dead && held.size() == o.held.size() && std::equal(held.begin(), held.end(), o.held.begin(), loans) && fill == o.fill && in_range == o.in_range && strayed == o.strayed && walks == o.walks && some == o.some && sizes == o.sizes && keys(moved, o.moved) && keys(unset, o.unset);
    }
    void join(const CxxState& o, SrcLoc branch = {}) {
        if (o.dead) return;
        if (dead) return void(*this = o);
        unnamed &= o.unnamed;
        for (auto& [v, l] : o.held) cxx_add(held[v], l);
        std::erase_if(in_range, [&](auto& x) { return !o.in_range.contains(x.first); });
        for (auto& [v, yes] : o.strayed) strayed[v] = true;
        std::erase_if(walks, [&](auto& x) { auto it = o.walks.find(x.first); return it == o.walks.end() || it->second != x.second; });
        std::erase_if(some, [&](auto& x) { return !o.some.contains(x.first); });
        sizes.join(o.sizes);
        moved.insert(o.moved.begin(), o.moved.end());
        // What only one side knows to be full goes back to what the declaration says.
        for (auto it = fill.begin(); it != fill.end();) {
            auto y = o.fill.find(it->first);
            if (y == o.fill.end() && it->second == 1) it = fill.erase(it);
            else it->second = y == o.fill.end() ? u8(3) : it->second == y->second ? it->second : max(min(it->second, u8(3)), min(y->second, u8(3))), ++it;
        }
        for (auto& [x, f] : o.fill)
            if (f != 1 && !fill.contains(x)) fill[x] = 3;
        for (auto& [v, u] : unset)
            if (!o.unset.contains(v) && !u.maybe) u = {true, u.at.line ? u.at : branch};
        for (auto& [v, u] : o.unset)
            if (!unset.contains(v)) unset[v] = u.maybe ? u : CxxUnset{true, u.at.line ? u.at : branch};
    }
};

struct CxxValue {
    CxxLoans loans;
    const Var* via = nullptr; // the reference it was read from
};

// One call: what is called, on what, and what its arguments borrow once they are evaluated.
struct CxxSite {
    const Expr* e;
    const Func* f;
    const CxxCallee& c;
    const CxxClass* obj; // the class it is called on
    usize self, first, n; // where the object is in the arguments, the first after it, and how many have a parameter
    bool replaces = false; // the object is given a new value
    Vec<CxxValue> a;
    Vec<CxxLoans> direct, inner; // of each argument: the object it refers to, and what that borrows
    const CxxClass* cls(CxxTypes& ty, usize i) const { return c.on && c.method && i == self ? obj : ty.arg_class(f->ty->params[i], e->args()[i]); }
};
inline CxxSite CxxTypes::site(const Expr* e) {
    const Func* f = e->fn;
    const CxxCallee& c = callee(f, e);
    const usize self = usize(max(c.sret, 0));
    return {e, f, c, !c.method ? nullptr : c.on ? &cls(c.on) : cls(bare(f->cls)), self, self + c.method, min(e->args().size(), f->ty->params.size()), false, {}, {}, {}};
}

struct CxxFlow {
    Parser& p;
    const Func* fn;
    CxxTypes& ty;
    CxxState st;
    struct Exits {
        usize depth; // how many scopes there are around the loop or switch
        CxxState brk{true}, cont{true};
        const CxxState* entry = nullptr; // of a switch: what holds where it chooses a case
        usize cases = 0;                 // ... and how many have been reached
    };
    Vec<Exits*> loops;
    Vec<CxxState*> tries;
    Vec<Vec<const Var*>> scopes;
    UnorderedSet<u32> reported;
    const Var* ret = nullptr;
    const Var* frame = nullptr; // a coroutine's parameters, which live in it
    const Var* extended = nullptr;
    SrcLoc now{};  // the statement being followed
    SrcLoc seen{}; // the last expression of it looked at

    // The variable e names. A range-for's iterators are built by begin() and end() in place, under a second name for the same variable.
    static const Var* var_of(const Expr* e) {
        const Var* v = e->var;
        while (v->alias && v->alias->is_temp) v = v->alias;
        return v;
    }
    void report(SrcLoc at, const CxxSays& s) { report(at, s.code, s.text); }
    // Another place an error shows, and what happens there.
    struct Also {
        SrcLoc at;
        const char* what;
    };
    UnorderedSet<u64> lent_at; // where the parameters are that borrow
    SrcLoc written(SrcLoc at) const { return cxx_unit.sites.contains(CxxUnit::key(at)) ? at : now; } // code the front end made has no place of its own
    void report(const CxxLoan& l, int code, const String& text, InitList<Also> also = {}, const String& help = {}) { report(l.at, code, text, also, &l, help); }
    void report(SrcLoc at, int code, const String& text, InitList<Also> also = {}, const CxxLoan* borrowed = nullptr, const String& help = {}) {
        at = written(at);
        // The caller made a parameter's borrow, so the error is where it is borrowed again, or used.
        const SrcLoc borrow = at;
        if (borrowed && lent_at.contains(CxxUnit::key(at))) at = written(borrowed->made.line ? borrowed->made : seen);
        if (strict_dump && !reported_off) std::printf("  report %d:%d%s: %s\n", int(file_line(at.line)), int(at.col), cxx_unit.sites.contains(CxxUnit::key(at)) ? "" : " (not the unit's)", text.c_str());
        if (reported_off || !cxx_unit.sites.contains(CxxUnit::key(borrow)) || cxx_unit.in_unsafe(borrow) || !reported.insert(borrow.line).second) return;
        const auto show = [&](const Also& x) {
            if (const usize k = cxx_token(p.toks_, p.user_start_, x.at); k && CxxUnit::key(x.at) != CxxUnit::key(at)) diag_secondary(x.at, p.tokens_len(k, k), "{}", x.what);
        };
        if (borrowed) show({borrow, "given to the function here"}), p.strict_cxx_told_.insert(CxxUnit::key(at));
        for (const Also& x : also) show(x);
        if (!help.empty()) diag_help("{}", help);
        cxx_error(at, code, text);
    }
    static String name(const Var* v) { return by_capture(v) ? String("what this lambda captured") : v && v->name && !v->is_temp ? "'" + String(interner().name(v->name)) + "'" : String("a temporary"); }

    // ---- Borrows

    // What v borrows, as it is now.
    CxxLoans held(const Var* v) const {
        auto it = st.held.find(v);
        return it == st.held.end() ? CxxLoans() : it->second;
    }
    // Borrows of what these objects hold.
    static CxxLoans stepped(CxxLoans l, u32 step = CxxPlace::elem) {
        CxxLoans out;
        for (CxxHeld& h : l) h.loan.place = h.loan.place.step(step), cxx_add(out, {h});
        return out;
    }
    void use(const CxxLoans& l) {
        for (const CxxHeld& h : l) {
            if (h.end == CxxEnd::Live || ty.holds_pmr(h.loan.place.root->ty)) continue; // the second is refused where it is declared
            const String what = name(h.loan.place.root);
            const Also used{written(seen), "used here"};
            switch (h.end) {
                case CxxEnd::Scope: report(h.loan, 215, what + " is destroyed while this borrow of it is still used: declare it before what borrows it, or copy the value", {{end_of(h.loan.place.root), "destroyed here"}, used}); break;
                case CxxEnd::Temporary: report(h.loan, 215, "this borrows a temporary, which is destroyed at the end of the statement: keep it in a variable first", {used}); break;
                case CxxEnd::Call: report(h.loan, 215, "this argument is copied for the call, and what was lent from the copy is still used after it: pass a reference to an object that lives longer", {used}); break;
                case CxxEnd::Moved: report(h.loan, 4, "this borrows " + what + ", which is moved before the borrow is last used: take the borrow after the move", {{h.why, "moved here"}, used}); break;
                case CxxEnd::Handler: report(h.loan, 215, "this borrow is taken inside a try block, and the handler may run after what it points to is gone: take it again in the handler", {used}); break;
                default: changed(h, what, used);
            }
        }
    }
    CxxChanger changer; // of the call whose changes are being made
    // Says what changes the object, or may, and how to say that it does not where a function of the program may not need to.
    void changed(const CxxHeld& h, const String& what, const Also& used) {
        const Func* f = h.by.library ? nullptr : h.by.f;
        const CxxClass* on = f && f->cls ? ty.cls(f->cls) : nullptr;
        String change = " changes", why, help, other = "take the borrow after the change, or copy the value";
        if (on && on->closure) {
            change = " can change", why = ": this lambda may change it";
        } else if (f && f->name) {
            const String name = "'" + String(interner().name(f->name)) + "'";
            const Type* to = CxxTypes::pointee(f->ty->params[h.by.param]);
            const CxxClass* k = to ? ty.cls(to) : nullptr;
            change = " can change";
            if (h.by.object) {
                why = ": " + name + " is not a const method", help = "declare " + name + " const if it changes nothing, ";
            } else if (!ty.param_writes(f, h.by.param)) {
                // Const stops at the reference or pointer that a view holds.
                why = ": " + name + " is given a view of it that can write";
            } else {
                why = ": it is passed to " + name + " by non-const " + (f->ty->params[h.by.param]->kind == TypeKind::Ref ? "reference" : "pointer");
                if (to && !(k && k->view)) help = "if " + name + " only reads it, take 'const " + display(to) + (f->ty->params[h.by.param]->kind == TypeKind::Ref ? "&'" : "*'") + "; ";
                // The elements are in one block of memory, which a span covers.
                if (const Type* e = k && !k->view && k->is(CxxIs::Counted) ? CxxTypes::element_of(to) : nullptr; e && e != to) help += "if it only changes elements, take 'std::span<" + display(e) + ">'; ";
            }
        } else if (const String name = called_at(h.why); !name.empty()) {
            why = ": '" + name + "' may move or free what it holds";
        }
        report(h.loan, 4, what + change + " before this borrow of it is last used" + why, {{h.why, f ? "may change it here" : "changed here"}, used}, help.empty() ? other : help + "or " + other);
    }
    // The name before the arguments of the call that is at a place: the front end calls some of the library by itself, and then only the text has it.
    String called_at(SrcLoc at) const {
        const auto& t = p.toks_;
        usize k = cxx_token(t, p.user_start_, at);
        if (!k) return {};
        if (t[k].kind == Tok::Dot || t[k].kind == Tok::Arrow) k += 2;
        return k < t.size() && t[k].kind == Tok::LParen && t[k - 1].kind == Tok::Ident ? String(interner().name(t[k - 1].sym)) : String();
    }
    // The '}' that ends the life of a variable.
    SrcLoc end_of(const Var* v) const {
        const usize k = cxx_token(p.toks_, p.user_start_, v->loc), open = k ? p.enclosing_open(k, p.user_start_) : SIZE_MAX;
        if (open == SIZE_MAX || p.toks_[open].kind != Tok::LBrace) return {};
        const usize close = p.closer(open);
        return close < p.toks_.size() ? p.toks_[close].loc() : SrcLoc{};
    }
    // Once a container has changed, an element found before is not known to be another one than a loop is at now.
    static CxxPlace unplaced(CxxPlace x) {
        for (u32& s : x.path)
            if (CxxPlace::any_elem(s) && s < CxxPlace::inside) s = CxxPlace::elem;
        return x;
    }
    void end(const std::function<bool(const CxxLoan&)>& which, CxxEnd how, SrcLoc at, CxxVia via = {}, const CxxPlace& changed = {}) {
        at = written(at);
        for (auto& [v, l] : st.held) {
            if (via.read && v == via.read) continue;
            bool any = false;
            for (CxxHeld& h : l)
                if (h.end == CxxEnd::Live && which(h.loan) && !via.spares(v, h.loan.place, changed)) h.end = how, h.why = at, h.by = changer, h.loan.place = unplaced(h.loan.place), any = true;
            if (any) cxx_once(l);
        }
    }
    // The places a write to o may reach: two iterators of one type that the caller gave may be to one element.
    Vec<CxxPlace> aliases(const CxxPlace& o) {
        Vec<CxxPlace> r{o};
        if (!o.from_caller() || !std::ranges::contains(fn->params, o.root) || !iterator(CxxTypes::pointee(o.root->ty))) return r;
        for (const Var* v : fn->params)
            if (v && v != o.root && iterator(CxxTypes::pointee(v->ty)) && CxxTypes::pointee(v->ty)->sd == CxxTypes::pointee(o.root->ty)->sd) r.push_back({v, o.path});
        return r;
    }
    // A write that may free or move what o manages.
    void change(const CxxPlace& o, SrcLoc at, bool elements = true, CxxVia via = {}) {
        for (const CxxPlace& x : aliases(o)) change_at(x, at, elements, via);
    }
    void change_at(const CxxPlace& o, SrcLoc at, bool elements, CxxVia via) {
        if (o.path.empty()) st.in_range.erase(o.root);
        std::erase_if(st.some, [&](auto& x) { return x.first.maybe_within(o); });
        st.sizes.drop(o);
        end([&](const CxxLoan& l) { return ((l.place.held_by(o) && (elements || l.iter)) || from_method(l.place, o)) && !stays(l.place, o); }, CxxEnd::Changed, at, via, o);
    }
    // A mutex that is a member of o cannot be moved or given another value, so a lock on it stays good while o changes.
    bool stays(const CxxPlace& l, const CxxPlace& o) {
        if (l.path.size() < o.path.size()) return false;
        const Type* t = CxxTypes::pointee(l.root->ty);
        bool in = o.path.empty() || (o.path.size() == 1 && o.path[0] == CxxPlace::target);
        for (usize i = 0; i < l.path.size(); ++i) {
            if (l.path[i] == CxxPlace::target && !i) continue;
            if (!t || !t->is_struct() || ty.mutex(t)) return in && t && ty.mutex(t);
            if (l.path[i] >= CxxPlace::passes) return false;
            const CxxFieldAt m = ty.field_at(t->sd, l.path[i]);
            t = m ? CxxTypes::bare(m->ty) : nullptr;
            in |= i + 1 >= o.path.size();
        }
        return in && t && ty.mutex(t);
    }
    // What a method of an object returned may be in any field, and o is, or is part of, one of them.
    static bool from_method(const CxxPlace& l, const CxxPlace& o) {
        if (l.root != o.root) return false;
        for (usize i = 0; i < min(l.path.size(), o.path.size()); ++i) {
            if (l.path[i] == CxxPlace::elem && o.path[i] < CxxPlace::passes) return true;
            if (!CxxPlace::meets(l.path[i], o.path[i])) return false;
        }
        return false;
    }
    // std::get<I>(v) has checked which value the variant v holds. Whoever is given it to write to may change all of v.
    void alternative(const Expr* check) {
        const Expr* v = strip(check->a->a);
        while (v->kind == ExprKind::Member || v->kind == ExprKind::Cast) v = strip(v->a);
        if (!CxxTypes::is_const(v->ty))
            for (const CxxPlace& x : places(v)) change(x, check->loc);
    }
    // '(..., a)' is what an assignment to all of the std::array a becomes, which gives each element a new value.
    void all_assigned(const Expr* e) {
        const Expr* a = strip(e->b);
        if (!ty.is(a->ty, CxxIs::Array) || !a->is_lvalue()) return;
        const Vec<CxxPlace> whole = places(a);
        bool parts = false;
        cxx_each(e->a, [&](const Expr* x) { parts |= x->kind == ExprKind::Member && ty.is(x->a->ty, CxxIs::Array) && x->a->is_lvalue() && places(x->a) == whole; });
        for (const CxxPlace& x : whole)
            if (parts) replaced(x, e->loc);
    }
    // A new value for all of an object whose elements are its fields.
    void replaced(const CxxPlace& to, SrcLoc at, CxxVia via = {}) {
        for (const CxxPlace& o : aliases(to))
            end([&](const CxxLoan& l) { return l.place.held_by(o) || (l.place.path.size() > o.path.size() && l.place.within(o)); }, CxxEnd::Changed, at, via, o);
    }

    // ---- Expressions

    // An operand that has been evaluated waits while those after it run, and is used once they have: what they change shows then.
    struct Waits {
        CxxFlow& f;
        usize first = f.waiting_now;
        explicit Waits(CxxFlow& flow) : f(flow) {}
        void add(const CxxLoans& l) {
            if (l.empty()) return;
            if (f.waiting_now == f.waiting.size()) {
                f.waiting.push_back(std::make_unique<Var>());
                f.waiting.back()->is_temp = 1, f.waiting.back()->ty = int_type;
            }
            f.st.held[f.waiting[f.waiting_now++].get()] = l;
        }
        void done() {
            while (f.waiting_now > first) {
                const Var* w = f.waiting[--f.waiting_now].get();
                f.use(f.held(w)), f.st.held.erase(w);
            }
        }
    };
    Vec<std::unique_ptr<Var>> waiting; // one for each operand that waits, used again by later ones
    usize waiting_now = 0;
    // Whether evaluating e can change anything: a name or a number cannot.
    static bool runs(const Expr* e) {
        e = strip(e);
        while (e->kind == ExprKind::AddrOf || e->kind == ExprKind::Member) e = strip(e->a);
        return e->kind != ExprKind::Var && e->kind != ExprKind::Int && e->kind != ExprKind::Float && e->kind != ExprKind::Str && e->kind != ExprKind::FuncRef;
    }
    // How many of these come before the last that can change anything.
    static usize before_last(const Vec<Expr*>& args) {
        usize n = args.size();
        while (n && !runs(args[n - 1])) --n;
        return n ? n - 1 : 0;
    }

    // Looks at what e does, with no report and no change to what is known.
    auto quietly(auto look) {
        CxxState keep = st;
        const bool was = reported_off;
        reported_off = true;
        const usize g = giving.size();
        auto v = look();
        giving.resize(min(g, giving.size()));
        reported_off = was;
        st = std::move(keep);
        return v;
    }
    static bool is_local(const Var* v) { return v && !v->global && !v->tls; }
    // A local reference through which a view could be made to point at something shorter-lived: to a view, or to an optional of one.
    bool repoints(const Var* v) {
        if (!is_local(v) || v->is_temp || v->ty->kind != TypeKind::Ref || v->ty->rref || CxxTypes::is_const(v->ty->base) || std::ranges::contains(fn->params, v)) return false;
        const CxxClass* k = ty.cls(CxxTypes::pointee(v->ty));
        return k && k->std && k->borrows && (k->view || (k->is(CxxIs::Fallible) && k->is(CxxIs::Single)));
    }
    // The variable whose element an lvalue is: 'r' in '*std::move(r)' and 'r.value()'.
    const Var* element_of(const Expr* e) {
        bool called = false;
        for (;;) {
            e = strip(e);
            if (e->kind == ExprKind::Var) return called ? e->var : nullptr;
            if (e->kind == ExprKind::Call && e->fn) {
                const usize self = usize(max(ty.callee(e->fn, e).sret, 0));
                if (self >= e->args().size()) return nullptr;
                called = true, e = e->args()[self];
            } else if (e->kind == ExprKind::Comma) e = e->b;
            else if (e->kind == ExprKind::Deref || e->kind == ExprKind::AddrOf) e = e->a;
            else return nullptr;
        }
    }
    UnorderedSet<const Var*> caught; // references to a caught exception, which is destroyed when the handler ends
    bool copy_param(const Var* v) const { return v->ty->kind == TypeKind::Ref && (v->ty->copy_in || caught.contains(v)); }

    // The places an lvalue may name.
    Vec<CxxPlace> places(const Expr* e, CxxLoans* through = nullptr, const Var** via = nullptr) {
        prove(e);
        switch (e->kind) {
            case ExprKind::Var:
                return {{var_of(e), {}}};
            case ExprKind::Member: {
                if (ty.shared_base(e)) return places(e->a, through, via);
                library_field(e);
                CxxLoans from;
                Vec<CxxPlace> r = places(e->a, &from, via);
                // Other owners may change what a shared_ptr holds: only p->number and p->method() are followed.
                if (!e->ty->is_scalar() && std::ranges::any_of(from, [](const CxxHeld& h) { return h.loan.frozen == 2; })) report(e->loc, shared_changed);
                if (through) cxx_add(*through, from);
                used_up(e->a, r);
                // What a variant or function holds is destroyed when it is given another value, as an element is.
                const bool held = ty.is(e->a->ty, CxxIs::Storage) && ty.built_in(CxxTypes::bare(e->a->ty)->sd);
                for (CxxPlace& x : r) x = x.step(held ? CxxPlace::elem : u32(e->ival));
                return r;
            }
            case ExprKind::Comma: value(e->a); return places(e->b, through, via);
            case ExprKind::Cast:
                if (e->a) return places(e->a, through, via);
                return {};
            case ExprKind::Cond: {
                value(e->a);
                Vec<CxxPlace> r = places(e->b, through, via);
                for (CxxPlace& x : places(e->third(), through, via)) r.push_back(x);
                return r;
            }
            case ExprKind::Deref: {
                iterator_read(e->a, e->loc);
                pointer_read(e->a, e->loc);
                CxxValue v = value(e->a);
                use(v.loans);
                if (via) *via = v.via;
                // *p.get() is *p.
                if (const Expr* g = strip(e->a); g->kind == ExprKind::Call && g->fn && !g->args().empty() && !reported_off)
                    if (const CxxCallee& c = ty.callee(g->fn, g); c.method && c.does(CxxAct::Reaches))
                        if (const CxxClass* k = ty.cls(CxxTypes::bare(g->fn->cls)); smart(k))
                            for (const CxxHeld& h : value_quiet(g->args()[0]).loans)
                                if (fill(h.loan.place, k) >= Maybe) report(g->loc, 216, "dereferencing " + name(h.loan.place.root) + ", which may be empty here: check it first (if (p)), or give it a value");
                Vec<CxxPlace> r;
                // A parameter still refers to what the caller gave it, whatever has been stored there.
                if (const Expr* o = strip(e->a); o->kind == ExprKind::Var && std::ranges::contains(fn->params, o->var))
                    if (const auto own = std::ranges::find_if(v.loans, [&](const CxxHeld& h) { return h.loan.place == CxxPlace{o->var, {CxxPlace::target}}; }); own != v.loans.end()) v.loans = CxxLoans{*own};
                for (const CxxHeld& h : v.loans) r.push_back(h.loan.place);
                if (through) cxx_add(*through, v.loans);
                return r;
            }
            default: value(e); return {};
        }
    }
    static const Expr* strip(const Expr* e) {
        while (e->kind == ExprKind::Cast && e->a) e = e->a;
        return e;
    }
    // The object e is, or is the address of.
    static const Expr* object(const Expr* e) { return e = strip(e), e->kind == ExprKind::AddrOf ? strip(e->a) : e; }
    // What a lambda captured is borrowed where its body names it.
    static bool by_capture(const Var* v) { return v && v->name && interner().name(v->name) == "__closure"; }
    // What a lambda captured, as one object: it is in a field of the closure, or the field refers to it.
    static bool captured_whole(const CxxPlace& x) {
        const Type* t = x.root ? x.root->ty : nullptr; // or the lambda's explicit 'this' parameter
        const bool self = t && (t->kind == TypeKind::Ref || t->kind == TypeKind::Ptr) && t->base->is_struct() && t->base->sd && t->base->sd->is_closure;
        return (self || by_capture(x.root)) && (x.path.size() == 2 || (x.path.size() == 3 && x.path[2] == CxxPlace::target)) && x.path[0] == CxxPlace::target && x.path[1] < CxxPlace::passes;
    }
    // Borrows of an lvalue's place.
    CxxLoans borrow(const Expr* e, SrcLoc at, const Var** via = nullptr) {
        CxxLoans through, out;
        Vec<CxxPlace> named = places(e, &through, via);
        if (e->kind == ExprKind::Member && std::ranges::any_of(named, captured_whole)) used_up(e, named);
        for (CxxPlace& x : named) {
            CxxHeld h{{x, at}};
            h.loan.made = at;
            // A borrow through a reference is still the borrow the reference holds.
            for (const CxxHeld& t : through)
                if (x.within(t.loan.place)) h.loan.at = t.loan.place.root == frame || by_capture(t.loan.place.root) ? at : t.loan.at, h.loan.iter = t.loan.iter, h.loan.writes = t.loan.writes, h.loan.frozen = t.loan.frozen, h.end = t.end;
            if (!std::ranges::contains(out, h)) out.push_back(std::move(h));
        }
        return out;
    }
    // A borrow with a lifetime name is held by the fields annotated with that name only.
    bool apart(const CxxPlace& x, const CxxHeld& h) {
        const u32* own = h.lifetime ? field_of(x).lifetime() : nullptr;
        return own && *own != h.lifetime;
    }
    // std::move(x).f, which is also what the front end makes of moving x member by member.
    void used_up(const Expr* e, const Vec<CxxPlace>& at) {
        e = strip(e);
        if (reported_off || !CxxTypes::moved_here(e)) return;
        CxxLoans l;
        for (const CxxPlace& x : at) l.push_back({{x, e->loc}});
        moving(l, e->loc);
    }
    CxxLoans load(const Expr* e) {
        CxxLoans out, through;
        const Vec<CxxPlace> from = places(e, &through);
        used_up(e, from);
        if (strip(e)->xvalue && !CxxTypes::is_const(e->ty))
            for (const CxxHeld& h : through) frozen(h.loan, e->loc);
        for (const CxxPlace& x : from) {
            read(x, e->loc);
            if (auto it = st.held.find(x.root); it != st.held.end())
                for (const CxxHeld& h : it->second) {
                    if (apart(x, h)) continue;
                    // What a field of the caller's object refers to is apart from the object and its other fields.
                    CxxHeld y = h;
                    if (!x.path.empty()) y.lifetime = 0;
                    if (by_capture(h.loan.place.root)) y.loan.at = e->loc;
                    if (x.from_caller() && x.path.size() > 1 && h.loan.place.root == x.root && h.loan.place.path.size() == 1) y.loan.place = x.step(CxxPlace::target);
                    cxx_add(out, {y});
                }
        }
        return out;
    }
    void read(const CxxPlace& x, SrcLoc at, bool here = false) {
        if (auto it = st.unset.find(x.root); it != st.unset.end() && x.path.empty()) {
            const CxxUnset u = it->second;
            st.unset.erase(it);
            report(u.maybe && u.at.line && !here ? u.at : at, 218, name(x.root) + (u.maybe ? " is not set on every path to where it is read: give it a value where it is declared"
                                                             : " is read before it is set: give it a value where it is declared"));
        }
        for (auto& [m, loc] : st.moved)
            // What it held went along with it, and a reference into that is ended, not moved. A holder with its elements inside it still has them.
            if ((m.path.empty() || captured_whole(m)) && !(m.path.empty() && ty.is(m.root->ty, CxxIs::Inline, CxxIs::Choice, CxxIs::Fallible)) && std::ranges::any_of(x.path, CxxPlace::any_elem)) continue;
            else if (x.within(m) || m.within(x)) {
                // One std::move(x), written out as copies of the members: the name is there once.
                if (std::ranges::contains(moves, CxxUnit::key(loc)) && (CxxUnit::key(loc) == CxxUnit::key(at) || (x.root->name && !x.from_caller() && p.toks_[cxx_token(p.toks_, p.user_start_, at)].kind != Tok::Ident))) return;
                report(at, 217, name(x.root) + " was moved from and is used again: assign it a new value first, or use the object it moved to");
                st.moved.erase(m);
                break;
            }
    }

    // An empty class is copied by evaluating both sides.
    static const Expr* empty_copy(const Expr* e) {
        if (e->kind != ExprKind::Comma || !e->b->ty->is_struct() || !e->b->is_lvalue()) return nullptr;
        const bool to_temp = e->b->kind == ExprKind::Deref && e->b->a->kind == ExprKind::Var && e->b->a->var->is_temp; // one side of '?:'
        const Expr* from = e->a->kind == ExprKind::Cast && e->a->ty->kind == TypeKind::Void ? e->a->a : to_temp ? e->a : nullptr;
        return from && from->ty->is_struct() && Types::unqual(from->ty) == Types::unqual(e->b->ty) ? from : nullptr;
    }

    CxxValue value(const Expr* e) {
        CxxValue r;
        if (!e) return r;
        prove(e);
        if (!reported_off && CxxUnit::key(e->loc) >= CxxUnit::key(now) && cxx_unit.sites.contains(CxxUnit::key(e->loc))) seen = e->loc;
        if (!cxx_unit.named.empty() && !reported_off) shares(e);
        const bool made = std::exchange(referring, false);
        if (made) reference_made(e);
        switch (e->kind) {
            case ExprKind::Int: case ExprKind::Float: case ExprKind::Str: case ExprKind::FuncRef: return r;
            case ExprKind::Var: {
                const Var* v = var_of(e);
                if (CxxTypes::moved_here(e) && !reported_off) moving(CxxTypes::bare(v->ty)->kind == TypeKind::Ref && !copy_param(v) ? st.held[v] : CxxLoans{{{{v, {}}, e->loc}}}, e->loc);
                if (v == ret) return r.loans = {{{{v, {}}, e->loc}}}, r;
                if (copy_param(v)) return r.loans = {{{{v, {}}, e->loc}}}, r;
                read({v, {}}, e->loc);
                if (auto it = st.held.find(v); it != st.held.end()) {
                    r.loans = it->second;
                    // A copy of a whole object keeps what each lifetime of its class still has, and only a use of its fields asks for that.
                    if (CxxLoans l = r.loans; !v->is_temp) std::erase_if(l, [](const CxxHeld& h) { return h.lifetime; }), use(l);
                }
                r.via = v;
                return r;
            }
            case ExprKind::Member: case ExprKind::Deref: {
                if (const Expr* o = cxx_owner_word(e)) return owner_word(e, o);
                r.loans = load(e);
                if (!ty.borrows(e->ty)) r.loans.clear();
                else use(r.loans);
                return r;
            }
            case ExprKind::AddrOf: r.loans = borrow(e->a, e->loc, &r.via); return r;
            case ExprKind::Assign: return assign(e);
            case ExprKind::Comma:
                if (const Expr* from = empty_copy(e)) {
                    // The moves of a library class's parts are one move, already seen at the first part.
                    if (ty.shared_base(from) && ty.shared_base(e->b)) return r.loans = borrow(e->b, e->loc), r;
                    CxxValue v = value(from);
                    copy_fill(e->b, from);
                    store(e->b, v.loans, e->loc);
                    return value_quiet(e->b);
                }
                if (const Expr* gone = cxx_destroyed(e)) {
                    // pop_back() frees the element after it has made the vector shorter.
                    if (gone->kind != ExprKind::Var && gone->kind != ExprKind::AddrOf) value(e->a);
                    return destroy_owner(e, gone), r;
                }
                value(e->a);
                if (built_in_place(e)) copy_fill(built_at(e)->b->a, e->a->b);
                all_assigned(e);
                referring = made;
                return value(e->b);
            case ExprKind::Cond: {
                if (const Expr* o = cxx_string_data(e)) return r.loans = elements(o, e->loc), r;
                if (const Expr* gone = cxx_destroyed(e)) return destroy_owner(e, gone), r;
                CxxState f;
                condition(e->a, f);
                referring = made;
                CxxValue x = value(e->b);
                std::swap(st, f);
                referring = made;
                CxxValue y = value(e->third());
                if (const Expr* o = e->third(); o->kind == ExprKind::Call && o->fn && ty.callee(o->fn, o).does(CxxAct::Selects)) alternative(e);
                st.join(f, e->loc);
                cxx_add(x.loans, y.loans);
                return x;
            }
            case ExprKind::LogAnd: case ExprKind::LogOr: case ExprKind::LogNot: {
                CxxState f;
                condition(e, f);
                st.join(f, e->loc);
                return r;
            }
            case ExprKind::Cast: {
                referring = made;
                r = value(e->a);
                if (!ty.borrows(e->ty) && !cxx_address_word(e->ty)) r.loans.clear();
                return r;
            }
            case ExprKind::Add: case ExprKind::Sub: {
                const bool later = runs(e->b);
                const Expr *l = strip(e->a), *whole = cxx_owner_word(l) ? cxx_owner_word(l) : cxx_string_data(l);
                Waits first(*this);
                // The object that is indexed waits, and not its elements, which are found once the index is known.
                if (later && whole) first.add(borrow_quiet(whole));
                else r = value(e->a);
                if (later) first.add(r.loans);
                value(e->b), first.done();
                if (later && whole) r = value(e->a);
                if (e->kind == ExprKind::Add && cxx_address_word(e->ty)) return r;
                if (!e->ty->is_ptr() && e->ty->kind != TypeKind::Ref) r.loans.clear();
                return r;
            }
            case ExprKind::Call: {
                r = call(e);
                if (may_throw(e)) thrown(); // it may have made its changes first
                library_added(e);
                shortened(e);
                return r;
            }
            case ExprKind::PreInc: case ExprKind::PostInc: return iterator_step(e);
            case ExprKind::StmtExpr: stmt(e->body_stmt()); return r;
            case ExprKind::InitList: {
                Waits earlier(*this);
                for (const Expr* x : e->args()) {
                    const CxxLoans l = value(x).loans;
                    earlier.add(l), cxx_add(r.loans, l);
                }
                return earlier.done(), r;
            }
            case ExprKind::Syscall: // inline assembly: an operand given by address is an output, and one with '+' is read first
                for (const Expr* x : e->args()) {
                    const Expr* o = strip(x);
                    const usize at = o->kind == ExprKind::AddrOf ? cxx_token(p.toks_, p.user_start_, o->a->loc) : 0;
                    if (!at || (p.toks_[at - 2].kind == Tok::StrLit && p.lx_.strings[p.toks_[at - 2].str].contains('+'))) value(at ? o->a : x);
                    if (at && o->a->kind == ExprKind::Var) st.unset.erase(o->a->var);
                }
                return r;
            default:
                if (e->a) value(e->a);
                if (e->b) value(e->b);
                for (const Expr* x : e->args()) value(x);
                return r;
        }
    }

    static CxxLoans& read_only(CxxLoans& l) {
        for (CxxHeld& h : l) h.loan.writes = false;
        cxx_once(l);
        return l;
    }
    void set(const Var* v, CxxLoans l) {
        for (CxxHeld& h : l)
            if (!h.loan.made.line) h.loan.made = seen;
        st.in_range.erase(v), st.strayed.erase(v), st.walks.erase(v);
        std::erase_if(st.walks, [&](auto& x) { return x.second == v; });
        st.sizes.drop({v, {}});
        // An owner's size changes only through change(), which its initializer has been through.
        if (const CxxClass* k = ty.cls(v->ty); !k || !k->owner) std::erase_if(st.some, [&](auto& x) { return x.first.root == v; });
        st.unset.erase(v);
        std::erase_if(st.moved, [&](auto& m) { return m.first.root == v; });
        if (l.empty()) st.held.erase(v);
        else st.held[v] = std::move(l);
        if (const SrcLoc at = seen; v->global && st.held.contains(v))
            for (const CxxHeld& h : CxxLoans(st.held[v]))
                if (!h.loan.place.root->global) return report(at, 198, "a static variable outlives what it would borrow from here: keep a std::string, or a copy of the object");
    }
    UnorderedMap<const Var*, u32> field_from; // in a constructor, the field that borrows from a parameter
    // What a constructor keeps of its arguments: nothing tells a caller's borrows in one object apart, so each field has an
    // argument to itself, and a field with a lifetime one that the constructor says has it.
    void into_field(const CxxPlace& x, const CxxLoans& l, SrcLoc at) {
        if (!fn->is_ctor || x.path.size() < 2 || !std::ranges::contains(fn->params, x.root)) return;
        const u32* own = field_of(x).lifetime();
        for (const CxxHeld& h : l) {
            const Var* from = h.loan.place.root;
            if (!h.loan.place.from_caller() || from == x.root) continue;
            of_view(h.loan.place, at);
            if (auto [it, first] = field_from.try_emplace(from, x.path[1]); !first && it->second != x.path[1])
                report(at, 159, "two fields borrow from " + name(from) + ", and a change through one is not seen by the other: keep one, or give each its own parameter");
            const CxxFnFacts* said = cxx_unit.fn(fn->loc); // one that says nothing lends all it is given to every field
            if (own && said && !said->binds.empty() && !std::ranges::contains(said->binds, Pair<u32, u32>{*own, from->name}))
                report(at, 8, "this field has a lifetime that " + name(from) + " is not said to have: annotate the constructor with [[clang::lifetimes(name = parameter)]]");
        }
    }
    void store(const Expr* to, const CxxLoans& l, SrcLoc at) {
        to = strip(to);
        prove(to);
        if (const Var* r = ty.borrows(to->ty) ? element_of(to) : nullptr; r && repoints(r)) report(at, 149, "a view is given a new value through the reference " + name(r) + ": use the variable itself");
        if (to->kind == ExprKind::Var && !copy_param(to->var)) {
            if (const CxxClass* k = ty.cls(to->ty); k && !k->view && !k->closure && !to->var->is_temp) change({var_of(to), {}}, at);
            return set(var_of(to), l);
        }
        // Its data word is all that a view borrows with, so a new one replaces what a loop's last round left there.
        if (to->kind == ExprKind::Member && !to->ival && strip(to->a)->kind == ExprKind::Var && !copy_of_ref(strip(to->a)->var))
            if (const CxxClass* k = ty.cls(to->a->ty); k && k->std && k->view && ty.built_in(CxxTypes::bare(to->a->ty)->sd)) return set(var_of(strip(to->a)), l);
        const Var* via = nullptr;
        CxxLoans through;
        const Vec<CxxPlace> dst = places(to, &through, &via);
        written_there(through, to->ty, via, at);
        for (const CxxPlace& x : dst) {
            into_field(x, l, at);
            if (x.path.empty()) set(x.root, l);
            else {
                std::erase_if(st.moved, [&](auto& m) { return m.first.within(x); });
                if (const CxxClass* k = ty.cls(copy_param(x.root) ? x.root->ty->base : x.root->ty); !l.empty() && k && k->std && k->owner && to->ty->is_struct()) keep(x.root, l, at);
                else if (!l.empty()) cxx_add(st.held[x.root], l);
            }
            // What a view refers to is not in it, and stays when the view is given a new value.
            if (const CxxClass* k = ty.cls(to->ty); k ? !(k->std && k->view) : to->ty->is_ptr()) change(x, at, true, via);
            else st.sizes.drop(x);
        }
    }
    void copy_fill(const Expr* to, const Expr* from) {
        const CxxClass* k = ty.cls(from->ty);
        if (!smart(k) && !fallible(k)) return;
        const Expr* v = strip(from);
        while (v->kind == ExprKind::Comma) v = strip(v->b);
        if (!v->is_lvalue()) return;
        u8 s = Full;
        CxxLoans l;
        quietly([&] {
            for (const CxxPlace& x : places(v)) s = max(s, fill(x, k));
            for (const CxxPlace& x : places(to)) l.push_back({{x, to->loc}});
            return 0;
        });
        set_fill(l, k, s, to->loc, "assigning a value that may be null to");
    }
    // Whether the text a variable points to, or holds, ends in a zero: every value it is given has to. printf's arguments go through
    // temporaries. Nothing follows whose text a pointer variable has, so that has to last.
    UnorderedMap<const Var*, bool> texts;
    void note_text(const Var* v, const Expr* from) {
        const Type* t = CxxTypes::bare(v->ty);
        if (!t->is_ptr() && !(t->kind == TypeKind::Array && (CxxTypes::is_const(t->base) || v->is_const || (v->cv & (Var::obj_const | Var::pointee_const))))) return;
        const bool ends = ends_in_zero(from, !v->is_temp);
        texts.try_emplace(v, true).first->second &= ends;
    }
    bool only_read(const Var* v) {
        bool changed = false;
        cxx_each(whole, [&](const Expr* e) {
            const Expr* to = e->kind == ExprKind::AddrOf || e->kind == ExprKind::Assign || e->kind == ExprKind::PreInc || e->kind == ExprKind::PostInc ? e->a : nullptr;
            while (to && to->kind == ExprKind::Cast) to = to->a;
            changed |= to && to->kind == ExprKind::Var && to->var == v;
        });
        return !changed;
    }
    // main's argv, for as many elements as there are.
    bool main_arguments(const Expr* e, const Expr* count) {
        e = strip(e), count = strip(count);
        return CxxTypes::is_main(fn) && fn->params.size() == 2 && e->kind == ExprKind::Var && e->var == fn->params[1] && count->kind == ExprKind::Var && count->var == fn->params[0]
            && only_read(e->var) && only_read(count->var);
    }
    // One of the strings of main's argv.
    bool main_argument(const Expr* e) {
        if (e->kind != ExprKind::Deref || !e->ty->is_ptr() || !CxxTypes::is_main(fn) || fn->params.size() < 2) return false;
        e = strip(e->a);
        if (e->kind == ExprKind::Add) e = strip(e->a);
        return e->kind == ExprKind::Var && e->var == fn->params[1];
    }
    bool ends_in_zero(const Expr* e, bool lasts = false) {
        e = strip(e);
        if (lasts && (e->ty->nullp || e->kind == ExprKind::Int)) return false;
        while (e->kind == ExprKind::Comma || e->kind == ExprKind::AddrOf || (e->kind == ExprKind::Deref && e->ty->kind == TypeKind::Array)) e = strip(e->kind == ExprKind::Comma ? e->b : e->a);
        if (e->kind == ExprKind::Cond) return ends_in_zero(e->b, lasts) && ends_in_zero(e->third(), lasts);
        if (e->kind == ExprKind::Assign) return ends_in_zero(e->b, lasts);
        if (main_argument(e) || ty.ends_in_zero(e, lasts)) return true;
        auto it = e->kind == ExprKind::Var && !(lasts && e->var->ty->kind == TypeKind::Array) ? texts.find(e->var) : texts.end();
        return it != texts.end() && it->second;
    }

    CxxValue assign(const Expr* e) {
        if (e->a->kind == ExprKind::Var) note_text(e->a->var, e->b);
        if (const Expr* o = cxx_owner_word(strip(e->a))) return owner_store(e, o);
        referring = refers(e->a->ty) || (e->a->kind == ExprKind::Var && (refers(e->a->var->ty) || (e->a->var->is_temp && e->a->var->ty->is_ptr() && strip(e->b)->kind == ExprKind::Member))) || (e->a->kind == ExprKind::Member && e->a->ty->is_ptr() && ty.cls(e->a->a->ty) && ty.cls(e->a->a->ty)->closure);
        CxxValue v = value(e->b);
        if (e->a->kind == ExprKind::Var && e->a->var->is_temp) made_by[e->a->var] = e->b;
        // An element of a braced list, where the front end puts the start of the list.
        const SrcLoc at = !v.loans.empty() && v.loans.back().site.line && e->a->kind == ExprKind::Deref ? v.loans.back().site : e->loc;
        // std::swap of two containers: '*a = *b' through temporaries.
        const auto through_temp = [](const Expr* x) { x = strip(x); return x->kind == ExprKind::Deref && strip(x->a)->kind == ExprKind::Var && strip(x->a)->var->is_temp; };
        if (const CxxClass* k = ty.cls(e->a->ty); k && k->std && k->owner && k->borrows && k->writes && !reported_off && through_temp(e->a) && through_temp(e->b))
            if (std::ranges::any_of(places(e->a), [&](const CxxPlace& x) { return clash(held(x.root), v.loans).first; })) report(e->loc, one_memory);
        if (CxxTypes::bare(e->a->ty)->is_owning()) {
            // The bits of a whole string or vector: what the old value held is gone.
            const Var* via = nullptr;
            CxxLoans through;
            for (const CxxPlace& x : places(e->a, &through, &via)) change(x, e->loc, true, via);
            for (const CxxHeld& h : through) frozen(h.loan, e->loc);
        }
        if (e->a->kind == ExprKind::Var && cxx_address_word(e->a->ty) && e->a->var->is_temp) return store(e->a, v.loans, e->loc), v;
        if (!ty.borrows(e->a->ty)) v.loans.clear();
        if (!ty.writes(e->a->ty)) read_only(v.loans);
        if (e->a->ty->is_struct()) copy_fill(e->a, e->b);
        if (e->a->kind == ExprKind::Var && e->a->ty->kind == TypeKind::Ptr) note_pointer(e->a->var, e->b);
        store(e->a, v.loans, at);
        if (const Expr* to = strip(e->a); to->kind == ExprKind::Var && !copy_param(to->var)) placed(var_of(to), e->b);
        return v;
    }
    // A lambda called where it is written, not through the variable that keeps it.
    void called_in_place(const Expr* e, const Func* f, const Expr* object) {
        const Expr* o = strip(object);
        while (o->kind == ExprKind::AddrOf || o->kind == ExprKind::Comma) o = strip(o->kind == ExprKind::Comma ? o->b : o->a);
        if (reported_off || (o->kind == ExprKind::Var && !o->var->is_temp)) return;
        if (const CxxSays* s = captures_fault(f->cls, false)) report(e->loc, *s);
    }
    // What argument i borrows, for a function of the program to pick from: a view of objects leads to what is inside them too.
    CxxLoans led_to(const CxxSite& x, usize i) {
        const CxxClass* k = x.cls(ty, i);
        const Type* one = CxxTypes::element_of(CxxTypes::pointee(x.f->ty->params[i]));
        return !x.c.std && k && k->std && k->view && one->is_struct() ? stepped(x.inner[i], CxxPlace::inside) : x.inner[i];
    }
    // What the result of a call borrows.
    CxxLoans result_borrows(const CxxSite& x) {
        auto& [e, f, c, obj, self, first, n, replaces, a, direct, inner] = x;
        CxxLoans out;
        const Type* rt = f->ty->base;
        const bool ref_result = !c.ctor && (rt->kind == TypeKind::Ref || rt->kind == TypeKind::Ptr);
        if (!(c.ctor ? obj && obj->borrows : ty.borrows(rt))) return out;
        const bool result_writes = c.ctor ? obj->writes : ty.writes(rt);
        // Nothing says what a member of such a class gives back.
        if (obj && obj->keeps_all && !c.op_assign && !(c.ctor && first < n && x.cls(ty, first) == obj && !ty.takes_any(CxxTypes::bare(f->cls)->sd))) {
            for (usize i = self + c.ctor; i < n; ++i) cxx_add(out, gives(x, i, CxxTypes::bare(f->cls)));
            return out;
        }
        // Nor what the constructor of a class of the program does, which the library calls. A view builds no elements.
        const Type* built = !c.std || (obj && obj->view) ? nullptr : c.ctor ? CxxTypes::element_of(CxxTypes::bare(f->cls)) : c.does(CxxAct::Makes) ? CxxTypes::constructed(f, c) : nullptr;
        if (built && (!ty.cls(built) || ty.cls(built)->std || ty.cls(built)->closure || !ty.borrows(built))) built = nullptr;
        for (usize i = self + c.ctor; i < n; ++i) {
            if (!flows(x, i) && !(built && i >= first)) continue;
            const Type* pt = f->ty->params[i];
            const CxxClass* k = x.cls(ty, i);
            // What a container's views point to is found through the container.
            const bool element = ref_result && !(k && k->view) && ty.borrows(CxxTypes::pointee(rt));
            CxxLoans in = built ? gives(x, i, built) : element ? CxxLoans() : led_to(x, i);
            // 'return *this' of a view gives the view itself.
            if (ref_result && k && k->view && CxxTypes::pointee(rt)->is_struct() && CxxTypes::pointee(rt)->sd == CxxTypes::pointee(pt)->sd && !pt->copy_in) cxx_add(in, direct[i]);
            // One number for what the class holds first is copied there, whatever else the class may hold.
            const bool number = c.ctor && CxxTypes::pointee(pt)->is_arith() && (ty.of_values(f->cls) || (c.std && n == first + 1 && obj && obj->is(CxxIs::BuildsPart) && CxxTypes::bare(CxxTypes::pointee(pt)) == CxxTypes::bare(CxxTypes::element_of(CxxTypes::bare(f->cls)))));
            // A reference to a view gives what the view points to, and the view itself only when the result refers to it.
            if (!built && !(k && k->view) && !number && (!(k && k->borrows) || ref_result || (k->owner && !(c.ctor && c.std && !obj->view && k->is(CxxIs::BuildsPart))) || (k->facts && k->facts->noted) || (k->closure && i == self)) && !(c.ctor && (k == obj || (smart(k) && smart(obj)))))
                for (CxxHeld h : direct[i]) {
                    if (CxxTypes::captures_none(pt)) continue;
                    h.loan.place = h.loan.place.step(c.std || c.system ? CxxPlace::elem : CxxPlace::inside); // the library hands out its elements, another function anything
                    h.loan.iter = c.std && iterator(rt);
                    if (i >= first && !c.std && pt->kind == TypeKind::Ref && !ty.param_writes(f, i)) h.loan.writes = false; // lent as const
                    cxx_add(in, {h});
                }
            // A view given by reference may be given back as that reference: one made for the call is gone after it.
            if (k && k->view && !c.ctor && i >= first && pt->kind == TypeKind::Ref && !pt->copy_in && !element)
                for (const CxxHeld& h : direct[i])
                    if (h.loan.place.root->is_temp && h.loan.place.path.empty()) cxx_add(in, {h});
            // What a lambda returns can point into what it captured by reference.
            if (k && k->closure && !c.std) cxx_add(in, stepped(inner[i], CxxPlace::inside));
            for (CxxHeld& h : in) {
                if (!result_writes) h.loan.writes = false;
                if (obj && c.reaches() && result_writes) {
                    if (obj->is(CxxIs::Shared) && !ty.shareable(CxxTypes::pointee(rt))) {
                        // Nothing follows what is done through a raw pointer to it, or to the whole object another owner may change.
                        const bool handed = c.does(CxxAct::Reaches), alone = !handed && sole_owner(e->args()[self]);
                        const bool whole = c.op == CxxOp::Arrow ? cxx_unit.writable.contains(CxxUnit::key(e->loc)) : !CxxTypes::pointee(rt)->is_scalar();
                        if (!alone && (handed || whole)) report(e->loc, shared_changed);
                        if (!alone) h.loan.frozen = 2;
                    }
                    if (!obj->is(CxxIs::Shared) && obj->is(CxxIs::Smart) && is_const_object(e->args()[self])) h.loan.frozen = 1;
                }
                if (!ref_result) h.site = e->loc;
                const u32 had = h.lifetime;
                for (auto& [l, from] : c.facts ? c.facts->binds : Vec<Pair<u32, u32>>())
                    if (i < first ? had ? had == from : c.facts->of_class(from) : i - first < c.facts->params.size() && c.facts->params[i - first] == from) h.lifetime = i < first && !had ? from : ref_result ? 0 : l;
            }
            // Of what the object borrows, the result gets what is borrowed for the lifetimes it names.
            if (i < first && c.facts && !c.facts->binds.empty())
                std::erase_if(in, [&](const CxxHeld& h) { return ruled_out(*c.facts, inner[i], h); });
            cxx_add(out, in);
        }
        return out;
    }

    static bool ruled_out(const CxxFnFacts& facts, const CxxLoans& object, const CxxHeld& h) {
        const auto was = std::ranges::find_if(object, [&](const CxxHeld& o) { return o.loan.place == h.loan.place && o.lifetime; });
        return was != object.end() && std::ranges::none_of(facts.binds, [&](auto& b) { return b.second == S_this || b.second == was->lifetime; });
    }

    // ---- Calls

    CxxValue call(const Expr* e) {
        CxxValue r;
        const Func* f = e->fn;
        if (!f) {
            if (e->a) value(e->a);
            for (const Expr* x : e->args()) use(value(x).loans);
            return r;
        }
        const CxxCallee& c = ty.callee(f, e);
        // The compiler's own helpers: the call that starts a coroutine, and what operations of the built-in library become.
        if (StringView w = interner().name(f->name); !f->cls && w.starts_with("__ftl_") && !w.starts_with("__ftl_own_std") && !c.std) {
            if (!w.starts_with("__ftl_co_")) return runtime_call(e, w);
            for (const Expr* x : e->args()) use(value(x).loans);
            if (w.starts_with("__ftl_co_suspend_on")) across_await();
            return r;
        }
        CxxSite x = ty.site(e);
        before(x);
        if (c.dtor && c.method && x.n) return destroy(e->args()[0], e->loc), r;
        const usize moves_from = giving.size();
        evaluate(x);
        if (may_throw(e)) thrown();
        if (c.does(CxxAct::Same) && x.a.size() == x.self + 1) {
            if (f->ty->base->kind == TypeKind::Ref && f->ty->base->rref) moving(x.a[x.self].loans, e->args()[x.self]->loc);
            taken_out(x);
            return x.a[x.self];
        }
        if (c.ctor || c.sret > 0)
            if (const Expr* o = strip(e->args()[c.ctor ? x.self : 0]); o->kind == ExprKind::AddrOf && o->a->kind == ExprKind::Var && o->a->var->is_temp) made_by[o->a->var] = e;
        changes(x);
        calls_back(x);
        fills_elements(x);
        null_arguments(x);
        checks_after(x);
        moved_on(x);
        inserting(x);
        if (c.std && !ty.unknown_member(c, x.obj)) library_overlap(x);
        else overlap(x);
        task_temporaries(x);
        if (c.std && c.ctor && x.n > x.first && iterator(CxxTypes::pointee(f->ty->params[x.first]))) converted_elements(CxxTypes::bare(f->cls), CxxTypes::pointee(f->ty->params[x.first]), e->loc);
        // Moved by the call, not before its other arguments are read.
        given(moves_from);
        CxxLoans out = result_borrows(x);
        filled(x, out);
        taken(x);
        contained(x);
        stored(x);
        end([&](const CxxLoan& l) { return l.place.root == &call_copy; }, CxxEnd::Call, e->loc);
        for (CxxHeld& h : out) if (h.loan.place.root == &call_copy) h.end = CxxEnd::Call;
        if (c.ctor || c.op_assign || (x.replaces && x.n > x.self)) return replace(x, std::move(out));
        if (c.sret) {
            for (const CxxHeld& h : x.a[0].loans)
                if (h.loan.place.path.empty()) set(h.loan.place.root, out);
                else if (!out.empty()) cxx_add(st.held[h.loan.place.root], out);
            return r;
        }
        if (f->attrs & FnAttr::NoReturn) st.dead = true;
        r.loans = std::move(out);
        return r;
    }
    // An exception leaves from inside a call, and a handler starts with what holds there.
    static bool may_throw(const Expr* e) { return !e->fn || (!e->fn->is_noexcept && (e->fn->method != S_dtor || e->fn->noexcept_false)); }
    void thrown() {
        if (reported_off || tries.empty()) return;
        // The operands that wait are never used then.
        Vec<CxxLoans> put_back;
        for (usize i = 0; i < waiting_now; ++i) put_back.push_back(held(waiting[i].get())), st.held.erase(waiting[i].get());
        for (CxxState* t : tries) t->join(st);
        for (usize i = 0; i < waiting_now; ++i)
            if (!put_back[i].empty()) st.held[waiting[i].get()] = std::move(put_back[i]);
    }
    // What is asked of the object before anything is evaluated.
    void before(const CxxSite& x) {
        auto& [e, f, c, obj, self, first, n, replaces, a, direct, inner] = x;
        if (n <= self) return;
        const Expr* object = e->args()[self];
        if (c.op == CxxOp::Call && f->cls && f->cls->sd->is_closure) called_in_place(e, f, object);
        if (!c.std && !c.system) iterator_pairs(x);
        if (!c.std) return;
        if (c.method && ty.built_in(f->cls->sd) && (c.op == CxxOp::Star || c.op == CxxOp::Arrow || c.op == CxxOp::Index)) iterator_read(object, e->loc, c.op == CxxOp::Index, true);
        unchecked(x), library_iterators(x);
        // An owner of a lock unlocks it when it is destroyed.
        if (c.dtor && ty.is(f->cls, CxxIs::Lock)) use(content(value_quiet(object).loans));
        if (c.op_assign && ty.is(f->cls, CxxIs::Inserter)) {
            CxxSite to = ty.site(e);
            to.direct.resize(self + 1), to.inner.resize(self + 1), to.n = self + 1;
            to.direct[self] = to.inner[self] = value_quiet(object).loans;
            inserting(to);
        }
    }
    // The arguments, and what each lets the callee reach: the object it refers to, and what a view passed on points to.
    void evaluate(CxxSite& x) {
        auto& [e, f, c, obj, self, first, n, replaces, a, direct, inner] = x;
        a.resize(e->args().size()), direct.resize(a.size()), inner.resize(a.size());
        Waits earlier(*this);
        const usize last = before_last(e->args());
        replaces = n > self && c.method && (c.op_assign || c.ctor || (c.does(CxxAct::Empties) && n == first) || c.does(CxxAct::Resets) || (c.facts && c.facts->reinit));
        // What an assignment is made to is evaluated after its value.
        const bool assigned = replaces && c.op_assign;
        for (usize i = 0; i < a.size(); ++i) {
            if (i < self || (i == self && replaces)) {
                if (i == self && assigned) continue;
                a[i] = value_quiet(e->args()[i]);
                if (i >= self) direct[i] = a[i].loans;
                if (i == self && !c.ctor && i < last) earlier.add(a[i].loans);
                continue;
            }
            referring = i >= first && i < n && refers(f->ty->params[i]);
            a[i] = value(e->args()[i]);
            use(a[i].loans);
            if (i < last) earlier.add(a[i].loans);
        }
        earlier.done();
        if (assigned) a[self] = value_quiet(e->args()[self]), direct[self] = a[self].loans;
        // Only an assignment from the same class is known to give every member a value.
        if (replaces && f->cls && !c.std && !c.ctor && !takes_own_class(f) && unchecked_member(f->cls))
            for (const CxxHeld& h : direct[self]) read(h.loan.place, e->loc);
        for (usize i = self + replaces; i < a.size(); ++i) {
            const Type* pt = i < n ? f->ty->params[i] : nullptr;
            if (!pt) continue;
            if (pt->kind != TypeKind::Ref && pt->kind != TypeKind::Ptr) {
                inner[i] = a[i].loans;
                continue;
            }
            const CxxClass* k = x.cls(ty, i);
            const bool holder = k ? k->borrows : CxxTypes::pointee(pt)->kind == TypeKind::Ptr;
            if (!pt->copy_in) direct[i] = a[i].loans;
            for (const CxxHeld& h : a[i].loans) {
                const CxxPlace& at = h.loan.place;
                if (c.std && i >= first && ty.param_writes(f, i)) st.unset.erase(at.root);
                read(at, e->args()[i]->loc, true);
                const CxxLoans holds = held(at.root);
                // [[clang::lifetime_capture_by(this)]] can say an object of any class keeps a borrow.
                if (!holder && at.path.empty() && !copy_of_ref(at.root)) use(holds);
                for (CxxHeld y : holds) {
                    if (!holder || apart(at, y)) continue;
                    // What the caller's view refers to is not the view.
                    if (y.loan.place.root == at.root && copy_of_ref(at.root) && !copy_param(at.root)) {
                        if (c.std || !at.from_caller() || !(k && k->borrows)) continue;
                        y.loan.place = y.loan.place.step(CxxPlace::target);
                    }
                    cxx_add(inner[i], {y});
                }
            }
            if (holder) use(inner[i]);
        }
    }
    // What the call writes to, whose borrows end.
    void changes(const CxxSite& x) {
        auto& [e, f, c, obj, self, first, n, replaces, a, direct, inner] = x;
        for (usize i = self + c.ctor; i < n; ++i) {
            const Type* pt = f->ty->params[i];
            const bool me = c.method && i == self;
            const CxxClass* k = x.cls(ty, i);
            changer = {f, u32(i), me, c.std || c.system};
            if (k && !k->closure && k->is(CxxIs::Function) && !c.dtor && !(me && c.ctor)) emptied_by(nullptr, inner[i]);
            if (k && k->closure) {
                runs_lambda(x, i);
                continue;
            }
            if (me && !f->const_method)
                for (const CxxHeld& h : direct[i])
                    if (h.loan.frozen == 2) frozen(h.loan, e->args()[i]->loc);
            const bool moves = pt->kind == TypeKind::Ref && pt->rref && !pt->copy_in;
            // Its own object stays as it is, and what that refers to does not.
            if ((me ? f->const_method : !c.std && !c.system && !writes_to(x, i, k, moves)) && writes_through(x, i)) {
                for (const CxxHeld& h : direct[i])
                    if (me || h.loan.place.from_caller()) change(h.loan.place, e->loc, true, a[i].via);
                for (const CxxHeld& h : inner[i])
                    if (h.loan.writes) change(h.loan.place, e->loc, true, {a[i].via, &direct[i]});
                if (!c.std) emptied_by(nullptr, inner[i]);
            }
            if (!writes_to(x, i, k, moves)) continue;
            for (const CxxHeld& h : direct[i]) {
                const CxxPlace& to = h.loan.place;
                if (moves && to.root->is_temp) continue;
                if (k && k->is(CxxIs::Smart) && !moves) runs_destructor(CxxTypes::pointee(pt), to.root, e->loc);
                if (k && k->is(CxxIs::Inline)) replaced(to, e->loc, a[i].via);
                change(k && k->is(CxxIs::Stream) ? whole_stream(to) : to, e->loc, !(me && c.effect == CxxEffect::Keeps), a[i].via);
                frozen(h.loan, e->args()[i]->loc);
                std::erase_if(st.fill, [&](auto& m) { return (m.first.path.size() > to.path.size() && m.first.within(to))
                        // Two objects of the caller's may be one.
                        || (!c.std && m.first.path.size() > 1 && m.first.from_caller() && to.from_caller() && m.first.root != to.root); });
                // A function given one to write to may leave an error in it.
                if (auto it = st.fill.find(to); !c.std && it != st.fill.end() && fallible(k)) it->second = Maybe;
                if (moves && k && !k->plain && is_local(to.root) && !to.from_caller() && !std::ranges::any_of(to.path, CxxPlace::any_elem)) st.moved.try_emplace(to, e->args()[i]->loc);
            }
            if (!c.std && !(me && c.ctor)) emptied_by(nullptr, inner[i]);
            if (!moves && !(me && c.std))
                for (const CxxHeld& h : inner[i])
                    if (h.loan.writes) {
                        change(h.loan.place, e->loc, true, {a[i].via, &direct[i]});
                        // What an object borrows is noted as part of a container, and it may be the container.
                        std::erase_if(st.some, [&](auto& y) { return h.loan.place.within(y.first); });
                        st.sizes.drop_around(h.loan.place);
                    }
        }
        changer = {};
    }
    // Whether a function of the program may write through what argument i borrows. A method may when it is const too:
    // that covers the object, not what its references are to.
    bool writes_through(const CxxSite& x, usize i) {
        const Func* f = x.f;
        if (!(x.c.method && i == x.self)) return ty.param_writes(f, i) || ty.writes(CxxTypes::pointee(f->ty->params[i]));
        return !f->const_method || (x.obj && !x.c.system && !x.obj->closure && x.obj->borrows && x.obj->writes);
    }
    // The text that a stream writes to is in the object that the stream is a base of.
    CxxPlace whole_stream(CxxPlace x) {
        while (!x.path.empty() && x.path.back() != CxxPlace::target && !CxxPlace::any_elem(x.path.back())) {
            CxxPlace up = x;
            up.path.pop_back();
            const CxxFieldAt f = field_of(up);
            const Type* t = up.path.empty() ? CxxTypes::pointee(up.root->ty) : f ? CxxTypes::bare(f->ty) : nullptr;
            if (!t || !ty.is(t, CxxIs::Stream)) break;
            x = std::move(up);
        }
        return x;
    }
    bool writes_to(const CxxSite& x, usize i, const CxxClass* k, bool moves) {
        const Func* f = x.f;
        const CxxCallee& c = x.c;
        if (!(c.method && i == x.self))
            return ty.param_writes(f, i) && (!c.std || moves || (!c.ctor && ((c.method && !made_from(x)) || c.op == CxxOp::In || (k && k->is(CxxIs::Stream)) || c.does(CxxAct::Writes) || (c.ranges && k && k->owner))));
        if (f->const_method) return false;
        if (c.std || c.effect != CxxEffect::Unknown) return c.effect != CxxEffect::Reads && !(k && k->view);
        return !(x.obj && (x.obj->owner || x.obj->is(CxxIs::Guard)) && (c.system || (c.facts && c.facts->unsafe && c.facts->says_borrows())) && CxxTypes::const_twin(f)) && !ty.range_access(f);
    }
    // Whether the arguments go to a constructor of a library class, which writes to none that it does not take over.
    bool made_from(const CxxSite& x) {
        const CxxClass* k = x.c.does(CxxAct::Builds) ? ty.cls(CxxTypes::element_of(x.f, x.c)) : nullptr;
        return k && k->std;
    }
    // Argument i is a lambda. It may be called, and writes through what it captured by reference.
    void runs_lambda(const CxxSite& x, usize i) {
        auto& [e, f, c, obj, self, first, n, replaces, a, direct, inner] = x;
        for (const CxxHeld& h : inner[i])
            if (h.loan.writes) {
                change(h.loan.place, e->loc, true, {a[i].via, &direct[i]});
            }
        emptied_by(CxxTypes::pointee(f->ty->params[i])->sd, inner[i]);
        // A mutable one changes its own copies each time.
        if (c.method && i == self && f->mutable_lambda)
            for (const CxxHeld& h : direct[i]) change(h.loan.place, e->loc);
        for (const CxxHeld& h : a[i].loans) use(held(h.loan.place.root));
        for (usize j = first; c.std && !c.does(CxxAct::Waits) && j < n; ++j) {
            CxxLoans read = inner[j];
            if (j != i) cxx_add(read, a[j].loans);
            for (const CxxHeld& r : read)
                for (const CxxHeld& y : inner[i])
                    if (y.loan.writes && !k_scalar(y.loan.place) && (j == i || !std::ranges::contains(a[j].loans, r) ? r.loan.place.held_by(y.loan.place) : r.loan.place.within(y.loan.place)))
                        report(e->args()[i]->loc, 73, "this lambda can change " + name(r.loan.place.root) + ", which the algorithm is still reading: collect the changes and make them after the call");
            // The next element is read after the lambda has run.
            for (const CxxHeld& h : a[j].loans) use(held(h.loan.place.root));
        }
    }
    // What the library calls with the elements can change them.
    void calls_back(const CxxSite& x) {
        auto& [e, f, c, obj, self, first, n, replaces, a, direct, inner] = x;
        if (!c.std || c.ctor || (c.method && c.op != CxxOp::Call)) return;
        for (usize i = first; i < n; ++i) {
            const bool writes = ty.called_writes(e->args()[i], f->ty->params[i]), result = c.does(CxxAct::StoresResult) && ty.called(e->args()[i], f->ty->params[i]);
            if (!writes && !result) continue;
            for (usize j = first; j < n; ++j) {
                // The results go to the range or position named just before the function.
                if (j == i || (!writes && j + 1 != i)) continue;
                for (const CxxHeld& h : inner[j])
                    if (h.loan.writes) change(h.loan.place, e->loc, true, {a[j].via, &direct[j]});
                if (const CxxClass* k = ty.cls(CxxTypes::pointee(f->ty->params[j])); k && k->owner)
                    for (const CxxHeld& h : direct[j]) change(h.loan.place, e->loc, true, a[j].via);
            }
        }
    }
    // What the library calls with the elements can leave borrows in them: of what it refers to, and of what it holds itself,
    // which is a copy that ends with the call.
    void fills_elements(const CxxSite& x) {
        auto& [e, f, c, obj, self, first, n, replaces, a, direct, inner] = x;
        if (!c.std || c.ctor || (c.method && c.op != CxxOp::Call)) return;
        for (usize i = first; i < n; ++i) {
            const Type* t = f->ty->params[i];
            const CxxClass* k = ty.cls(CxxTypes::pointee(t));
            const bool result = c.does(CxxAct::StoresResult) && (ty.called(e->args()[i], t) || (k && k->is(CxxIs::Function)));
            const bool value = c.does(CxxAct::StoresValue) && i + 1 == n; // copied into them
            if (!result && !value && !ty.called_writes(e->args()[i], t, true)) continue;
            CxxLoans in = inner[i];
            if (!value && ty.holds_state(t)) cxx_add(in, for_the_call(x, i));
            for (usize j = first; j < n; ++j) {
                const Type* r = CxxTypes::pointee(f->ty->params[j]);
                const CxxClass* q = ty.cls(r);
                const bool raw = library_pointer(e->args()[j]);
                const Type* element = raw ? r : q && q->std ? ty.elements(r) : nullptr;
                if (j == i || !element || !ty.borrows(element)) continue;
                const CxxLoans& of = !raw && q->view ? inner[j] : direct[j];
                // Elements of a container that is not shown here, which may live longer.
                if (const CxxClass* k = ty.cls(element); !value && k && k->keeps_all && std::ranges::any_of(of, [&](const CxxHeld& h) { return !ty.is(CxxTypes::pointee(h.loan.place.root->ty), CxxIs::Holder); }))
                    return report(e->args()[i]->loc, 98, "the function could leave a borrow in elements whose container this does not show: give the call the container's own begin() and end()");
                for (const CxxHeld& h : in.empty() ? CxxLoans() : of) value ? keep(h.loan.place.root, in, e->args()[i]->loc) : holds_too(h.loan.place.root, in);
            }
        }
    }
    void null_arguments(const CxxSite& x) {
        if (x.c.method && x.n > x.self)
            if (const Expr* o = strip(x.e->args()[x.self]); o->kind == ExprKind::Var && !by_capture(o->var)) pointer_read(o, x.e->loc);
        // f(*p) with a reference parameter is f(p) in the tree.
        for (usize i = x.f->hidden; i < x.n; ++i)
            if (x.f->ty->params[i]->kind == TypeKind::Ref) reference_from(x.e->args()[i]);
        taken_out(x);
    }
    // Whoever takes the value out of what a const owner holds changes it.
    void taken_out(const CxxSite& x) {
        if (!x.f->cls && x.c.does(CxxAct::Moves) && x.n == 1 && !CxxTypes::is_const(CxxTypes::pointee(x.f->ty->params[0])))
            for (const CxxHeld& h : x.direct[0]) frozen(h.loan, x.e->args()[0]->loc);
    }
    // A task handed a number for a const reference keeps the temporary made for it, and may give it back as its result.
    void task_temporaries(const CxxSite& x) {
        const CxxClass* made = ty.cls(CxxTypes::result(x.f, x.c));
        if (!made || x.c.ctor || !cxx_unit.coroutine_types.contains(made->name)) return;
        for (usize i = x.first; i < x.n; ++i)
            if (const Type* pt = x.f->ty->params[i]; pt->kind == TypeKind::Ref && !pt->copy_in && CxxTypes::pointee(pt)->is_arith())
                for (const CxxHeld& h : x.direct[i])
                    if (h.loan.place.root->is_temp) report(x.e->args()[i]->loc, 215, "this borrows a temporary, which the task may still be using: keep it in a variable first");
    }
    void converted_elements(const Type* into, const Type* iterators, SrcLoc at) {
        if (ty.keeps_converted(CxxTypes::element_of(into), ty.elements(iterators))) report(at, 215, "each element would refer to a temporary, made to convert what it is built from: give it elements of the type its constructor takes");
    }
    // Smart pointers moved into the call are empty after it.
    void taken(const CxxSite& x) {
        const CxxCallee& c = x.c;
        // The library builds from what it is given to keep; for a smart pointer itself, filled() has seen to it.
        if (c.std && !((c.ctor || c.op_assign) && (smart(x.obj) || fallible(x.obj))))
            for (usize i = x.first; i < x.n; ++i) take_from(x.f->ty->params[i], x.direct[i], x.e->loc, strip(x.e->args()[i]));
        if (c.method && !c.ctor && !c.dtor && x.n > x.self && object_moved(x.e->args()[x.self])) moving(x.direct[x.self], x.e->loc);
    }
    // A container of views takes on what is put in it.
    void contained(CxxSite& x) {
        auto& [e, f, c, obj, self, first, n, replaces, a, direct, inner] = x;
        // Either may now hold what the other did.
        if (c.std && c.method && c.does(CxxAct::Swaps)) {
            for (usize i = self; i < n; ++i)
                for (usize j = self; j < n; ++j)
                    for (const CxxHeld& h : i == j ? CxxLoans() : direct[i]) holds_too(h.loan.place.root, inner[j]);
            return;
        }
        if (!c.method || !obj || !obj->borrows || c.op_assign || c.ctor || f->const_method || obj->closure || n <= self) return;
        const Type* element = CxxTypes::element_of(f, c);
        for (usize k = first; k < n; ++k) {
            const CxxClass* made = c.does(CxxAct::Builds) ? ty.cls(element) : nullptr;
            if (c.std && (c.on || ty.built_in(f->cls->sd)) && !(made && !made->std)) view_of_owner(x, k);
            // An element built in place keeps a borrow of what its constructor is given.
            if (c.does(CxxAct::Builds) && ty.borrows(element)) inner[k] = gives(x, k, element);
            if (inner[k].empty() || (c.facts && !c.facts->stores.empty())) continue;
            if (!ty.writes(element)) read_only(inner[k]);
            for (const CxxHeld& h : direct[self]) {
                // It holds one value, which this replaces.
                if (fallible(obj) && k == first) st.held.erase(h.loan.place.root);
                keep(h.loan.place.root, inner[k], e->args()[k]->loc);
            }
        }
    }
    // What only the call has: a copy of argument i, or a temporary made from it.
    CxxLoans for_the_call(const CxxSite& x, usize i) { return {{{{&call_copy, {}}, x.e->args()[i]->loc}}}; }
    // What argument i lets an 'into' keep, when the callee builds one from it or may change one: what the argument borrows,
    // the object itself when the class may keep its address, and what the call makes of it.
    CxxLoans gives(const CxxSite& x, usize i, const Type* into) {
        CxxLoans out = x.inner[i];
        const Type* t = CxxTypes::pointee(x.f->ty->params[i]);
        const CxxClass *to = ty.cls(into), *k = x.cls(ty, i);
        const bool library = x.c.std, same = to && ty.carries(t, into), all = to && to->keeps_all;
        const bool lone_number = library && t->is_arith() && to && to->std && !ty.of_values(into);
        if (all ? !same || !library || (k == to && ty.takes_any(CxxTypes::bare(into)->sd)) : !same && !(k && k->borrows) && !lone_number) cxx_add(out, stepped(x.direct[i], library && (!to || to->std) ? CxxPlace::elem : CxxPlace::inside));
        if (i < x.first) return out;
        if (library && all && ty.taken_const(CxxTypes::bare(into)->sd, i - x.first, x.n - x.first)) out = read_only(out);
        // The library builds from what an iterator or an optional has, and passes on the rest after a tag or a position.
        const bool inner = k && k->std && k->is(CxxIs::Iterator, CxxIs::Fallible);
        usize from = x.first + (x.c.does(CxxAct::Builds) && x.c.does(CxxAct::Inserts) && x.first < x.n && iterator(CxxTypes::pointee(x.f->ty->params[x.first])));
        while (from < i && ty.is(CxxTypes::pointee(x.f->ty->params[from]), CxxIs::Tag)) ++from;
        if (library ? !same && (inner || x.f->ty->params[i]->kind == TypeKind::Ptr ? ty.converts(into, inner ? CxxTypes::element_of(t) : t, 0, 1) : i >= from && ty.converts(into, t, i - from, x.n - from)) : all && ty.lends_itself(x.f->ty->params[i])) cxx_add(out, for_the_call(x, i));
        return out;
    }
    // Objects of a class that may keep whatever it is given, handed to any function to change.
    void keep_all(const CxxSite& x) {
        auto& [e, f, c, obj, self, first, n, replaces, a, direct, inner] = x;
        for (usize i = self + (c.ctor || (c.op_assign && first < n && x.cls(ty, first) == obj)); i < n; ++i) {
            const CxxClass* k = x.cls(ty, i);
            const Type* pt = f->ty->params[i];
            if (!k || !k->keeps_all || (c.method && i == self ? f->const_method : pt->kind != TypeKind::Ref || pt->copy_in || pt->rref || !ty.param_writes(f, i))) continue;
            for (usize j = self; j < n; ++j) {
                if (j == i || (c.ctor && j == self)) continue;
                const CxxLoans in = gives(x, j, pt->kind == TypeKind::Ref || pt->kind == TypeKind::Ptr ? CxxTypes::pointee(pt) : pt);
                for (const CxxHeld& h : direct[i]) holds_too(h.loan.place.root, in);
            }
        }
    }
    // What a function of the program may store: what it says it does, and else anything where it can.
    void stored(const CxxSite& x) {
        auto& [e, f, c, obj, self, first, n, replaces, a, direct, inner] = x;
        keep_all(x);
        if (c.facts && !c.facts->stores.empty()) {
            // [[clang::lifetime_capture_by(x)]]: kept in x after the call.
            for (auto& [i, into] : c.facts->stores) {
                const usize from = first + usize(i);
                if (from >= n) continue;
                usize to = into == S_this && c.method ? self : n;
                for (usize j = 0; j < c.facts->params.size() && first + j < n; ++j)
                    if (c.facts->params[j] == into) to = first + j;
                // A span is given as a copy: what it views keeps the borrow.
                if (to < n)
                    for (const Type* into = CxxTypes::pointee(f->ty->params[to]); const CxxHeld& h : direct[to].empty() ? inner[to] : direct[to]) {
                        CxxLoans in = gives(x, from, into);
                        keep(h.loan.place.root, ty.writes(into) || ty.writes(CxxTypes::element_of(into)) ? in : read_only(in), e->args()[from]->loc);
                    }
            }
            return;
        }
        if (c.std || c.system) return;
        // Through a pointer, a span or a reference to a container.
        for (usize i = first; i < n; ++i) {
            const Type* pt = f->ty->params[i];
            const CxxClass* k = ty.cls(CxxTypes::pointee(pt));
            // A view the function may point elsewhere.
            if (k && k->view && pt->kind == TypeKind::Ref && ty.param_writes(f, i))
                for (const CxxHeld& h : direct[i]) holds_too(h.loan.place.root, led_to(x, i));
            const bool span = k && k->is(CxxIs::Span) && k->writes, ptr = pt->kind == TypeKind::Ptr && !CxxTypes::is_const(pt->base)
                || (pt->kind == TypeKind::Ref && !pt->copy_in && !pt->rref && k && k->std && k->owner && ty.param_writes(f, i) && !f->body); // a body here is checked for what it stores
            const Type* held = span ? CxxTypes::element_of(CxxTypes::pointee(pt)) : pt->base;
            if (!(span || ptr) || !ty.borrows(held)) continue;
            for (usize j = first; j < n; ++j) {
                if (j == i) continue;
                CxxLoans in = gives(x, j, held);
                if (!ty.param_writes(f, j) || !ty.writes(held)) read_only(in);
                for (const CxxHeld& h : span ? inner[i] : direct[i]) cxx_add(st.held[h.loan.place.root], in);
            }
        }
    }
    // The object has a new value, which borrows what 'out' says.
    CxxValue replace(const CxxSite& x, CxxLoans out) {
        auto& [e, f, c, obj, self, first, n, replaces, a, direct, inner] = x;
        if (c.op_assign || !obj || !obj->borrows) out.clear();
        // std::optional<std::string_view> takes a string and keeps a view of it.
        for (usize i = first; c.op_assign && obj && obj->borrows && i < n; ++i)
            cxx_add(out, gives(x, i, c.std && !obj->view ? CxxTypes::element_of(CxxTypes::bare(f->cls)) : CxxTypes::bare(f->cls)));
        for (const CxxHeld& h : direct[self]) {
            if (h.loan.place.path.empty()) set(h.loan.place.root, out);
            else {
                std::erase_if(st.moved, [&](auto& m) { return m.first.within(h.loan.place); });
                into_field(h.loan.place, out, e->loc);
                if (!out.empty()) keep(h.loan.place.root, out, e->loc);
            }
        }
        end([&](const CxxLoan& l) { return l.place.root == &call_copy; }, CxxEnd::Call, e->loc);
        CxxValue r;
        if (c.op_assign) r.loans = a[self].loans;
        return r;
    }

    // Variables that live on while the coroutine waits, and resume on another thread.
    static constexpr CxxSays shared_across = {224, "the coroutine may go on in another thread, which would share what this points to without a lock: end its scope before "
                                                   "the co_await, or use std::shared_ptr<const T>"};
    void across_await() {
        for (auto& s : scopes)
            for (const Var* v : s) {
                const CxxClass* k = ty.cls(v->ty);
                if (k && k->is(CxxIs::Lock))
                    report(v->loc, 224, "this lock is held while the coroutine waits, and may be let go on another thread: end its scope before the co_await");
                else if (!ty.sendable(v->ty) || iterator(v->ty))
                    report(v->loc, shared_across);
            }
        // What earlier operands of the same expression made is still there too.
        for (usize i = 0; i < waiting_now; ++i)
            for (const CxxHeld& h : held(waiting[i].get()))
                if (const Var* v = h.loan.place.root; v->is_temp && !ty.sendable(v->ty)) return report(h.loan.at, shared_across);
    }
    // std::move(x) on a whole local: x is used up when what takes it is done.
    Vec<Pair<CxxPlace, SrcLoc>> giving;
    void moving(const CxxLoans& l, SrcLoc at) {
        for (const CxxHeld& h : l)
            if (captured_whole(h.loan.place)) {
                note_emptied(h.loan.place);
                // Of one captured by reference the tree reads the pointer to it.
                const CxxFieldAt x = field_of(h.loan.place);
                giving.push_back({x && x->ty->kind == TypeKind::Ptr ? h.loan.place.step(CxxPlace::target) : h.loan.place, at});
            }
            else if (is_local(h.loan.place.root) && h.loan.place.path.empty() && !h.loan.place.root->is_temp && !(copy_of_ref(h.loan.place.root) && !copy_param(h.loan.place.root)))
                giving.push_back({h.loan.place, at});
    }
    // 'std::move(x).f()' and '*std::move(x)': the tree has x as the object.
    static bool object_moved(const Expr* e) {
        e = strip(e);
        while (e->kind == ExprKind::AddrOf || (e->kind == ExprKind::Deref && e->a->kind == ExprKind::Var && e->a->var->ty->kind == TypeKind::Ref)) e = strip(e->a);
        return CxxTypes::moved_here(e);
    }
    Vec<u64> moves; // where this statement has moved something
    void given(usize from) {
        for (usize i = from; i < giving.size(); ++i) {
            st.moved.try_emplace(giving[i].first, giving[i].second), moves.push_back(CxxUnit::key(giving[i].second));
            // What its methods returned may be in the object, which is now another one.
            change(giving[i].first, giving[i].second);
        }
        giving.resize(min(from, giving.size()));
    }
    bool iterator(const Type* t) { return ty.is(t, CxxIs::Iterator) && !ty.is(t, CxxIs::Listing); }
    bool flows(const CxxSite& x, usize i) {
        const CxxCallee& c = x.c;
        const usize self = x.self, first = x.first;
        if (c.facts && c.facts->says_borrows()) return i >= self && c.facts->borrows_from(i < first ? 0 : i - first + 1);
        if (c.std) return lib_flows(x, i);
        // The body, where it has been walked, says it best.
        if (auto it = cxx_unit.returned.find(x.f); it != cxx_unit.returned.end() && !x.f->is_virtual) return i < self || it->second >> min(i - self, usize(63)) & 1;
        if (i >= first && (x.f->ty->params[i]->is_arith() || x.f->ty->params[i]->is_enum)) return false; // a number given by value
        // A function that calls itself is still being walked.
        if (x.f == fn && !ty.leads_to(x.f->ty->params[i], x.f->ty->base)) return false;
        // Without annotations a method's result borrows from its object, which lent() holds the body to, and from the views it is given.
        if (c.method && !c.ctor && !c.unsafe && !c.system && c.op != CxxOp::Call && !(x.obj && x.obj->closure)) return i <= self || ty.borrows(CxxTypes::pointee(x.f->ty->params[i]));
        // The author of an __unsafe function of a library says what its result borrows, or that it borrows nothing.
        return c.method || !(c.system && c.facts && c.facts->unsafe);
    }
    // v takes on more borrows.
    void keep(const Var* v, const CxxLoans& in, SrcLoc at) {
        const CxxLoans had = !copy_of_ref(v) || copy_param(v) ? held(v) : CxxLoans();
        if (const auto [x, y] = clash(in, had); x) {
            report(at, 11, "this view overlaps one " + name(v) + " already holds, and code given both could free what one points to through the other: "
                                                          "keep them in separate containers, or store indices");
            freed_through(x->loan, x->loan.writes, y->loan, now);
        }
        holds_too(v, in);
    }
    void holds_too(const Var* v, const CxxLoans& in) {
        cxx_add(st.held[v], in);
        // Through a reference, the variable referred to holds them. A parameter's own object is the caller's.
        if (copy_of_ref(v) && !copy_param(v) && !std::ranges::contains(fn->params, v))
            for (const CxxHeld& h : CxxLoans(st.held[v]))
                if (h.loan.place.root != v && h.loan.place.path.empty()) cxx_add(st.held[h.loan.place.root], in);
    }
    // A number or enum: changing it moves nothing.
    bool k_scalar(const CxxPlace& x) const {
        const Type* t = CxxTypes::pointee(x.root->ty);
        return x.path.size() <= 1 && t->is_arith();
    }
    static bool is_const_object(const Expr* e) {
        e = strip(e);
        if (e->kind == ExprKind::AddrOf) e = e->a;
        if (e->kind == ExprKind::Var) {
            const Type* t = e->var->ty;
            if (t->kind == TypeKind::Ref) return CxxTypes::is_const(t->base) || (t->pcv & 1) || t->const_pointee || (e->var->cv & (Var::obj_const | Var::pointee_const));
            return CxxTypes::is_const(t) || (e->var->cv & Var::obj_const) || e->var->is_const;
        }
        return CxxTypes::is_const(e->ty);
    }
    void destroy(const Expr* o, SrcLoc at) {
        for (const CxxHeld& h : value_quiet(o).loans)
            if (auto it = st.held.find(h.loan.place.root); it != st.held.end()) {
                // Temporaries are destroyed newest first, which their frees here do not show.
                if (!h.loan.place.root->is_temp && ty.drop_reads(o->ty->is_ptr() ? o->ty->base : o->ty)) use(CxxLoans(it->second));
                runs_destructor(o->ty->is_ptr() ? o->ty->base : o->ty, h.loan.place.root, at);
            }
    }
    // Code that runs when an object ends, or what a library class holds does, can write through what it borrows.
    void runs_destructor(const Type* t, const Var* holder, SrcLoc at) {
        const CxxClass* k = ty.cls(CxxTypes::bare(t));
        if (!k || !k->borrows || k->view || !ty.ends_with_code(t, true)) return;
        for (const CxxHeld& x : CxxLoans(st.held[holder]))
            if (x.loan.writes) change(x.loan.place, at, true, holder);
    }
    bool overlaps(const CxxPlace& a, const CxxPlace& b) {
        return std::ranges::any_of(aliases(a), [&](const CxxPlace& x) { return x.within(b) || b.within(x); });
    }
    static constexpr CxxSays one_memory = {1, "both of these may point to the same memory, and code given both could free what one points to through the other: keep them apart, or store indices"};
    // The first two borrows, one of each, that let code given both free what one points to through the other. 'iters': of iterators too.
    Pair<const CxxHeld*, const CxxHeld*> clash(const CxxLoans& a, const CxxLoans& b, bool iters = true) {
        for (const CxxHeld& x : a)
            for (const CxxHeld& y : b)
                if ((x.loan.writes || y.loan.writes) && (iters || (!x.loan.iter && !y.loan.iter)) && overlaps(x.loan.place, y.loan.place)) return {&x, &y};
        return {};
    }
    void freed_by_call(CxxLoan l, SrcLoc call) {
        l.made = call;
        report(l, 1, "this borrows from " + name(l.place.root) + ", and a call that takes both can free what it borrows: pass a copy, or make the calls apart");
    }
    // Two borrows that a call has at once: what is written through x can free what y is to.
    void freed_through(const CxxLoan& x, bool writes, const CxxLoan& y, SrcLoc call) {
        if (writes && y.place != x.place && y.place.held_by(x.place)) freed_by_call(y, call);
    }
    // Whether an argument to be copied into a container may be gone before it is read: it is part of an element, which the
    // container moves as it grows, or has the container in it. An element itself is read first.
    static bool read_late(const CxxPlace& arg, const CxxPlace& container) {
        return (arg.held_by(container) && arg.path.size() > container.path.size() + 1) || (container != arg && container.within(arg));
    }
    // p = std::move(p->next): the new object is out of the old one before that is freed.
    static bool takes_part(const CxxClass* k, bool moved, const CxxPlace& whole, const CxxPlace& part) { return moved && smart(k) && k->owner && part.path.size() > whole.path.size() && part.held_by(whole); }
    void library_overlap(const CxxSite& site) {
        const auto& [e, f, c, obj, self, after, n, replaces, a, direct, inner] = site;
        if (n <= self) return;
        const usize first = c.method ? after : self + 1; // a function's first argument stands for the object
        const bool swaps = c.does(CxxAct::Swaps, CxxAct::Exchanges);
        if (c.ctor || c.does(CxxAct::Makes))
            for (usize i = first; i < n; ++i)
                for (usize j = i + 1; j < n; ++j)
                    if (clash(inner[i], inner[j], false).first) return report(e->args()[j]->loc, one_memory);
        if (!swaps && !(c.method && !f->const_method && (c.effect == CxxEffect::Keeps || c.effect == CxxEffect::Invalidates) && !c.ctor)) return;
        if (const usize x = self; swaps && x + 1 < n && ty.borrows(CxxTypes::pointee(f->ty->params[x])) && ty.writes(CxxTypes::pointee(f->ty->params[x])))
            for (const CxxHeld& p : inner[x])
                for (const CxxHeld& q : inner[x + 1])
                    if (overlaps(p.loan.place, q.loan.place)) {
                        report(e->loc, one_memory);
                        freed_through(p.loan, p.loan.writes, q.loan, e->args()[x]->loc), freed_through(q.loan, q.loan.writes, p.loan, e->args()[x]->loc);
                    }
        for (usize i = first; i < n; ++i)
            for (const CxxHeld& x : direct[self])
                for (const CxxHeld& y : direct[i]) {
                    if (i == self) continue;
                    const CxxPlace &o = x.loan.place, &q = y.loan.place;
                    const Type* pt = f->ty->params[i];
                    if (c.op_assign && takes_part(obj, pt->rref, o, q)) continue;
                    const bool inside = q.held_by(o), part = read_late(q, o) || (inside && ((q.path.size() > o.path.size() && !pt->rref && c.does(CxxAct::Resizes)) || (q == o && pt->kind == TypeKind::Ref && !pt->copy_in) || (pt->rref && !y.loan.place.root->is_temp)));
                    if (swaps ? (inside || o.held_by(q) || (q == o && pt->rref)) : part)
                        report(e->args()[i]->loc, 1, "this argument is part of what the call changes, which can free it before it is read: move it to a variable first"),
                            (swaps || pt->rref) ? freed_by_call(inside ? y.loan : x.loan, e->loc) : void();
                }
        // A range of the container's own elements, read while it grows. The position to insert at is not read.
        if (!swaps && !c.does(CxxAct::Removes))
            for (usize i = first + c.does(CxxAct::Inserts); i < n; ++i)
                for (const CxxHeld& x : direct[self])
                    for (const CxxHeld& y : inner[i])
                        if (y.loan.iter && y.loan.place.held_by(x.loan.place) && iterator(CxxTypes::pointee(f->ty->params[i])))
                            return report(e->args()[i]->loc, 1, "this argument is part of what the call changes, which can free it before it is read: move it to a variable first");
    }
    void overlap(const CxxSite& site) {
        const auto& [e, f, c, obj, self, first, n, replaces, a, direct, inner] = site;
        if (c.does(CxxAct::Swaps)) return;
        auto each = [&](usize i, auto fn) {
            const Type* pt = f->ty->params[i];
            const bool w = (c.method && i == self) ? !f->const_method : ty.param_writes(f, i), through = writes_through(site, i);
            for (const CxxHeld& h : direct[i]) fn(h.loan, w && !(pt->kind == TypeKind::Ref && pt->rref));
            for (const CxxHeld& h : inner[i]) fn(h.loan, h.loan.writes && through);
        };
        for (usize i = self; i < n; ++i)
            for (usize j = i + 1; j < n; ++j) {
                if (c.ctor && i == self) continue;
                bool bad = false;
                // Two iterators the caller gave may be into one container; a function called with them is checked for that, and an object that keeps them is not.
                const bool kept = c.ctor && iterator(CxxTypes::pointee(f->ty->params[i])) && ty.cls(CxxTypes::pointee(f->ty->params[i])) == ty.cls(CxxTypes::pointee(f->ty->params[j]));
                const auto may_alias = [&](const CxxPlace& x, const CxxPlace& y) { return kept && x.from_caller() && y.from_caller(); };
                const Type *ti = f->ty->params[i], *tj = f->ty->params[j];
                const bool pair = !c.ctor && ty.cls(CxxTypes::pointee(ti)) == ty.cls(CxxTypes::pointee(tj)) && (ti->kind == TypeKind::Ptr || iterator(CxxTypes::pointee(ti)));
                each(i, [&](const CxxLoan& x, bool wx) {
                    // A pair of iterators is one range, when they are of one type.
                    each(j, [&](const CxxLoan& y, bool wy) { 
                        if (!(wx || wy) || (x.iter && y.iter && pair) || !(overlaps(x.place, y.place) || may_alias(x.place, y.place))) return;
                        bad = true;
                        freed_through(x, wx, y, e->args()[i]->loc), freed_through(y, wy, x, e->args()[i]->loc);
                    });
                });
                if (bad)
                    return report(e->args()[j]->loc, 1, "two arguments of this call may refer to the same memory and the function can write through one of "
                                                     "them: pass a copy of one, or pass the whole object once");
            }
    }

    // What a library function's result may borrow when its declaration does not say: the object it is called on, else the
    // ranges and views it is given, and what has the type it hands back.
    bool lib_flows(const CxxSite& x, usize i) {
        const Func* f = x.f;
        const Type* pt = f->ty->params[i];
        // A library object made to hold values, given a number.
        if (x.c.ctor) return !(i >= x.first && CxxTypes::pointee(pt)->is_arith() && x.obj && !x.obj->view && !ty.is(f->cls, CxxIs::Function) && ty.of_values(CxxTypes::bare(f->cls)));
        if (x.c.method) return (i < x.first || x.c.does(CxxAct::Picks)) && !ty.is(f->cls, CxxIs::Fixed);
        const CxxClass* k = ty.cls(CxxTypes::pointee(pt));
        return (k && (k->owner || k->borrows)) || pt->kind == TypeKind::Ptr
            || (f->ty->base->kind == TypeKind::Ref && CxxTypes::pointee(f->ty->base) == CxxTypes::pointee(pt));
    }
    bool copy_of_ref(const Var* v) const { return v->ty->kind == TypeKind::Ref || v->ty->kind == TypeKind::Ptr; }
    CxxValue value_quiet(const Expr* e) { return quietly([&] { return value(strip(e)); }); }
    bool reported_off = false;

    // ---- Smart pointers and optionals that may be empty

    // What a smart pointer or optional holds. Assumed: a capture, which an earlier call of the lambda may have moved out.
    enum : u8 { Full = 1, Assumed, Maybe, Empty };
    static bool smart(const CxxClass* k) { return k && k->is(CxxIs::Smart); }
    static bool fallible(const CxxClass* k) { return k && k->is(CxxIs::Fallible); }
    // The class and field a place ends in.
    CxxFieldAt field_of(const CxxPlace& x) {
        const Type* t = CxxTypes::bare(x.root->ty);
        if (copy_param(x.root) || x.root == ret) t = CxxTypes::pointee(t);
        CxxFieldAt f;
        for (u32 s : x.path) {
            f = {};
            if (s == CxxPlace::target) t = CxxTypes::pointee(t);
            else if (CxxPlace::any_elem(s) || !t->is_struct() || !t->sd) return {};
            else {
                f = ty.field_at(t->sd, s);
                if (!f) return {};
                t = CxxTypes::bare(f->ty);
            }
        }
        return f;
    }
    // Whether x is what a container, pair or optional of the library holds. Making or storing an empty one is refused, so reading one is not.
    bool is_element(const CxxPlace& x) {
        const CxxFieldAt f = field_of(x);
        return !x.path.empty() && (CxxPlace::any_elem(x.path.back()) || (f && f.in->std));
    }
    // Whether code that reads this place relies on it being full, so that nothing may empty it. what names it for a message.
    bool relied_on(const CxxPlace& x, String* what = nullptr) {
        if (is_element(x)) {
            if (what) *what = "an element";
            return true;
        }
        if (const CxxFieldAt f = field_of(x)) {
            // What is moved from is about to end, and its class says what an empty one means.
            if (x.from_caller() && x.root->ty->kind == TypeKind::Ref && x.root->ty->rref) return false;
            if (what) *what = "member '" + String(interner().name(f->name)) + "'";
            return f.relied();
        }
        if (x.path.size() != 1 || x.path[0] != CxxPlace::target || x.root->ty->kind != TypeKind::Ref || x.root->ty->rref) return false;
        if (what) *what = "reference parameter " + name(x.root);
        return !nullable_param(x.root);
    }
    // Whether x is part of the object of a destructor, which also runs on one that a move has emptied.
    bool may_be_emptied(const CxxPlace& x) const {
        if (!fn->cls || fn->method != S_dtor || x.path.empty() || x.root != fn->params[0] || x.path[0] != CxxPlace::target) return false;
        if (std::ranges::any_of(x.path, CxxPlace::any_elem) || std::ranges::contains(x.path.begin() + 1, x.path.end(), CxxPlace::target)) return false;
        return true;
    }
    static bool takes_own_class(const Func* f) { return f->cls && f->ty->params.size() == usize(f->hidden) + 1 && CxxTypes::bare(CxxTypes::pointee(f->ty->params.back()))->sd == f->cls->sd; }
    // Captures of this lambda that its body may leave empty, by their place in it; and those an earlier call may have.
    UnorderedSet<u32> emptied, emptied_before;
    void note_emptied(const CxxPlace& x) {
        if (x.path.size() > 1 && captured_whole(CxxPlace{x.root, {x.path[0], x.path[1]}})) emptied.insert(x.path[1]);
    }
    // A parameter given by value may be passed as a reference to the caller's copy.
    const CxxClass* class_of(const Var* v) { return ty.cls(copy_param(v) ? CxxTypes::pointee(v->ty) : v->ty); }
    // Whether running a lambda of class sd may empty what h borrows. Of one whose body is not known everything is taken to be.
    bool may_empty(const StructDef* sd, const CxxPlace& x) {
        const auto it = sd ? cxx_unit.empties.find(sd) : cxx_unit.empties.end();
        if (it == cxx_unit.empties.end() || !x.path.empty()) return true;
        if (const CxxClass* k = class_of(x.root); !smart(k) && !fallible(k)) return true;
        // One captured under another name says nothing of which.
        const auto named = [&](u32 n) { return std::ranges::any_of(sd->fields, [&](const Field& f) { return f.name == n; }); };
        return it->second.contains(x.root->name) || (!named(x.root->name) && !it->second.empty());
    }
    // Whether code that may write to this place may leave it empty: what other code reads unchecked must stay full.
    bool may_be_left_empty(const CxxPlace& x) {
        if (const CxxFieldAt f = field_of(x)) return fallible(ty.cls(f->ty)) || f.in->nullable(*f.f);
        return !whole_param(x) || fallible(ty.cls(x.root->ty)) || nullable_param(x.root);
    }
    // A call through the given borrows empties what it can. sd: the lambda it runs, if that is all it does.
    void emptied_by(const StructDef* sd, const CxxLoans& through) {
        for (const CxxHeld& h : through) {
            CxxPlace x = h.loan.place;
            while (!x.path.empty() && x.path.back() == CxxPlace::inside) x.path.pop_back(); // it may be the object itself
            if (!h.loan.writes || !may_empty(sd, x)) continue;
            note_emptied(x);
            for (auto& [y, fill] : st.fill)
                if (y.maybe_within(x) && may_be_left_empty(y)) fill = max(fill, u8(Maybe));
            if (const CxxClass* k = x.path.empty() ? class_of(x.root) : nullptr; smart(k) || fallible(k)) st.fill[x] = max(fill(x, k), u8(Maybe));
        }
    }
    bool nullable_param(const Var* v) const { return CxxTypes::annotated(fn, v, &CxxFnFacts::nullable_params); }
    u8 fill(const CxxPlace& x, const CxxClass* k) {
        if (auto it = st.fill.find(x); it != st.fill.end()) return it->second;
        if (fallible(k)) return Maybe; // it lacks a value until something here checks it
        // An earlier call of the lambda may have emptied what it captured.
        if (captured_whole(x) && (smart(k) || fallible(k)) && emptied_before.contains(x.path[1])) return Maybe;
        if (captured_whole(x) && smart(k)) return Assumed;
        if (const CxxFieldAt f = field_of(x)) {
            if (f.in->nullable(*f.f)) return Maybe;
            return smart(k) && may_be_emptied(x) ? Maybe : Full;
        }
        if (x.path.empty() && copy_param(x.root) && smart(k)) return nullable_param(x.root) ? Maybe : Full;
        return x.path.size() == 1 && x.path[0] == CxxPlace::target && nullable_param(x.root) ? Maybe : Full;
    }
    // All of what a reference parameter refers to. A caller may not give one it can change together with another name for it.
    static bool whole_param(const CxxPlace& x) { return x.path.size() == 1 && x.path[0] == CxxPlace::target; }
    bool took_element = false; // a move out of an element was refused in this function: what it left is not reported again
    UnorderedMap<const Var*, const Expr*> refers_to; // what each reference here was made from
    // The same for a member of an object some container or pointer holds, whose place does not say its class.
    bool relied_member(const CxxPlace& x, const Expr* o, String* what, bool nullable = false) {
        if (!o || !std::ranges::any_of(x.path, CxxPlace::any_elem)) return false;
        o = object(o);
        for (auto it = refers_to.end(); o->kind == ExprKind::Var && (it = refers_to.find(o->var)) != refers_to.end();) o = it->second;
        if (o->kind != ExprKind::Member) return false;
        const Type* of = CxxTypes::bare(o->a->ty);
        const CxxFieldAt y = of->is_struct() && of->sd ? ty.field_at(of->sd, u32(o->ival)) : CxxFieldAt{};
        if (!y || y.in->closure || !smart(ty.cls(y->ty)) || nullable != y.in->nullable(*y.f)) return false;
        return *what = y.in->std ? String("an element") : "member '" + String(interner().name(y->name)) + "'", true;
    }
    // Whether a call in e picks the object it stands for, which may be another one the next time: v[i] and v[j] are one place here.
    bool picked(const Expr* e) {
        bool any = false;
        cxx_each(e, [&](const Expr* y) {
            if (y->kind != ExprKind::Call || !y->fn) return;
            const CxxCallee& q = ty.callee(y->fn, y);
            any |= !(q.method && q.reaches()) && !(q.std && (q.ctor || q.does(CxxAct::Makes, CxxAct::Same)));
        });
        return any;
    }
    // Whether nothing says that what an element holds is there.
    bool element_unknown(const CxxPlace& x, const CxxClass* k, const Expr* o) {
        String what;
        if (fallible(k) && picked(o)) return true;
        if (!std::ranges::any_of(x.path, CxxPlace::any_elem)) return false;
        bool through = false;
        if (o) cxx_each(o, [&](const Expr* y) { through |= y->kind == ExprKind::Call; });
        return (through || !st.fill.contains(x)) && relied_member(x, o, &what, true);
    }
    void set_fill(const CxxLoans& to, const CxxClass* k, u8 s, SrcLoc at, StringView doing, const Expr* o = nullptr) {
        for (const CxxHeld& h : to) {
            const CxxPlace& x = h.loan.place;
            String what;
            const bool nullable = relied_member(x, o, &what, true);
            if (s > Full && smart(k) && !nullable && (relied_on(x, &what) || relied_member(x, o, &what))) {
                report(at, 216, String(doing) + " " + what + " can leave it empty, and code that uses it does not check: give it std::make_unique(...) or a "
                                                         "pointer checked first, or declare it _Nullable");
                continue;
            }
            // Another name may be the same object.
            if (!x.path.empty()) std::erase_if(st.fill, [&](auto& m) { return m.second <= Assumed && m.first.root != x.root && !m.first.path.empty() && !whole_param(m.first) && m.first.path.back() == x.path.back(); });
            if (s > Full) note_emptied(x);
            st.fill[x] = s;
        }
    }
    // Whether x is stored in its variable or parameter itself, where only code that is given that can reach it: a global that changes is refused.
    static bool stored_in(const CxxPlace& x) {
        for (usize i = 0; i < x.path.size(); ++i)
            if (CxxPlace::any_elem(x.path[i]) || x.path[i] == CxxPlace::inside || (i && x.path[i] == CxxPlace::target)) return false;
        return true;
    }
    // What checks have shown of a _Nullable member holds until code that could reach the object runs.
    void forget_checks() {
        std::erase_if(st.fill, [&](auto& m) {
            if (m.second > Assumed || m.first.path.empty() || whole_param(m.first)) return false;
            const CxxFieldAt f = field_of(m.first);
            return !f || f.in->nullable(*f.f) || (fallible(ty.cls(f->ty)) && !stored_in(m.first));
        });
    }
    static constexpr CxxSays no_text = {30, "the text at this pointer is read, and it may be null: check it first (if (p)), or use a std::string_view"};
    // A string or view made from, or compared with, a pointer to text reads up to a zero.
    void texts_end(const CxxSite& x) {
        const bool text = x.obj && x.obj->is(CxxIs::Text, CxxIs::TextView);
        if (!x.f->cls && x.c.cls.empty() && x.c.system && ty.built_in_call(x.f))
            for (usize i = 0; i < x.n; ++i)
                if (const Type* t = x.f->ty->params[i]; t->kind == TypeKind::Ptr && t->base->kind == TypeKind::Char && (!ends_in_zero(x.e->args()[i]) || pointer_state(x.e->args()[i]) >= Maybe))
                    return pointer_state(x.e->args()[i]) >= Maybe ? report(x.e->args()[i]->loc, no_text) : report(x.e->args()[i]->loc, 30, "nothing checks where the text at this raw pointer ends: use c_str() of a std::string");
        if (!x.c.std || !x.obj || (!text && (!x.obj->is(CxxIs::BuildsPart) || x.obj->borrows)) || !ty.built_in_call(x.f)) return;
        for (usize i = x.first; i < x.n; ++i) {
            const Type* t = CxxTypes::bare(x.f->ty->params[i]);
            if (t->kind == TypeKind::Ref) t = CxxTypes::bare(t->base);
            if ((!t->is_ptr() && t->kind != TypeKind::Array) || t->nullp || !CxxTypes::bare(t->base)->is_arith()) continue;
            const bool ends = ends_in_zero(x.e->args()[i]), counted = i + 1 < x.n && CxxTypes::pointee(x.f->ty->params[i + 1])->is_integer();
            if (pointer_state(x.e->args()[i]) >= Maybe && !counted) return report(x.e->args()[i]->loc, no_text);
            if (text ? ends || counted : ends && !(counted && x.obj->is(CxxIs::Single))) continue;
            return report(x.e->args()[i]->loc, 30, "nothing checks where the text at this raw pointer ends: use a std::string_view");
        }
    }
    void checks_after(const CxxSite& x) {
        auto& [e, f, c, obj, self, first, n, replaces, a, direct, inner] = x;
        if (c.does(CxxAct::Waits))
            for (usize i = first + 1; i < n; ++i)
                if (f->ty->params[i]->kind == TypeKind::Ref && !(x.cls(ty, i) && x.cls(ty, i)->closure) && std::ranges::any_of(direct[i], [](const CxxHeld& h) { return !h.loan.place.path.empty(); }))
                    return report(e->args()[i]->loc, 165, "this is read again after another thread had the lock, and may be gone: copy it into a variable first");
        texts_end(x);
        bool lost = false;
        if (c.dtor) lost = f->cls && ty.ends_with_code(f->cls);
        else if (c.std && c.method) lost = smart(obj) && (c.op_assign || c.does(CxxAct::Resets)) && ty.ends_with_code(CxxTypes::element_of(f, c));
        // An algorithm may call what it is given, or an operator of the elements.
        else if (c.std) lost = !c.ctor && !f->cls && c.op == CxxOp::None && !c.does(CxxAct::Calm);
        else if (f->cls && f->cls->sd->is_closure && f->cls->sd->fields.empty()) lost = false;
        else if (!c.system) lost = !(c.method && f->const_method);
        if (lost) forget_checks();
        for (const Type* t : f->ty->params)
            if (const CxxClass* k = ty.cls(CxxTypes::pointee(t)); c.std && !c.dtor && k && (k->closure || k->is(CxxIs::Function))) return forget_checks();
    }
    // Pointers the unit says may be null.
    u8 pointer_state(const Expr* e) {
        for (e = strip(e); e->kind == ExprKind::Comma; e = strip(e->b)) {
            // What follows a throw stands for no value.
            bool thrown = false;
            cxx_each(e->a, [&](const Expr* y) { thrown |= y->kind == ExprKind::Call && y->fn && interner().name(y->fn->name) == "__ftl_throw_point"; });
            if (thrown) return Full;
        }
        // (b ? p : q) used as an object is *(b ? &p : &q).
        if (e->kind == ExprKind::Deref && strip(e->a)->kind == ExprKind::Cond) return pointer_state(e->a);
        if (e->kind == ExprKind::AddrOf) return pointer_state(e->a);
        if (e->kind == ExprKind::Cond) return max(pointer_state(e->b), pointer_state(e->third()));
        if (null_literal(e) || (e->kind == ExprKind::Int && !e->ival)) return Empty;
        if (e->kind == ExprKind::Call && e->fn && e->fn->ty->base->kind == TypeKind::Ptr) {
            const CxxCallee& c = ty.callee(e->fn, e);
            return c.facts && c.facts->nullable ? Maybe : Full;
        }
        if (e->kind != ExprKind::Var || e->var == ret || CxxTypes::bare(e->var->ty)->kind != TypeKind::Ptr) return Full;
        if (const CxxClass* k = ty.cls(CxxTypes::pointee(e->var->ty)); smart(k) || fallible(k)) return Full; // the place says what the object holds
        if (auto it = st.fill.find({var_of(e), {}}); it != st.fill.end()) return it->second;
        return nullable_param(e->var) ? Maybe : Full;
    }
    void pointer_read(const Expr* e, SrcLoc at) {
        // dynamic_cast to a reference checks its own result.
        if (auto it = cxx_unit.names.find(CxxUnit::key(at)); it != cxx_unit.names.end() && it->second == S_dynamic_cast) return;
        if (!reported_off && e->ty->kind == TypeKind::Ptr && !CxxTypes::pointee(e->ty)->nullp && !e->ty->nullp && pointer_state(e) >= Maybe) report(at, 216, "this pointer may be null here: check it first (if (p))");
    }
    // A reference made from *p, which the tree gives as p.
    void reference_from(const Expr* e) {
        const Expr* p = strip(e);
        while ((p->kind == ExprKind::Assign || p->kind == ExprKind::Comma) && p->b) p = strip(p->b);
        if (p->kind != ExprKind::Var || (p->ty->kind == TypeKind::Ptr && !by_capture(p->var) && interner().name(p->var->name) != "this")) pointer_read(p, e->loc.line ? e->loc : p->loc);
    }
    void note_pointer(const Var* v, const Expr* from) {
        if (const u8 s = pointer_state(from); s >= Maybe || nullable_param(v)) st.fill[{v, {}}] = s;
        else st.fill.erase({v, {}});
    }
    void pointer_tested(const Expr* x, CxxState& f) {
        bool yes = true;
        const Expr* p = x;
        if (x->kind == ExprKind::Eq || x->kind == ExprKind::Ne) {
            const auto null = [](const Expr* y) { y = strip(y); return y->ty->nullp || (y->kind == ExprKind::Int && !y->ival); };
            if (!null(x->a) && !null(x->b)) return;
            p = strip(null(x->b) ? x->a : x->b), yes = x->kind == ExprKind::Ne;
        }
        if (p->kind != ExprKind::Var || CxxTypes::bare(p->var->ty)->kind != TypeKind::Ptr || pointer_state(p) == Full) return;
        st.fill[{var_of(p), {}}] = yes ? Full : Empty, f.fill[{var_of(p), {}}] = yes ? Empty : Full;
    }
    static bool null_literal(const Expr* e) {
        for (e = strip(e); e->kind == ExprKind::Comma; e = strip(e->b))
            if (e->a->kind == ExprKind::Assign && strip(e->a->b)->kind == ExprKind::Int && e->a->a->ty->nullp) return true;
        return e->ty->nullp;
    }
    // What a source argument makes the object it is assigned to.
    u8 fill_from(const Expr* e, const Type* pt, const CxxLoans& direct) {
        const CxxClass* k = ty.cls(CxxTypes::pointee(pt));
        if (CxxTypes::pointee(pt)->nullp || null_literal(e) || (k && k->is(CxxIs::NullValue))) return Empty;
        if (!smart(k) && !fallible(k)) return Full;
        u8 s = Full;
        for (const CxxHeld& h : direct) s = max(s, fill(h.loan.place, k));
        return s;
    }
    // Whether objects of a class hold a smart pointer that code uses without checking it.
    bool unchecked_member(const Type* t) {
        t = CxxTypes::pointee(t);
        const CxxClass* k = ty.cls(t);
        return k && !k->std && !k->closure && hollow({}, t->sd, true);
    }
    // Whether the object of class sd at x has such a pointer that may be empty, or, for any, has one at all.
    bool hollow(const CxxPlace& x, const StructDef* sd, bool any = false) {
        const CxxClass& k = ty.cls(sd);
        if (k.std || k.closure) return false;
        for (const Field& f : sd->fields) {
            const CxxClass* q = ty.cls(f.ty);
            if (!q || k.nullable(f) || !f.ty->is_struct()) continue;
            const CxxPlace at = x.step(f.offset);
            if (smart(q) ? any || fill(at, q) >= Maybe : hollow(at, f.ty->sd, any)) return true;
        }
        return std::ranges::any_of(sd->bases, [&](const BaseSpec& b) { return b.ty && b.ty->sd && hollow(b.offset ? x.step(b.offset) : x, b.ty->sd, any); });
    }
    void whole_object(const CxxSite& site) {
        const auto& [e, f, c, obj, self, first, n, replaces, a, direct, inner] = site;
        if (c.dtor || (fn->cls && c.method && c.ctor && direct[self].empty())) return;
        for (usize i = self + c.ctor; i < n; ++i) {
            const Type* pt = f->ty->params[i];
            if (pt->copy_in || !unchecked_member(pt)) continue;
            const bool moves = pt->kind == TypeKind::Ref && pt->rref;
            for (const CxxHeld& h : direct[i]) {
                const CxxPlace& x = h.loan.place;
                if (x.root->is_temp) continue;
                if (may_be_emptied(x) && hollow(x, CxxTypes::pointee(pt)->sd))
                    report(e->loc, 216, "a move may have emptied this object's pointers before the destructor runs, and this function does not check them: check them first, here");
                for (auto& [y, s] : st.fill)
                    if (s == Empty && y.path.size() == x.path.size() + 1 && y.within(x) && field_of(y).relied())
                        report(e->args()[i]->loc, 216, "a pointer this object relies on was moved out of it: move members out last, after the last use of the object");
                if (!moves) continue;
                if (x.root->ty->kind == TypeKind::Ref && x.root->ty->rref) {
                    // A base's constructor takes the base's part only.
                    if (x.path.size() == 1 && CxxTypes::pointee(pt) == CxxTypes::pointee(x.root->ty)) giving.push_back({x, e->loc});
                    if (x.path.size() > 1 && field_of(x)) report(e->loc, 216, "this empties the pointers of part of an object that can still be used: take it with std::exchange, or move the whole object");
                } else if (x.from_caller() || !x.path.empty())
                    report(e->loc, 216, "this empties the pointers of an object other code can still reach and use unchecked: take it with std::exchange, or hold it in a std::optional");
            }
        }
    }
    // 'std::move(a.p)', as against the moves of its members that std::move(a) becomes.
    bool member_written(const Expr* source, const CxxPlace& x) {
        const auto& t = p.toks_;
        const usize i = cxx_token(t, p.user_start_, source->loc);
        const CxxFieldAt f = field_of(x);
        if (!i || !f) return true;
        // Or a member the pointer is part of: 'std::move(w.n)' moves w.n.p.
        Vec<u32> named{f->name};
        for (CxxPlace up = x; up.path.size() > 1;) {
            up.path.pop_back();
            if (const CxxFieldAt g = field_of(up)) named.push_back(g->name);
        }
        const auto member = [&](usize k) { return k > 0 && t[k].kind == Tok::Ident && std::ranges::contains(named, t[k].sym) && (t[k - 1].kind == Tok::Dot || t[k - 1].kind == Tok::Arrow); };
        return member(i) || member(i + 1) || member(i + 2);
    }
    // Whether the function may leave members of v empty: a constructor, an assignment or a '&&' method, of its own object and of one of the same class.
    bool takes_apart(const Var* v) const {
        return fn->cls && ty.cls(CxxTypes::pointee(v->ty)) && CxxTypes::pointee(v->ty)->sd == fn->cls->sd
            && (fn->is_ctor || fn->ref_qual == 2 || cxx_bare_name(interner().name(fn->name)).ends_with("operator="));
    }
    void take_from(const Type* pt, const CxxLoans& from, SrcLoc at, const Expr* source) {
        const CxxClass* k = ty.cls(CxxTypes::pointee(pt));
        if (!smart(k) || pt->kind != TypeKind::Ref || !pt->rref || pt->copy_in) return;
        source = object(source);
        for (const CxxHeld& h : from) {
            const CxxPlace& x = h.loan.place;
            String what;
            const CxxFieldAt part = field_of(x);
            // The front end writes the move of a whole object as moves of its members: a local one is used up, not left with an empty member.
            if (source->kind == ExprKind::Member && source->xvalue && is_local(x.root) && !x.from_caller() && !(copy_of_ref(x.root) && !copy_param(x.root)) && !std::ranges::any_of(x.path, CxxPlace::any_elem) && !(relied_on(x) && member_written(source, x))) {
                CxxPlace all = x;
                all.path.clear();
                giving.push_back({all, at});
                continue;
            }
            const bool pair = part && part.in->std && x.from_caller() && !(x.root->ty->kind == TypeKind::Ref && x.root->ty->rref);
            // Code that uses the variable itself does not see that a second name for it was emptied.
            const bool alias = source->kind == ExprKind::Var && source->var->ty->kind == TypeKind::Ref && !source->var->ty->rref && !source->var->ty->copy_in && !std::ranges::contains(fn->params, source->var);
            if (alias || ((pair || std::ranges::any_of(x.path, CxxPlace::any_elem)) && !x.root->is_temp && !relied_member(x, source, &what, true) && fill(x, k) < Maybe))
                took_element = true, report(at, 216, "this moves an element out of what still holds it, which leaves an empty pointer there: take it with "
                           "std::exchange(x, std::make_unique<T>(...)), or hold std::optional elements");
            else if (x.from_caller() && x.path.size() > 1 && x.root->ty->kind == TypeKind::Ref && x.root->ty->rref && part.relied()
                     && !(takes_apart(x.root) && fn->ref_qual != 2))
                report(at, 216, "moving out of a member leaves it empty, and the caller's object can still be used: take the member by value");
            else if (!is_element(x) && relied_on(x, &what) && !takes_apart(x.root))
                report(at, 216, "moving out of " + what + " leaves it empty, and code that uses it does not check: take it with "
                                                      "std::exchange(p, std::make_unique<T>(...)), or declare it _Nullable");
            else st.fill[x] = Empty, note_emptied(x);
        }
    }
    // Whether t is a function, or an object with a call operator, that takes a smart pointer by reference as one never empty.
    bool takes_pointer(const Type* t) {
        t = CxxTypes::pointee(t);
        if (t->kind == TypeKind::Ptr) t = t->base;
        const auto relies = [&](const Type* ft) { return std::ranges::any_of(ft->params, [&](const Type* q) { return q->kind == TypeKind::Ref && smart(ty.cls(q->base)); }); };
        if (t->kind == TypeKind::Func) return relies(t);
        const CxxClass* k = ty.cls(t);
        return k && !k->std && !k->closure && std::ranges::any_of(t->sd->methods, [&](const Func* m) { return m && cxx_operator(interner().name(m->method)) == CxxOp::Call && relies(m->ty); });
    }
    // Whether t is a lambda that may leave the pointer it is given empty.
    bool may_empty_given(const Type* t) {
        const CxxClass* k = ty.cls(CxxTypes::pointee(t));
        return k && k->closure && std::ranges::any_of(CxxTypes::pointee(t)->sd->methods, [&](const Func* m) {
            return m && cxx_operator(interner().name(m->method)) == CxxOp::Call && std::ranges::any_of(m->params, [&](const Var* v) { return v && v->ty->kind == TypeKind::Ref && ty.writes(v->ty) && smart(ty.cls(v->ty->base)) && CxxTypes::annotated(m, v, &CxxFnFacts::nullable_params); });
        });
    }
    static constexpr CxxSays unseen_empty = {216, "this may be empty, and the function it is given to, which is not seen here, may use it without checking: check it first (if (p)), or pass std::make_unique(...)"};
    // Whether a constructor of t that the library may call with n arguments relies on argument i being full. For i == n: on any of them.
    bool built_from_full(const Type* t, usize i, usize n, int depth = 0) {
        const CxxClass* k = ty.cls(t);
        if (!k || k->std || k->closure || depth > 16) return false;
        const StructDef* sd = CxxTypes::bare(t)->sd;
        bool own = false;
        for (const Func* m : sd->methods) {
            if (!m || !m->is_ctor || m->implicit || m->defaulted) continue;
            own = true;
            for (usize at = m->hidden; at < m->ty->params.size(); ++at)
                if ((i == n || at == m->hidden + i) && smart(ty.cls(CxxTypes::pointee(m->ty->params[at]))) && !CxxTypes::takes_empty(m, at)) return true;
        }
        if (std::ranges::any_of(sd->bases, [&](const BaseSpec& b) { return built_from_full(b.ty, i, n, depth + 1); })) return true;
        return !own && std::ranges::any_of(sd->fields, [&](const Field& f) { return smart(ty.cls(f.ty)) && !k->nullable(f); });
    }
    static constexpr CxxSays stored_empty = {216, "this may store an empty pointer as an element, and code that reads elements does not check: check it first (if (p)), or hold std::optional elements"};
    // What the library keeps of its arguments becomes an element, or goes to code that is not seen here.
    void empty_stored(const CxxSite& site) {
        const auto& [e, f, c, obj, self, first, n, replaces, a, direct, inner] = site;
        if (!c.std || smart(obj) || c.dtor || (c.method ? f->const_method && c.op != CxxOp::Call : !c.does(CxxAct::StoresValue, CxxAct::Makes))) return;
        Vec<const Type*> bound;
        if (c.ctor) CxxTypes::each_bound(CxxTypes::bare(f->cls)->sd, [&](const Type* t) { bound.push_back(t); });
        // What it makes from them, which for a container of pairs is one of the things it holds.
        const Type* makes = c.ctor ? nullptr : CxxTypes::constructed(f, c);
        Vec<const Type*> holds;
        if (const CxxClass* k = makes ? ty.cls(makes) : nullptr; (k && !k->std) || (makes && !f->cls)) holds.push_back(makes);
        else if (makes = nullptr; f->cls) CxxTypes::each_bound(CxxTypes::bare(f->cls)->sd, [&](const Type* t) { holds.push_back(t); });
        for (usize i = first; i < n; ++i) {
            const Type* pt = f->ty->params[i];
            if (null_literal(e->args()[i]) || CxxTypes::pointee(pt)->nullp)
                for (const Type* t : holds)
                    if (built_from_full(t, makes ? i - first : n - first, n - first)) return report(e->args()[i]->loc, unseen_empty);
            const bool takes = smart(ty.cls(CxxTypes::pointee(pt))) || (CxxTypes::pointee(pt)->nullp && bound.size() == n - first && smart(ty.cls(bound[i - first])));
            if (takes && fill_from(e->args()[i], pt, a[i].loans) >= Maybe)
                return report(e->args()[i]->loc, stored_empty);
        }
    }
    void filled(const CxxSite& site, const CxxLoans& slot) {
        const auto& [e, f, c, obj, self, first, n, replaces, a, direct, inner] = site;
        for (usize i = first; c.std && i < n; ++i)
            if (const Type* pt = f->ty->params[i]; pt->kind == TypeKind::Ref && pt->rref && !pt->copy_in && unchecked_member(pt))
                for (const CxxHeld& h : direct[i])
                    if (!h.loan.place.root->is_temp && !h.loan.place.path.empty() && (h.loan.place.path.size() > 1 || !h.loan.place.from_caller()))
                        report(e->args()[i]->loc, 216, "this empties the pointers of part of an object that can still be used: take it with std::exchange, or move the whole object");
        // The library may hand an element to any function it is given.
        for (usize i = first; c.std && i < n; ++i)
            if (takes_pointer(f->ty->params[i])) report(e->args()[i]->loc, 216, "the library may call this function with a pointer that is empty, and its parameter is not _Nullable: use a lambda that checks it");
        for (usize i = first; c.std && !c.ctor && i < n; ++i)
            if (may_empty_given(f->ty->params[i])) report(e->args()[i]->loc, 216, "the library may give this lambda an element, which it could leave empty, and code that reads elements does not check: take the pointer without _Nullable");
        empty_stored(site);
        const CxxLoans to = c.sret ? a[0].loans : CxxLoans();
        const CxxClass* made = c.sret ? ty.cls(CxxTypes::pointee(f->ty->params[0])) : nullptr;
        const bool mine = smart(obj) || fallible(obj);
        if (c.std && (c.ctor || c.op_assign) && mine) {
            // An optional is empty when it is made from an empty one, or from nullopt.
            const Type* from = first < n ? CxxTypes::pointee(f->ty->params[first]) : nullptr;
            const bool same = from && (smart(obj) || fallible(ty.cls(from)) || ty.is(from, CxxIs::NullValue));
            const u8 s = !from ? u8(Empty) : same ? fill_from(e->args()[first], f->ty->params[first], direct[first]) : u8(Full);
            if (first < n) take_from(f->ty->params[first], direct[first], e->loc, strip(e->args()[first]));
            set_fill(direct[self], obj, s, e->loc, c.ctor ? "initializing" : "assigning a value that may be null to", e->args()[self]);
            // What it held is destroyed after it has the new value.
            if (c.op_assign && smart(obj) && ty.ends_with_code(CxxTypes::element_of(f, c))) forget_checks();
        } else if (mine && c.does(CxxAct::Resets, CxxAct::Releases)) {
            const Expr* to = first < n ? strip(e->args()[first]) : nullptr;
            const u8 s = to && to->kind != ExprKind::Int && !null_literal(to) ? Full : Empty;
            set_fill(direct[self], obj, s, e->loc, c.does(CxxAct::Resets) ? "resetting" : "releasing", e->args()[self]);
        } else if (mine && c.does(CxxAct::Builds)) {
            // What it held is gone before the new value is made, and making that can throw.
            if (!tries.empty() && !c.ctor) set_fill(direct[self], obj, Maybe, e->loc, "making a new value in"), thrown();
            set_fill(direct[self], obj, Full, e->loc, "");
        } else if (c.std && c.does(CxxAct::Makes) && fallible(made)) {
            set_fill(to, made, Full, e->loc, "");
        } else if (c.does(CxxAct::Swaps, CxxAct::Exchanges) && first - c.method + 1 < n) {
            const usize x = first - c.method, y = x + 1;
            const CxxClass* k = ty.cls(CxxTypes::pointee(f->ty->params[x]));
            if (smart(k) || fallible(k)) {
                const u8 sx = fill_from(e->args()[x], f->ty->params[x], direct[x]), sy = fill_from(e->args()[y], f->ty->params[y], direct[y]);
                set_fill(direct[x], k, sy, e->loc, "exchanging a value that may be null with", e->args()[x]);
                if (c.does(CxxAct::Swaps)) set_fill(direct[y], k, sx, e->loc, "swapping a value that may be null with", e->args()[y]);
                else set_fill(to, k, sx, e->loc, "");
                return;
            }
        } else if (c.std && mine && (c.op == CxxOp::Star || c.op == CxxOp::Arrow)) {
            for (const CxxHeld& h : direct[self])
                if (const Field* f = smart(obj) ? nullable_member(h.loan.place) : nullptr) checked.push_back({f, e->loc});
            for (const CxxHeld& h : direct[self])
                if (String what; (fill(h.loan.place, obj) >= Maybe && !(smart(obj) && (took_element || (!st.fill.contains(h.loan.place) && relied_member(h.loan.place, e->args()[self], &what))))) || element_unknown(h.loan.place, obj, e->args()[self])) {
                    report(e->loc, 216, "dereferencing " + name(h.loan.place.root) + ", which may be empty here: check it first (if (p)), or give it a value");
                    st.fill[h.loan.place] = Full;
                }
        } else if (c.std && mine && c.does(CxxAct::Fails)) {
            if (std::ranges::any_of(direct[self], [&](const CxxHeld& h) { return fill(h.loan.place, obj) != Empty; }))
                report(e->loc, 216, "error() is read where this may hold a value instead: check it first (if (!e))");
        } else if (c.does(CxxAct::Compacts) || (c.does(CxxAct::Moves) && n - first > 1)) {
            const Type* of = n > first ? CxxTypes::element_of(CxxTypes::pointee(f->ty->params[first])) : nullptr;
            if (of && (unchecked_member(of) || smart(ty.cls(of))))
                report(e->loc, 216, "this leaves moved-from elements behind, whose pointers are empty: use std::erase_if, or move the whole container");
        } else if (!c.std) {
            whole_object(site);
            for (usize i = first; i < n; ++i) {
                const Type* pt = f->ty->params[i];
                if (pt->kind == TypeKind::Ptr && !pt->nullp && !c.system && !(c.facts && c.facts->nullable_params >> min(i - first + 1, usize(63)) & 1) && pointer_state(e->args()[i]) >= Maybe)
                    report(e->args()[i]->loc, 216, "the parameter is not _Nullable and this may be null: check it first (if (p)), or declare the parameter _Nullable");
                const CxxClass* k = ty.cls(CxxTypes::pointee(pt));
                if (!smart(k) || pt->kind == TypeKind::Ptr) continue;
                const bool nullable = c.facts && c.facts->nullable_params >> min(i - first + 1, usize(63)) & 1;
                // One given by value, or to be moved from, is the function's own.
                if (pt->kind != TypeKind::Ref || pt->copy_in || pt->rref) {
                    if (!nullable && !c.system && !f->implicit && !f->defaulted && fill_from(e->args()[i], pt, a[i].loans) >= Maybe)
                        report(e->args()[i]->loc, 216, "the parameter is not _Nullable and this may be empty: check it first (if (p)), pass std::make_unique(...), or declare the parameter _Nullable");
                    continue;
                }
                if (nullable && ty.param_writes(f, i)) set_fill(direct[i], k, Maybe, e->args()[i]->loc, "passing to a _Nullable reference parameter");
                else if (!nullable)
                    for (const CxxHeld& h : direct[i])
                        if (fill(h.loan.place, k) >= Maybe)
                            report(e->args()[i]->loc, 216, "the parameter is not _Nullable and " + name(h.loan.place.root) + " may be empty here: check it first (if (p)), or give it a value");
            }
        }
        if (c.facts && c.facts->nullable && !c.sret)
            for (const CxxHeld& h : slot) st.fill[h.loan.place] = Maybe;
        if (!to.empty() && (smart(made) || fallible(made))) {
            const u8 s = (c.facts && c.facts->nullable) || c.does(CxxAct::MayBeEmpty) || (fallible(made) && !c.does(CxxAct::Makes)) ? Maybe : Full;
            for (const CxxHeld& h : to) st.fill[h.loan.place] = s;
        }
    }
    // A member initialized with a call's result is built where it stands: ((t = &this->s, value), *t).
    static bool built_in_place(const Expr* e) {
        const Expr* to = built_at(e);
        return to && strip(e->b)->kind == ExprKind::Deref && strip(strip(e->b)->a)->kind == ExprKind::Var && strip(strip(e->b)->a)->var == strip(to->a)->var;
    }
    // The assignment of its address, which may be followed by clearing it.
    static const Expr* built_at(const Expr* e) {
        if (e->kind != ExprKind::Comma || e->a->kind != ExprKind::Comma) return nullptr;
        const Expr* to = e->a->a;
        if (to->kind == ExprKind::Comma) to = to->a;
        return to->kind == ExprKind::Assign && strip(to->a)->kind == ExprKind::Var && to->b->kind == ExprKind::AddrOf ? to : nullptr;
    }
    u8 built_fill(const Expr* e, const CxxClass* k) {
        e = strip(e);
        if (built_in_place(e)) return built_fill(e->a->b, k);
        if (e->kind == ExprKind::Comma) return built_fill(e->b, k);
        if (e->kind == ExprKind::Cond) return max(built_fill(e->b, k), built_fill(e->third(), k));
        if (e->kind != ExprKind::Var && e->kind != ExprKind::Deref && e->kind != ExprKind::Member) return Full;
        u8 s = Full;
        for (const CxxHeld& h : borrow_quiet(e)) s = max(s, fill(h.loan.place, k));
        return s;
    }
    void built_empty(const Expr* all) {
        cxx_each(all, [&](const Expr* e) {
            if (!built_in_place(e)) return;
            const Expr* m = strip(built_at(e)->b->a);
            const CxxClass* k = ty.cls(m->ty);
            if (m->kind != ExprKind::Member || !smart(k)) return;
            for (const CxxHeld& h : borrow_quiet(m))
                if (field_of(h.loan.place).relied() && built_fill(e->a->b, k) >= Maybe)
                    return report(e->loc, 216, "initializing a member can leave it empty, and code that uses it does not check: give it a pointer checked first, or declare it _Nullable");
        });
    }
    // The object a condition tests for holding something: true when it does if *yes.
    bool tests(const Expr* e, CxxPlace* x, bool* yes) {
        if (e->kind != ExprKind::Call || !e->fn) return false;
        const CxxCallee& c = ty.callee(e->fn, e);
        usize self = usize(max(c.sret, 0));
        if (e->args().size() <= self) return false;
        const bool eq = c.op == CxxOp::Equal || c.op == CxxOp::Unequal;
        if (!eq && c.op != CxxOp::Bool && !c.does(CxxAct::HasValue)) return false;
        if (eq) {
            if (e->args().size() != self + 2) return false;
            // An std::unexpected is no such value: one that differs from it may still hold an error.
            const auto none = [&](usize i) { return null_literal(e->args()[i]) || (ty.is(CxxTypes::pointee(e->fn->ty->params[i]), CxxIs::NullValue) && ty.is(CxxTypes::pointee(e->fn->ty->params[2 * self + 1 - i]), CxxIs::Single)); };
            if (none(self)) ++self;
            else if (!none(self + 1)) return false;
        }
        const Type* pt = e->fn->ty->params[self];
        const CxxClass* k = ty.cls(CxxTypes::pointee(pt));
        if ((!smart(k) && !fallible(k)) || (fallible(k) && picked(e->args()[self]))) return false;
        bool indexed = false;
        cxx_each(e->args()[self], [&](const Expr* y) {
            if (y->kind != ExprKind::Call || !y->fn) return;
            const CxxCallee& q = ty.callee(y->fn, y);
            // A member reached through another pointer may be another object's next time.
            indexed |= (smart(ty.cls(CxxTypes::pointee(pt))) && ty.built_in_call(y->fn)) || (ty.built_in_call(y->fn) && !(q.method && q.reaches()));
        });
        if (indexed) return false;
        const CxxLoans l = value_quiet(e->args()[self]).loans;
        if (l.size() != 1) return false;
        *x = l[0].loan.place, *yes = c.op != CxxOp::Equal;
        return true;
    }
    // _Nullable members this function makes a writable reference to, and where it reads one after a check. The
    // reference may empty the member anywhere, so no check of it in the function counts.
    Vec<const Field*> handed;
    Vec<Pair<const Field*, SrcLoc>> checked;
    const Field* nullable_member(const CxxPlace& x) {
        const CxxFieldAt f = field_of(x);
        return f && f.in->nullable(*f.f) ? f.f : nullptr;
    }
    // A reference that could empty what others rely on.
    void hand_out(const CxxLoans& l, const Type* t, SrcLoc at, bool nullable = false) {
        CxxLoans told;
        if (t->kind != TypeKind::Ref || t->rref || !ty.writes(t)) return;
        for (const CxxHeld& h : l) {
            if (const Field* f = smart(ty.cls(CxxTypes::pointee(t))) ? nullable_member(h.loan.place) : nullptr) handed.push_back(f);
            String what;
            // What is stored through a reference to an element is checked where it is stored, unless callers are told it can be emptied.
            if (smart(ty.cls(CxxTypes::pointee(t))) && (nullable || !is_element(h.loan.place)) && relied_on(h.loan.place, &what))
                report(at, 216, "a non-const reference to " + what + " could empty it, and code that uses it does not check: make the reference const"), told.push_back(h);
            frozen(h.loan, at);
        }
        // Said once, where the reference is made.
        for (auto& [v, held] : st.held) {
            for (CxxHeld& h : held)
                if (std::ranges::contains(told, h)) h.loan.frozen = 3;
                else if (h.loan.frozen && std::ranges::contains(l, h)) h.loan.frozen = 0;
            cxx_once(held);
        }
    }
    static constexpr CxxSays shared_changed = {85, "other owners of a std::shared_ptr may be reading what it holds while this changes it: use std::shared_ptr<const T>, or a single owner"};
    // A value of type t is written where it stands. One that owns and borrows nothing has no inside another owner could refer to;
    // a named reference to it is refused, as a call given two of them would not show that they are one value.
    void written_there(const CxxLoans& through, const Type* t, const Var* via, SrcLoc at) {
        const bool plain = t->is_scalar() && !ty.borrows(t) && (!via || via->is_temp);
        for (const CxxHeld& h : through)
            if (!plain || h.loan.frozen != 2) frozen(h.loan, at);
    }
    void frozen(const CxxLoan& l, SrcLoc at) {
        if (l.frozen == 1)
            report(at, 86, "this changes what a const std::unique_ptr holds, and code that shares the pointer as const does not expect it: make the pointer "
                       "non-const, or only read through it");
        if (l.frozen == 2)
            report(at, shared_changed);
    }

#include "front/strict_cxx_builtin.h"
#include "front/strict_cxx_proven.h"

    // ---- Statements

    static const Expr* flagged(const Expr* x, Vec<const Expr*>& rest) {
        if (x->kind != ExprKind::Comma) return nullptr;
        const Expr* t = strip(x->b);
        if (t->kind == ExprKind::Ne && t->b->kind == ExprKind::Int && !t->b->ival) t = strip(t->a);
        for (x = x->a; x->kind == ExprKind::Comma; x = x->a) rest.insert(rest.begin(), x->b);
        return x->kind == ExprKind::Assign && x->a->kind == ExprKind::Var && x->a->var->is_temp && t->kind == ExprKind::Var && t->var == x->a->var ? strip(x->b) : nullptr;
    }
    // Evaluates e; st becomes the state when it is true, f when it is false.
    void condition(const Expr* e, CxxState& f) {
        const Expr* x = strip(e);
        auto zero = [](const Expr* y) { return y->kind == ExprKind::Int && !y->ival; };
        if (x->kind == ExprKind::Ne && zero(x->b) && x->a->ty->kind == TypeKind::Bool) return condition(x->a, f);
        if (x->kind == ExprKind::LogNot || (x->kind == ExprKind::Eq && zero(x->b) && x->a->ty->kind == TypeKind::Bool)) {
            condition(x->a, f);
            std::swap(st, f);
            return;
        }
        if (x->kind == ExprKind::LogAnd || x->kind == ExprKind::LogOr) {
            CxxState f1, f2;
            condition(x->a, f1);
            if (x->kind == ExprKind::LogOr) std::swap(st, f1);
            condition(x->b, f2);
            if (x->kind == ExprKind::LogAnd) f1.join(f2, x->loc), f = std::move(f1);
            else st.join(f1, x->loc), f = std::move(f2);
            return;
        }
        // (flag = c, ..., flag != 0), which is c: the front end keeps it over the end of the temporaries that c made.
        if (Vec<const Expr*> parts; const Expr* c = flagged(x, parts)) {
            condition(c, f);
            for (int side = 0; side < 2; ++side, std::swap(st, f))
                for (const Expr* p : parts) value(p);
            return;
        }
        value(e);
        f = st;
        compared_with_end(x, f);
        counted(x, f);
        sizes_compared(x, f);
        CxxPlace tested;
        bool yes = false;
        pointer_tested(x, f);
        if (tests(x, &tested, &yes)) st.fill[tested] = yes ? Full : Empty, f.fill[tested] = yes ? Empty : Full;
        if (x->kind == ExprKind::Int) (x->ival ? f : st).dead = true;
    }
    // The end of an expression that is no part of another: what it moved is gone, and so are its temporaries.
    void full() {
        given(0), moves.clear();
        end([&](const CxxLoan& l) { return l.place.root->is_temp && !kept.contains(l.place.root); }, CxxEnd::Temporary, {});
        // Every later copy of the state would carry what they borrow.
        std::erase_if(st.held, [&](const auto& x) { return !kept.contains(x.first) && of_one.contains(x.first); });
        thrown();
        drop_order();
    }
    // The condition of a statement, which ends on both ways out of it.
    void decide(const Expr* e, CxxState& f) {
        condition(e, f);
        const auto gone = giving;
        full(), std::swap(st, f);
        giving = gone, full(), std::swap(st, f);
    }
    // An exception destroys the variables newest first, whatever the code after it would have done: an object whose
    // destructor reads its borrows may never hold one of a later variable.
    void drop_order() {
        UnorderedSet<const Var*> later;
        for (usize s = scopes.size(); s--;)
            for (usize i = scopes[s].size(); i--;) {
                const Var* v = scopes[s][i];
                if (auto it = st.held.find(v); it != st.held.end() && v->ty->is_struct() && ty.drop_reads(v->ty))
                    for (const CxxHeld& h : it->second)
                        if (const Var* x = h.loan.place.root; later.contains(x) || (x->is_temp && !kept.contains(x))) {
                            report(v->loc, 10, "the destructor of " + name(v) + " may read what it borrows, and " + name(x) + " is destroyed first: declare what it borrows before it");
                            break;
                        }
                later.insert(v);
            }
    }
    Var call_copy{}; // stands for the copies of arguments made for a call
    UnorderedSet<const Var*> kept; // temporaries a reference keeps alive
    UnorderedSet<const Var*> of_one; // temporaries that only one full expression names: the front end makes several of some
    void find_of_one(const Stmt* body) {
        UnorderedMap<const Var*, const Expr*> named;
        cxx_each_stmt(body, [&](const Stmt* s) {
            const auto in = [&](const Var* v, const Expr* by) {
                for (; v; v = v->alias)
                    if (auto [it, first] = named.try_emplace(v, by); !first && it->second != by) it->second = nullptr;
            };
            if (s->kind == StmtKind::Decl) in(s->var, nullptr);
            for (const Expr* all : {(const Expr*)s->expr, (const Expr*)s->step_expr()})
                cxx_each(all, [&](const Expr* e) {
                    if (e->kind == ExprKind::Var) in(e->var, all);
                });
        });
        for (auto& [v, s] : named)
            if (s && v->is_temp) of_one.insert(v);
    }

    // The temporary a reference is bound to directly.
    static const Var* bound_temp(const Expr* e) {
        for (;;) {
            if (e->kind == ExprKind::Comma) e = e->b;
            else if (e->kind == ExprKind::Cast && e->a) e = e->a;
            else if (e->kind == ExprKind::Assign && e->a->kind == ExprKind::Var) e = e->b;
            else break;
        }
        if (e->kind != ExprKind::AddrOf) return nullptr;
        e = e->a;
        while (e->kind == ExprKind::Member) e = e->a;
        return e->kind == ExprKind::Var && e->var->is_temp ? e->var : nullptr;
    }

    // The array behind 'il = {a, b}', which lives as long as the variable.
    static const Var* braced(const Expr* e) {
        const Expr* list = strip(e->kind == ExprKind::Assign ? e->b : e);
        while (list->kind == ExprKind::Comma) {
            if (const Expr* x = strip(list->a); x->kind == ExprKind::Comma && x->a->kind == ExprKind::Comma)
                if (const Expr* start = strip(x->a->b); start->kind == ExprKind::Assign && start->a->kind == ExprKind::Member && !start->a->ival) return bound_temp(start->b);
            list = strip(list->b);
        }
        return nullptr;
    }
    void leave(const Vec<const Var*>& gone) {
        for (const Var* v : gone) {
            end([&](const CxxLoan& l) { return l.place.root == v; }, CxxEnd::Scope, {});
            if (ty.ends_with_code(v->ty)) forget_checks();
            st.held.erase(v), st.unset.erase(v);
            std::erase_if(st.moved, [&](auto& m) { return m.first.root == v; });
            std::erase_if(st.fill, [&](auto& m) { return m.first.root == v; });
        }
    }
    // Out of every scope inside the first 'depth', whose variables end on the way.
    void jump(CxxState& to, usize depth) {
        for (usize i = scopes.size(); i-- > depth;) leave({scopes[i].rbegin(), scopes[i].rend()});
        to.join(st);
    }
    // Range-for loops, and the variable each binds to an element.
    UnorderedMap<const Var*, u32> pass_of;
    static const Stmt* first_of(const Stmt* s) {
        while (s && s->kind == StmtKind::Block) s = s->list().empty() ? nullptr : s->list()[0];
        return s;
    }
    static bool from_temp(const Expr* e) {
        for (e = strip(e); e; e = e->a) {
            if (e->kind == ExprKind::Assign || e->kind == ExprKind::Comma) e = e->b;
            if (e->kind == ExprKind::Var) return e->var->is_temp;
            if (e->kind == ExprKind::Call) {
                if (e->args().empty()) return false;
                e = e->args().back();
                if (e->kind == ExprKind::Var) return e->var->is_temp;
            }
        }
        return false;
    }
    void rename(u32 from, u32 to) {
        for (auto& [v, l] : st.held)
            if (std::ranges::any_of(l, [&](const CxxHeld& h) { return std::ranges::contains(h.loan.place.path, from); })) {
                CxxLoans renamed;
                for (CxxHeld h : l) std::ranges::replace(h.loan.place.path, from, to), cxx_add(renamed, {h});
                l = std::move(renamed);
            }
    }
    void loop(const Stmt* s, bool body_first) {
        Exits x{scopes.size()};
        loops.push_back(&x);
        CxxState out{true};
        const auto tested = [&] {
            CxxState f;
            if (s->expr) decide(s->expr, f);
            else f.dead = true;
            out.join(f, s->loc);
        };
        u32 id = ~0u;
        if (const Stmt* d = first_of(s->body); s->kind == StmtKind::For && d && d->kind == StmtKind::Decl && d->var && d->expr && copy_of_ref(d->var) && from_temp(d->expr))
            id = pass_of.try_emplace(d->var, u32(pass_of.size())).first->second;
        // Run again by an outer loop, it visits the same elements again.
        if (id != ~0u) rename(CxxPlace::earlier(id), CxxPlace::elem);
        for (int i = 0;; ++i) {
            // Each round only adds to what is known, so this ends; the limit is for time.
            if (i == 100) cxx_gave_up = true;
            if (cxx_gave_up) break;
            if (id != ~0u) rename(CxxPlace::pass(id), CxxPlace::earlier(id));
            const CxxState before = st;
            if (!body_first) tested();
            stmt(s->body);
            st.join(x.cont);
            if (s->step_expr() && !st.dead) value(s->step_expr()), full();
            if (body_first) tested();
            if (id != ~0u) rename(CxxPlace::pass(id), CxxPlace::earlier(id));
            st.join(before, s->loc);
            if (st.same(before)) break;
        }
        out.join(x.brk, s->loc);
        st = std::move(out);
        loops.pop_back();
    }

    // The borrows held after a statement (--strict-dump).
    void trace(const Stmt* s) const {
        String o = "  after " + std::to_string(file_line(s->loc.line)) + (st.dead ? " (left)" : "");
        auto place = [&](const CxxPlace& x) {
            String r = name(x.root);
            for (u32 k : x.path) r += k == CxxPlace::elem ? "[]" : k == CxxPlace::target ? "*" : "." + std::to_string(k);
            return r;
        };
        for (auto& [v, l] : st.held) {
            o += "; " + name(v) + " ->";
            for (const CxxHeld& h : l) o += " " + place(h.loan.place) + (h.loan.iter ? "i" : "") + (h.end == CxxEnd::Live ? "" : "!" + std::to_string(int(h.end)));
        }
        for (auto& [m, at] : st.moved) o += "; moved " + place(m);
        o += "\n";
        std::fwrite(o.data(), 1, o.size(), stdout);
    }
    void stmt(const Stmt* s) {
        if (s && cxx_unit.sites.contains(CxxUnit::key(s->loc))) now = seen = s->loc;
        walk(s);
        if (strict_dump && s && s->kind != StmtKind::Block) trace(s);
    }
    // What 'inside' declares ends after it, when it is a scope.
    void scoped(bool scope, const auto& inside) {
        if (scope) scopes.emplace_back();
        inside();
        if (!scope) return;
        Vec<const Var*> gone = std::move(scopes.back());
        scopes.pop_back();
        std::ranges::reverse(gone);
        leave(gone);
    }
    void block(const Stmt* s) {
        stmt(s->init), stmt(s->body);
        for (const Stmt* x : s->list()) stmt(x);
    }
    // What no declaration may do with its value, whatever that borrows.
    void declared_refused(const Stmt* s, const Var* v, SrcLoc at) {
        const bool ref = v->ty->kind == TypeKind::Ref;
        listed(v);
        if (!v->is_temp && ty.is(CxxTypes::pointee(v->ty), CxxIs::Inserter, CxxIs::StreamIterator)) report(at, 77, "the call this is given to would not show what it adds to: make it where it is used");
        if (ref && v->ty->base->kind == TypeKind::Bool)
            if (const Expr* z = strip(s->expr->kind == ExprKind::Assign ? s->expr->b : s->expr); z->kind == ExprKind::Add && strip(z->a)->kind == ExprKind::Member && CxxTypes::bare(strip(z->a)->a->ty)->is_vector())
                report(v->loc, 26, "an element of std::vector<bool> is a reference to a bit, which nothing follows: use std::vector<char>");
        if (ref && bound_temp(s->expr) && picks(v)) report(v->loc, 215, "this refers to one of the arguments, a temporary that is gone after the statement: copy the value, without the '&'");
        if (const CxxClass* k = ty.cls(v->ty); k && !v->is_temp && k->is(CxxIs::Pair, CxxIs::Tuple) && !v->ty->sd->bindings.empty())
            for (auto& [b, x] : v->ty->sd->bindings)
                if (const CxxClass* q = x.ty ? ty.cls(x.ty) : nullptr; q && q->view && q->is(CxxIs::Iterator))
                    report(at, 26, "nothing follows how long the iterator in this pair stays valid: keep only the bool, or call find after the insert");
    }
    void lambda_kept(const Stmt* s, const Var* v, const CxxLoans& loans) {
        const bool ref = v->ty->kind == TypeKind::Ref;
        if (const CxxClass* k = ty.cls(CxxTypes::pointee(v->ty)); k && k->closure && k->borrows && !v->is_temp && v->name && v->ty->kind != TypeKind::Ptr) {
            const Expr* from = strip(s->expr);
            while (from->kind == ExprKind::Assign || from->kind == ExprKind::AddrOf) from = strip(from->kind == ExprKind::Assign ? from->b : from->a);
            if (ref || (from->kind == ExprKind::Var && !from->var->is_temp && CxxTypes::bare(from->ty) == CxxTypes::bare(v->ty)) || captures_fault(v->ty, true)) report(v->loc, kept_lambda);
        }
        // The lambda may read what it captured whenever it runs.
        if (const CxxClass* k = ty.cls(v->ty); k && k->closure)
            for (const CxxHeld& h : CxxLoans(loans)) read(h.loan.place, s->loc, true);
    }
    // The element a range-for is at is not the one it was at before.
    void this_pass(const Var* v) {
        const auto it = pass_of.find(v);
        const auto l = st.held.find(v);
        if (it == pass_of.end() || l == st.held.end()) return;
        for (CxxHeld& h : l->second) {
            Vec<u32>& path = h.loan.place.path;
            if (h.loan.place.cut_short()) continue; // it stands for elements of other passes too
            if (!path.empty() && path.back() == CxxPlace::elem) path.back() = CxxPlace::pass(it->second);
            else path.push_back(CxxPlace::pass(it->second));
        }
        cxx_once(l->second);
    }
    void declare(const Stmt* s) {
        const Var* v = s->var;
        if (!v) return;
        const SrcLoc at = cxx_unit.sites.contains(CxxUnit::key(v->loc)) ? v->loc : s->loc;
        if (!v->is_temp && is_local(v) && !scopes.empty()) scopes.back().push_back(v);
        if (const String bad = v->is_temp || v->ty->kind == TypeKind::Ref ? String() : ty.unlisted(v->ty); !bad.empty()) report(at, 28, "'" + bad + "' is not on the list of library classes known to be safe: use another class");
        if (ty.drops_several(v->ty)) report(at, 27, "the destructor of one of the __unsafe objects in here could free what another still borrows: hold them in variables of their own, or in one std::optional each");
        if (!ty.followed(v->ty) && !own_temp(v)) report(at, CxxTypes::not_followed);
        if (v->ty->is_scalar() && is_local(v) && !v->is_temp && v->name) st.unset[v] = {}; // in its own initializer too: 'int x = x;'
        if (!s->expr || (v->ty->is_struct() && s->expr->kind == ExprKind::Int)) {
            st.held.erase(v);
            if (!v->is_temp && v->name && is_local(v) && !v->ty->is_scalar() && ty.starts_unset(v->ty)) report(v->loc, 218, name(v) + " starts as whatever was in memory: give it a value, as in 'std::array<int, 3> a{};'");
            return;
        }
        const bool ref = v->ty->kind == TypeKind::Ref;
        std::erase_if(st.moved, [&](auto& m) { return m.first.root == v; }); // in the last round of a loop
        if (ref && from_exception(s->expr)) return void(caught.insert(v));
        declared_refused(s, v, at);
        if (v->ty->kind == TypeKind::Ptr && library_pointer(s->expr)) iterators.insert(v);
        const Var* t = ref ? bound_temp(s->expr) : ty.is(v->ty, CxxIs::InitList) ? braced(s->expr) : nullptr;
        if (t) {
            kept.insert(t);
            if (!scopes.empty()) scopes.back().push_back(t);
        }
        if (v->ty->is_struct() && !v->is_temp && v->name && names_itself(v)) report(v->loc, 218, name(v) + " is named in its own initializer, where it is not built yet: use another name");
        CxxValue x = value(s->expr);
        note_text(v, s->expr);
        if (const CxxClass* k = ty.cls(v->ty); k && !k->std && !k->closure && !v->is_temp && std::ranges::any_of(CxxTypes::bare(v->ty)->sd->fields, [](const Field& f) { return f.init || f.init_pos; })) forget_checks();
        lambda_kept(s, v, x.loans);
        const Expr* top = strip(s->expr);
        if (const CxxClass* k = ty.cls(v->ty); smart(k) || fallible(k)) {
            const Expr* from = top;
            while (from->kind == ExprKind::Comma) from = strip(from->b);
            if (from->kind == ExprKind::Var && from->var != v) st.fill[{v, {}}] = fill({from->var, {}}, k);
        }
        if (v->ty->kind == TypeKind::Ptr && top->kind != ExprKind::Assign) note_pointer(v, s->expr);
        if (ty.borrows(v->ty) && !(top->kind == ExprKind::Assign && top->a->kind == ExprKind::Var && top->a->var == v) && !x.loans.empty()
            && !initialized_by_call(top, v))
            set(v, ty.writes(v->ty) ? x.loans : read_only(x.loans));
        placed(v, s->expr);
        if (const Expr* from = object(top->kind == ExprKind::Assign ? top->b : top); ref && !(from->kind == ExprKind::Var && from->var == v)) refers_to[v] = from;
        if (ref) reference_from(s->expr), hand_out(st.held[v], v->ty, s->loc);
        if (top->kind == ExprKind::Assign && top->a->kind == ExprKind::Var && top->a->var == v) top = strip(top->b);
        if (repoints(v) && top->kind == ExprKind::AddrOf && top->a->kind == ExprKind::Var)
            report(v->loc, 82, "a write through this reference could make " + name(top->a->var) + " point at something shorter-lived: use the variable itself");
        this_pass(v);
        made_view(v, s->expr);
        st.unset.erase(v);
        full();
    }
    void return_from(const Stmt* s) {
        if (s->expr || ret) picks_own(s);
        referring = s->expr && refers(fn->ty->base);
        CxxValue v = value(s->expr);
        if (s->expr && fn->ty->base->kind == TypeKind::Ref) reference_from(s->expr);
        if (s->expr) hand_out(v.loans, fn->ty->base, s->loc, cxx_unit.fn(fn->loc) && cxx_unit.fn(fn->loc)->nullable);
        returns(v.loans, s->loc);
        left_behind();
        if (ret) returns_empty(s->loc), returns(held(ret), s->loc);
        full();
        st.dead = true;
    }
    void switch_on(const Stmt* s) {
        stmt(s->init);
        value(s->expr), full();
        const CxxState entry = st;
        Exits x{.depth = scopes.size(), .entry = &entry};
        loops.push_back(&x);
        bool dflt = false;
        st.dead = true;
        walk_cases(s->body, dflt);
        loops.pop_back();
        if (x.cases != s->list().size()) report(s->loc, 220, "a case inside another statement of the switch is not checked: put each case in the switch's own braces");
        st.join(x.brk, s->loc);
        if (dflt) return;
        CxxState none = entry;
        none.unnamed = p.covers_enum(s); // an enum can hold a number that no case names
        st.join(none, s->loc);
    }
    void try_block(const Stmt* s) {
        const CxxState before = st;
        CxxState thrown = st;
        tries.push_back(&thrown);
        stmt(s->body);
        tries.pop_back();
        CxxState out = std::move(st);
        // Going through a reference from before the try is still that reference's borrow.
        UnorderedSet<u64> earlier;
        for (auto& [v, l] : before.held)
            for (const CxxHeld& h : l) earlier.insert(CxxUnit::key(h.loan.at));
        for (auto& [v, l] : thrown.held) {
            for (CxxHeld& h : l)
                if (h.end == CxxEnd::Live && !h.loan.place.from_caller() && !earlier.contains(CxxUnit::key(h.loan.at))) h.end = CxxEnd::Handler;
            cxx_once(l);
        }
        Vec<const Stmt*> handlers(s->list().begin(), s->list().end());
        if (s->init) handlers.push_back(s->init);
        for (const Stmt* h : handlers) {
            st = thrown;
            scoped(true, [&] { stmt(h); });
            out.join(st, s->loc);
        }
        st = std::move(out);
    }
    // The return of an empty class is left in the tree as its value alone.
    void empty_result(const Expr* e) {
        if (e->kind != ExprKind::Cast || e->ty->kind != TypeKind::Void || !e->a->ty->is_struct() || Types::unqual(e->a->ty) != Types::unqual(ret->ty->base)) return;
        const Expr* v = strip(e->a);
        while (v->kind == ExprKind::Comma) v = strip(v->b);
        if (v->is_lvalue())
            for (const CxxPlace& x : places(v)) {
                if (const CxxClass* k = ty.cls(v->ty); smart(k)) st.fill[{ret, {}}] = fill(x, k);
                if (auto it = st.held.find(x.root); it != st.held.end()) st.held[ret] = it->second;
            }
    }
    // The copy of an iterator with no fields is not in the tree, so where it went is taken from the loop's test.
    void bare_iterators(const Stmt* s) {
        if (!s->init || !s->init->expr || s->init->expr->kind != ExprKind::Comma || !s->expr) return;
        for (const Expr* c = strip(s->expr); c; c = c->a ? strip(c->a) : nullptr)
            if (c->kind == ExprKind::Call && c->args().size() == 2) {
                const Expr* from[2] = {s->init->expr->a, s->init->expr->b};
                for (int k = 0; k < 2; ++k)
                    if (const Expr* o = strip(c->args()[usize(k)]); from[k] && o->kind == ExprKind::AddrOf && o->a->kind == ExprKind::Var && o->a->var->is_temp && !st.held.contains(o->a->var))
                        if (CxxLoans l = value_quiet(from[k]).loans; !l.empty()) kept.insert(o->a->var), set(o->a->var, l);
                break;
            }
    }
    void walk(const Stmt* s) {
        if (!s || st.dead) return;
        switch (s->kind) {
            case StmtKind::Block: return scoped(s->is_default, [&] { block(s); });
            case StmtKind::Decl: return declare(s);
            case StmtKind::Expr: case StmtKind::Empty: // a deduced result is stored by an empty statement
                if (!s->expr) return; // ';'
                value(s->expr);
                if (fn->is_ctor) built_empty(s->expr);
                if (ret) empty_result(s->expr);
                full();
                return;
            case StmtKind::If: {
                stmt(s->init);
                CxxState f;
                decide(s->expr, f);
                stmt(s->body);
                std::swap(st, f);
                stmt(s->else_stmt());
                st.join(f, s->loc);
                return;
            }
            case StmtKind::While:
                stmt(s->init);
                bare_iterators(s);
                return loop(s, false);
            case StmtKind::DoWhile: return loop(s, true);
            case StmtKind::For:
                if (s->init && s->init->kind == StmtKind::Expr) front_end_loop(s->init->expr);
                stmt(s->init);
                return loop(s, false);
            case StmtKind::Return: return return_from(s);
            case StmtKind::Break:
                if (!loops.empty()) {
                    if (loops.back()->entry)
                        for (auto& [v, u] : st.unset)
                            if (!u.at.line) u.at = in_case;
                    jump(loops.back()->brk, loops.back()->depth);
                }
                st.dead = true;
                return;
            case StmtKind::Continue:
                for (usize i = loops.size(); i-- > 0;)
                    if (!loops[i]->entry) {
                        jump(loops[i]->cont, loops[i]->depth);
                        break;
                    }
                st.dead = true;
                return;
            case StmtKind::Switch: return switch_on(s);
            case StmtKind::Try: return try_block(s);
            case StmtKind::Case: case StmtKind::Label: return stmt(s->body);
            default: return;
        }
    }
    static constexpr CxxSays kept_lambda = {215, "nothing follows what this lambda refers to while it is kept: capture by value, or write it where an algorithm calls it"};
    // The closure the front end makes of a coroutine's body, over the copies its frame keeps.
    static bool coroutine_body(const Type* t) {
        return t->is_struct() && t->sd && std::ranges::any_of(t->sd->methods, CxxTypes::coroutine);
    }
    static constexpr CxxSays changing_lambda = {76, "this lambda could change an object while the code around it still refers into it: capture by value, or write the code here without a lambda"};
    // What is wrong with what a lambda refers to. One kept in a variable may refer to this function's own variables,
    // each by its own name; one called where it is written, to numbers and const objects. Either may refer to const parameters.
    const CxxSays* captures_fault(const Type* closure, bool kept) {
        closure = CxxTypes::pointee(closure);
        auto it = p.strict_cxx_captures_.find(closure->sd);
        if (it == p.strict_cxx_captures_.end() || coroutine_body(closure)) return nullptr;
        const bool renames = std::ranges::any_of(it->second, [](const auto& c) { return c.renamed; });
        for (const auto& c : it->second) {
            if (interner().name(c.var->name) == "this") {
                if (c.field->kind == TypeKind::Ptr && !fn->const_method) return &kept_lambda;
                continue;
            }
            const Type *held = CxxTypes::bare(c.var->ty), *t = held->kind == TypeKind::Ref ? CxxTypes::bare(held->base) : held;
            if (ty.borrows(t)) return &kept_lambda;
            const bool refers = held->kind == TypeKind::Ref && !held->copy_in;
            const bool is_const = CxxTypes::is_const(t) || (c.var->cv & Var::obj_const) || (refers && (CxxTypes::is_const(held->base) || (held->pcv & 1)));
            if (!c.by_ref || (refers && is_const && std::ranges::contains(fn->params, c.var))) continue;
            if (kept ? renames || refers : !is_const && !t->is_scalar()) return kept ? &kept_lambda : &changing_lambda;
        }
        return nullptr;
    }
    // Where v is named in its declaration.
    usize named_at(const Var* v) {
        usize i = cxx_token(p.toks_, p.user_start_, v->loc);
        for (usize end = i + 6; i && i < end; ++i)
            if (p.toks_[i].kind == Tok::Ident && p.toks_[i].sym == v->name) return i;
        return 0;
    }
    // Made by the front end for a library call, not by a structured binding.
    bool own_temp(const Var* v) {
        if (!v->is_temp) return false;
        const usize i = cxx_token(p.toks_, p.user_start_, v->loc);
        for (usize k = i; i && k < i + 5 && p.toks_[k].kind != Tok::Assign && p.toks_[k].kind != Tok::LParen && p.toks_[k].kind != Tok::Semi; ++k)
            if (p.toks_[k].kind == Tok::LBrack) return false;
        return true;
    }
    // 'for (std::string_view x : {...})'
    void listed(const Var* v) {
        const usize i = v->name && !v->is_temp ? named_at(v) : 0;
        if (i && p.toks_[i + 1].kind == Tok::Colon && p.toks_[i + 2].kind == Tok::LBrace && (ty.borrows(v->ty) || p.toks_[i + 3].kind == Tok::StrLit))
            report(v->loc, 67, "nothing follows what the views in a braced list point to: loop over a std::array");
    }
    // 'return std::max(a, b);' refers to a or b, the function's own copies, even where the result is a copy of one.
    void picks_own(const Stmt* s) {
        const auto& t = p.toks_;
        usize i = cxx_token(t, p.user_start_, s->loc);
        if (!i || t[i].kind != Tok::KwReturn || !ty.borrows(ret ? CxxTypes::pointee(ret->ty) : fn->ty->base)) return;
        for (++i; t[i].kind == Tok::Ident && t[i + 1].kind == Tok::ColonColon;) i += 2;
        if (t[i].kind != Tok::Ident || t[i + 1].kind != Tok::LParen || !cxx_lib_acts(interner().name(t[i].sym)).any(CxxAct::Picks)) return;
        const auto own = [&](const Var* v, u32 name) { return v && v->name == name && v->ty->kind != TypeKind::Ptr && (v->ty->kind != TypeKind::Ref || copy_param(v)); };
        for (usize k = i + 2, e = p.closer(i + 1); k < e; ++k)
            if (t[k].kind == Tok::Ident && t[k - 1].kind != Tok::Dot && t[k - 1].kind != Tok::Arrow && (std::ranges::any_of(fn->params, [&](const Var* v) { return own(v, t[k].sym); })
                    || std::ranges::any_of(scopes, [&](auto& in) { return std::ranges::any_of(in, [&](const Var* v) { return own(v, t[k].sym); }); })))
                return report(s->loc, 215, "this result refers to a copy that ends with the function: compare the two and return one by name");
    }
    // 'const int &r = std::max(...)'
    bool picks(const Var* v) {
        const auto& t = p.toks_;
        usize i = v->name && !v->is_temp ? named_at(v) : 0;
        if (!i || t[++i].kind != Tok::Assign) return false;
        for (++i; t[i].kind == Tok::Ident && t[i + 1].kind == Tok::ColonColon;) i += 2;
        return t[i].kind == Tok::Ident && t[i + 1].kind == Tok::LParen && cxx_lib_acts(interner().name(t[i].sym)).any(CxxAct::Picks);
    }
    SrcLoc in_case{};
    void walk_cases(const Stmt* s, bool& dflt) {
        Exits& to = *loops.back();
        if (!s) return;
        if (s->kind == StmtKind::Case) {
            dflt |= s->is_default, ++to.cases;
            in_case = s->loc;
            // It jumps over the declarations between the switch and here, which leaves those variables unset.
            CxxState entry = *to.entry;
            for (usize i = to.depth; i < scopes.size(); ++i)
                for (const Var* v : scopes[i])
                    if (v->ty->is_scalar() && v->name && !v->is_temp) entry.unset[v] = {};
            st.join(entry);
            return walk_cases(s->body, dflt);
        }
        if (s->kind == StmtKind::Decl && st.dead) {
            // No path gets to it, and the cases after it can still name the variable.
            st = *to.entry, stmt(s);
            st.dead = true;
            return;
        }
        if (s->kind != StmtKind::Block) return stmt(s);
        scoped(s->is_default, [&] {
            for (const Stmt* x : s->list()) walk_cases(x, dflt);
        });
    }
    static bool initialized_by_call(const Expr* e, const Var* v) {
        while (e->kind == ExprKind::Comma) e = e->b;
        return e->kind == ExprKind::Var && e->var == v;
    }
    void returns_empty(SrcLoc at) {
        const CxxFnFacts* f = cxx_unit.fn(fn->loc);
        const CxxClass* k = ty.cls(CxxTypes::pointee(ret->ty));
        if (!smart(k) || (f && f->nullable) || ty.overrides_nullable(fn)) return;
        if (auto it = st.fill.find({ret, {}}); it != st.fill.end() && it->second > Full)
            report(at, 216, "this may return an empty pointer, and callers do not check the result: return std::make_unique(...) or a pointer checked "
                       "first, or declare the result _Nullable");
    }
    // What the function leaves in the caller's objects has to outlive it.
    void left_behind() {
        const CxxFnFacts* facts = cxx_unit.fn(fn->loc);
        for (usize i = 0; i < fn->params.size(); ++i) {
            const Var* v = fn->params[i];
            if (!v || v == ret || v == frame || !copy_of_ref(v) || copy_param(v) || by_capture(v)) continue;
            auto it = st.held.find(v);
            if (it == st.held.end()) continue;
            const CxxClass* of = ty.cls(CxxTypes::pointee(v->ty));
            const bool known = of && of->keeps_all; // callers take it to keep whatever it was given
            for (const CxxHeld& h : CxxLoans(it->second)) {
                const Var* x = h.loan.place.root;
                if (h.end == CxxEnd::Scope || h.end == CxxEnd::Temporary) use({h});
                // Copying or moving the object leaves such a borrow in the old one, and callers cannot see it.
                else if (x == v && fn->cls && !fn->is_static && i + 1 == fn->hidden && h.loan.place.path.size() > 1)
                    report(h.loan.at, 7, "the object keeps a borrow of its own storage, which a copy or a later change of it leaves dangling: store an index");
                else if (h.end == CxxEnd::Live && is_local(x) && !h.loan.place.from_caller() && x != v)
                    report(h.loan.at, 215, "this stores a borrow of " + name(x) + " in an object of the caller, and " + name(x) + " is destroyed when the function returns: store the value itself");
                else if (known) continue;
                else if (const usize j = CxxTypes::param_index(fn, x) - fn->hidden; h.loan.place.from_caller() && x != v && j < fn->params.size() - fn->hidden && !(facts && std::ranges::contains(facts->stores, int(j), &Pair<int, u32>::first))) {
                    // A caller knows that a method may keep the views it is given, not that it may keep what a plain reference is to.
                    if (fn->cls && !fn->is_static && !fn->is_ctor && i + 1 == fn->hidden && x->ty->kind == TypeKind::Ref && !ty.borrows(x->ty->base))
                        report(ty.param_loc(fn, facts, j), 103, "the object keeps a borrow of this parameter, which callers cannot see: annotate it [[clang::lifetime_capture_by(this)]], or take a view");
                    else if (i >= fn->hidden && v->ty->kind == TypeKind::Ref && !v->ty->rref)
                        report(ty.param_loc(fn, facts, j), 13, "the function stores a borrow of this parameter in " + name(v) + ", which callers cannot see: annotate it [[clang::lifetime_capture_by("
                            + String(interner().name(v->name)) + ")]], or return the new value");
                }
            }
        }
    }
    // Whether callers take the result to borrow from this parameter. Without annotations, a method's result borrows from its
    // object, and a function's from the parameters of the result's type if there are any, else from all.
    bool lent(const Var* v) {
        const CxxFnFacts* f = cxx_unit.fn(fn->loc);
        const Type* r = CxxTypes::pointee(ret ? ret->ty : fn->ty->base);
        if ((fn->cls && fn->cls->sd->is_closure) || frame || fn->is_ctor || by_capture(v) || cxx_unit.in_unsafe(fn->loc)) return true;
        // Every caller of a function only this file has sees what its body returns.
        for (usize i = cxx_token(p.toks_, p.user_start_, fn->loc); !fn->cls && i >= p.user_start_ && p.toks_[i].kind != Tok::Semi && p.toks_[i].kind != Tok::RBrace && p.toks_[i].kind != Tok::LBrace; --i)
            if (p.toks_[i].kind == Tok::KwStatic) return true;
        const StringView n = interner().name(fn->method ? fn->method : fn->name);
        const bool method = fn->cls && !fn->is_static;
        const usize i = CxxTypes::param_index(fn, v);
        if (i >= fn->params.size()) return true;
        const bool self = method && i + 1 == fn->hidden;
        if (f && f->says_borrows()) return f->borrows_from(self ? 0 : i - fn->hidden + 1);
        if (method && cxx_operator(n) != CxxOp::Call) return self;
        const auto same = [&](usize k) { return CxxTypes::pointee(fn->ty->params[k]) == r; };
        bool any = false;
        for (usize k = fn->hidden; k < fn->ty->params.size(); ++k) any |= ty.borrows(fn->ty->params[k]) && same(k);
        return !any || (i < fn->ty->params.size() && same(i));
    }
    u64 given_back = 0; // the parameters a result has borrowed from, from the first that is not the result itself
    // Leaves for the callers which arguments the result borrows from.
    void lends(const Type* result) {
        if (frame || cxx_gave_up || fn->is_ctor || (fn->cls && fn->cls->sd->is_closure)) return; // an object keeps what it was built from
        if (const CxxClass* k = ty.cls(result); k && cxx_unit.coroutine_types.contains(k->name)) return; // its frame keeps them all
        // What a view behind a reference refers to is not known here.
        for (usize i = 0, at = 0; i < fn->params.size(); ++i)
            if (const Var* v = fn->params[i]; v != ret)
                given_back |= u64(v && v->ty->kind != TypeKind::Struct && !copy_param(v) && ty.borrows(CxxTypes::pointee(v->ty))) << min(at++, usize(63));
        cxx_unit.returned[fn] = given_back;
    }
    // Callers keep alive what a view refers to, and not the view: a method may hand out a reference to its object's own field,
    // which its caller sees made, and nothing else may hand on a borrow taken through a reference to a view.
    void of_view(const CxxPlace& x, SrcLoc at) {
        const CxxClass* k = x.root->ty->kind == TypeKind::Struct ? nullptr : ty.cls(CxxTypes::pointee(x.root->ty));
        if (!k || k->std || k->closure || copy_param(x.root) || x.path.size() < 2 || !ty.view_class(CxxTypes::pointee(x.root->ty)->sd) || (k->facts && !k->facts->lifetimes.empty())) return;
        if (x.root->name != S_this) report(at, 6, "what " + name(x.root) + " refers to may be a temporary view: take the view itself, without the '&'");
        else if (fn->ty->base->kind != TypeKind::Ref && std::ranges::find(x.path.begin() + 1, x.path.end(), u32(CxxPlace::target)) == x.path.end())
            report(at, 5, "this points into the view object itself, which may end before what it refers to: return the value");
    }
    // A method says for which of its class's lifetimes each borrow in the result is: the field it is read from has one, and a call
    // to such a method gives one. Anything else is the whole object, whose lifetimes keep their names.
    void for_lifetime(const CxxHeld& h, SrcLoc at) {
        const CxxFnFacts* said = cxx_unit.fn(fn->loc);
        if (!said || std::ranges::none_of(said->binds, [&](auto& b) { return said->of_class(b.second); })) return;
        CxxPlace own = h.loan.place;
        own.path.resize(min(own.path.size(), usize(2)));
        const u32* field = own.path.size() > 1 ? field_of(own).lifetime() : nullptr;
        if (std::ranges::none_of(said->binds, [&](auto& b) { return field ? b.second == *field && (!h.lifetime || b.first == h.lifetime) : h.lifetime ? b.second == h.lifetime : b.first == b.second; }))
            report(at, 9, "the function's [[clang::lifetimes]] does not say that the result borrows this, so callers would not keep it alive: name the lifetime it has");
    }
    void returns(const CxxLoans& l, SrcLoc at) {
        use(l);
        for (const CxxHeld& h : l) {
            const Var* v = h.loan.place.root;
            for (usize i = 0, at = 0; i < fn->params.size(); ++i)
                if (fn->params[i] != ret) given_back |= u64(fn->params[i] == v) << min(at++, usize(63));
            if (h.end == CxxEnd::Live && h.loan.place.from_caller()) of_view(h.loan.place, at);
            if (v && v->name == S_this) for_lifetime(h, at);
            if (h.end == CxxEnd::Live && h.loan.place.from_caller() && !lent(v)) report(at, 215, "callers do not know that the result borrows from " + name(v) + ": annotate that parameter [[clang::lifetimebound]]");
            if (h.end == CxxEnd::Live && is_local(v) && !h.loan.place.from_caller())
                report(h.loan.at.line ? h.loan.at : at, 215, "this returns a borrow of " + name(v) + ", which is destroyed when the function returns: return the value itself");
        }
    }

    // 'S s = s + "a";', which reads s before it is built.
    bool names_itself(const Var* v) {
        const auto& t = p.toks_;
        usize i = cxx_token(t, p.user_start_, v->loc);
        for (usize end = i + 32; i && i < end && !(t[i].kind == Tok::Ident && t[i].sym == v->name); ++i)
            if (t[i].kind == Tok::Semi || t[i].kind == Tok::Eof) return false;
        if (!i || t[i].sym != v->name || (t[i + 1].kind != Tok::Assign && t[i + 1].kind != Tok::LParen && t[i + 1].kind != Tok::LBrace)) return false;
        const usize end = t[i + 1].kind == Tok::Assign ? t.size() : p.closer(i + 1);
        usize group = 0; // up to here, inside brackets
        for (++i; i < end && (i < group || (t[i].kind != Tok::Semi && t[i].kind != Tok::Comma && t[i].kind != Tok::RParen)); ++i) {
            if (t[i].kind == Tok::Ident && t[i].sym == v->name && t[i - 1].kind != Tok::Dot && t[i - 1].kind != Tok::Arrow && t[i - 1].kind != Tok::ColonColon && t[i + 1].kind != Tok::ColonColon) return true;
            if (i >= group && (t[i].kind == Tok::LParen || t[i].kind == Tok::LBrace)) group = p.closer(i) + 1;
        }
        return false;
    }
    bool stops_at_end = false; // only a value that its enum has no name for gets there, so the program stops
    // The end of a body that has to return a value. A switch that leaves values out gets there too.
    void reaches_end(SrcLoc end) {
        const Type* r = ret ? CxxTypes::pointee(ret->ty) : fn->ty->base;
        if (st.dead || frame || r->kind == TypeKind::Void || fn->is_ctor || fn->method == S_dtor || fn->body_errors || CxxTypes::is_main(fn)) return;
        if (st.unnamed) return void(stops_at_end = true);
        report(end, 227, "this function can reach its end without returning a value: return a value on every path");
    }
    // A lambda that empties a capture finds it so the next time: its body is walked again from there. A coroutine runs once.
    void called_again(const Stmt* body, SrcLoc closing) {
        if (!fn->cls || !fn->cls->sd->is_closure) return;
        UnorderedSet<u32>& names = cxx_unit.empties[fn->cls->sd];
        for (u32 at : emptied)
            if (const CxxFieldAt f = ty.field_at(fn->cls->sd, at)) names.insert(f->name);
        if (emptied.empty() || !emptied_before.empty() || frame) return;
        CxxFlow again{p, fn, ty};
        again.emptied_before = emptied, again.reported = reported;
        again.run(body, closing);
    }
    void run(const Stmt* body, SrcLoc closing) {
        const CxxFnFacts* facts = cxx_unit.fn(fn->loc);
        for (usize i = 0; i < fn->params.size(); ++i) {
            const Var* v = fn->params[i];
            if (!v) continue;
            if (interner().name(v->name) == "__ret") {
                ret = v;
                continue;
            }
            if (interner().name(v->name) == "__ftl_pr") frame = fn->params[0];
            const SrcLoc at = i < fn->hidden ? fn->loc : ty.param_loc(fn, facts, i - fn->hidden);
            if (!ty.borrows(copy_param(v) ? v->ty->base : v->ty)) continue;
            const bool view = v->ty->kind == TypeKind::Struct || copy_param(v);
            if (view && i >= fn->hidden && ty.ends_with_code(copy_param(v) ? v->ty->base : v->ty, true))
                report(at, 21, "callers destroy their copy of this parameter after what the function gives it to borrow, and its destructor runs code: take a reference");
            lent_at.insert(CxxUnit::key(at));
            st.held[v] = {{{{v, {CxxPlace::target}}, at, iterator(CxxTypes::pointee(v->ty)), !view || ty.writes(copy_param(v) ? v->ty->base : v->ty)}}};
        }
        call_copy.ty = int_type, call_copy.is_temp = 1;
        whole = body;
        cxx_gave_up = false;
        proving = asked_to_prove();
        find_of_one(body);
        stmt(body);
        if (cxx_gave_up) cxx_error(fn->loc, 220, "this function is too complicated to check what it borrows; split it up");
        for (auto& [f, at] : checked)
            if (std::ranges::contains(handed, f))
                report(at, 216, "a reference made in this function could empty member '" + String(interner().name(f->name)) + "', so a check of it does not hold: do not make a non-const reference to it");
        reaches_end(closing);
        if (!st.dead) left_behind();
        lends(ret ? ret->ty->base : fn->ty->base);
        called_again(body, closing);
    }
};

}
