// MIT License, see LICENSE
// --strict: a pointer that may be null is tested before it is used, and null never
// reaches a place declared nonnull.
//
// One walk over a body carries what is known about each place (a variable, or a
// field reached from one) and joins it where paths meet. States at loop heads and
// labels only ever lose facts, so the walk is repeated until none of them changes,
// and errors come from one last walk over the settled states.

#include "front/parser_impl.h"

namespace Ftl {

namespace {

// Unset is a pointer that was declared and given nothing: null to whoever reads it,
// but its address may go to a function that fills it in.
enum Nullness : u8 { NullUnknown, NonNull, MayBeNull, Unset, Unchecked };

// Places are nodes of a tree: 'd->a[i].z' is the field z of element i of what
// field a of what d points to.
struct Place {
    enum Kind : u8 { Root, Field, Deref, Elem, VarElem };
    u32 up = 0;
    Kind kind = Root;
    bool elem = false; // an index is on the way here
    u64 off = 0;       // Field, Elem: bytes
    const Var* var = nullptr;
    const StructDef* sd = nullptr;
    Vec<u32> kids;
};

using PlacePair = Pair<u32, u32>;

// What a flag (or a pointer) says about other places when it is tested.
struct Implied {
    u32 flag = 0;
    bool boolean = false; // the flag holds 0 or 1
    Vec<u32> yes, no;     // nonnull when the flag is nonzero, when it is zero
    bool operator==(const Implied&) const = default;
};

struct NullState {
    bool live = true;
    Vec<u8> null;        // by place; missing means NullUnknown: what the declaration says holds
    Vec<PlacePair> same; // both hold the same pointer
    Vec<PlacePair> to;   // the first points to the second
    Vec<Implied> flags;
    u8 at(u32 p) const { return p < null.size() ? null[p] : u8(NullUnknown); }
    void set(u32 p, u8 n) {
        if (p >= null.size()) null.resize(p + 1, NullUnknown);
        null[p] = n;
    }
    bool operator==(const NullState&) const = default;
};

struct NullValue {
    u8 null = NonNull;
    bool zero = false;    // a constant 0 or null
    bool boolean = false; // 0 or 1
    bool plain_var = false;
    u32 place = 0; // where it was read from
    u32 obj = 0;   // what it points to
    Vec<u32> yes, no;
    u32 when = 0; // nonnull exactly when this flag is nonzero (or zero, with when_not)
    bool when_not = false;
};

bool is_null_int(const Expr* e) { return e && e->kind == ExprKind::Int && e->ival == 0; }

// Whether a braced list as written holds a pointer constant: '{NULL}' is null
// on purpose, '{0}' is how a whole object is zeroed before it is filled in.
bool spells_null(const Expr* e) {
    if (!e) return false;
    if (e->kind == ExprKind::Desig) return spells_null(e->a);
    if (e->kind == ExprKind::InitList) return any_of(e->args(), spells_null);
    return is_null_int(e) && e->ty && e->ty->is_ptr();
}

bool all_zero(const Expr* e) {
    if (e->kind == ExprKind::InitList) return none_of(e->args(), [](const Expr* x) { return !all_zero(x); });
    return is_null_int(e);
}

bool left_out(const Expr* list, usize i) {
    if (i >= list->args().size()) return true;
    const Expr* e = list->args()[i];
    return e->kind == ExprKind::InitList && e->ty && e->ty->kind == TypeKind::Void && e->args().empty();
}

const Expr* skip_casts(const Expr* e) {
    while (e->kind == ExprKind::Cast) e = e->a;
    return e;
}

bool null_volatile(const Expr* e) { return obj_vol(e) || (e->ty && e->ty->vol); }

bool never_returns(const Func* f) {
    if (f->attrs & FnAttr::NoReturn) return true;
    StringView n = interner().name(f->name);
    if (f->runtime && (n == "abort" || n == "exit" || n == "_exit" || n == "_Exit" || n == "quick_exit")) return true;
    return n == "__builtin_trap" || n == "__builtin_unreachable";
}

template <usize N>
bool one_of(StringView n, const StringView (&names)[N]) { return contains(names, n); }

// C library functions that return null on failure or when nothing is found.
// Headers seldom say so.
bool libc_returns_null(StringView n) {
    static constexpr StringView names[] = {
        "malloc", "calloc",  "realloc", "aligned_alloc", "fopen",  "freopen", "tmpfile", "getenv",   "strtok",
        "strstr", "strchr",  "strrchr", "strpbrk",       "memchr", "bsearch", "tmpnam",  "setlocale"};
    return one_of(n, names);
}

}

struct Parser::StrictNull {
    Parser& p;
    Func* f;
    NullState st{};
    Vec<Place> places{Place{}}; // 0 is "not a place we follow"
    UnorderedMap<const Var*, u32> roots;
    UnorderedMap<const void*, NullState> kept; // at loop heads and labels
    UnorderedMap<i64, NullState> labels;
    Vec<NullState*> breaks, continues;
    Vec<const NullState*> switches;
    UnorderedSet<u64> told; // one error for each place in the source
    bool settled = false;   // the last walk, the one that reports
    bool changed = false;
    bool trial = false; // no errors, only whether there would be one
    bool failed = false;
    int quiet = 0;
    Vec<const Var*> tested;     // parameters this body compares with null
    Vec<const Var*> maybe_null; // parameters taken to be null on entry

    // ---- Errors

    bool fresh(SrcLoc loc) {
        if (!settled || quiet || !st.live) return false;
        failed = true;
        return !trial && told.insert(u64{loc.line} << 32 | loc.col).second;
    }
    void report(SrcLoc loc, const char* msg) {
        if (fresh(loc)) error(loc, msg);
    }
    template <class T, class... Ts>
    void report(SrcLoc loc, FmtFor<T, Ts...> fmt, const T& a, const Ts&... as) {
        if (fresh(loc)) error(loc, fmt, a, as...);
    }

    String text(const Expr* e) const {
        e = skip_casts(e);
        switch (e->kind) {
            case ExprKind::Var: return String(interner().name(e->var->name));
            case ExprKind::Member: {
                String of, dot = ".";
                if (e->a->kind == ExprKind::Deref && !is_index(e->a->a)) of = text(e->a->a), dot = "->";
                else of = text(e->a);
                String name;
                fields(e, [&](const StructDef*, const Field& x) { if (name.empty() && x.name) name = String(interner().name(x.name)); });
                return of.empty() || name.empty() ? String() : of + dot + name;
            }
            case ExprKind::Deref: {
                if (!is_index(e->a)) {
                    String s = text(e->a);
                    return s.empty() ? s : "*" + s;
                }
                const Expr* base = skip_casts(e->a->a);
                String s = text(base->kind == ExprKind::AddrOf ? base->a : base);
                return s.empty() ? s : s + "[...]";
            }
            case ExprKind::Assign: return text(e->a);
            case ExprKind::Comma: return text(e->b);
            default: return {};
        }
    }
    static bool is_index(const Expr* e) { return e->kind == ExprKind::Add && e->ty->is_ptr(); }
    String named(const Expr* e) const {
        String s = text(e);
        return s.empty() || s.starts_with("__") ? String("this pointer") : "'" + s + "'";
    }

    // ---- Places

    u32 child(u32 up, Place::Kind kind, u64 off, const Var* var = nullptr, const StructDef* sd = nullptr) {
        if (!up) return 0;
        for (u32 k : places[up].kids)
            if (const Place& x = places[k]; x.kind == kind && x.off == off && x.var == var) return k;
        const u32 id = u32(places.size());
        places[up].kids.push_back(id);
        const bool elem = places[up].elem || kind == Place::Elem || kind == Place::VarElem;
        places.push_back({.up = up, .kind = kind, .elem = elem, .off = off, .var = var, .sd = sd});
        return id;
    }
    u32 root(const Var* v) {
        auto [it, fresh] = roots.try_emplace(v, u32(places.size()));
        if (fresh) places.push_back({.var = v});
        return it->second;
    }
    bool under(u32 q, u32 top) const {
        for (; q; q = places[q].up)
            if (q == top) return true;
        return false;
    }
    // A named object or a part of one: nothing a store changes can make it another object.
    bool fixed(u32 q) const {
        for (; q && places[q].kind == Place::Field; q = places[q].up) {}
        return q && places[q].kind == Place::Root;
    }
    // Only variables, fields and '*pp' keep what a test proved. An array element
    // by itself does not: a store through any other index could change it.
    bool followed(u32 q) const {
        const Place& x = places[q];
        return q && (x.kind == Place::Root || x.kind == Place::Field
                     || (x.kind == Place::Deref && places[x.up].kind == Place::Root));
    }
    u32 indexed(u32 obj, const Expr* by) {
        by = skip_casts(by);
        u64 scale = 1;
        if (by->kind == ExprKind::Mul && by->b->kind == ExprKind::Int) scale = u64(by->b->ival), by = skip_casts(by->a);
        if (by->kind == ExprKind::Int) return child(obj, Place::Elem, u64(by->ival) * scale);
        if (by->kind == ExprKind::Var && !by->var->global && !by->var->tls && !null_volatile(by))
            return child(obj, Place::VarElem, scale, by->var);
        return 0;
    }

    // ---- What the declarations say

    template <class F>
    void fields(const Expr* member, F&& fn) const {
        const Type* t = member->a->ty;
        if (!t || !t->sd) return;
        // A member names its field by offset; in a union several may fit.
        bool found = false;
        for (int exact = 1; exact >= 0 && !found; --exact)
            for (const Field& x : t->sd->fields)
                if (x.offset == u64(member->ival) && x.name
                    && (!exact || Types::unqual(x.ty) == Types::unqual(member->ty)))
                    fn(t->sd, x), found = true;
    }

    // Calls fn(type, level) with each annotated type the value of e, dereferenced
    // depth times, may have. A null type is one nothing was written on.
    using TypeSeen = Function<void(const StrictType*, int)>;
    void types(const Expr* e, int depth, const TypeSeen& fn) const {
        auto say = [&](const StrictDecl* d) { fn(d ? &d->type : nullptr, depth); };
        switch (e->kind) {
            case ExprKind::Var: return say(p.strict_ann(e->var));
            case ExprKind::Member: {
                bool any = false;
                fields(e, [&](const StructDef* sd, const Field& x) { any = true, say(p.strict_ann(sd, x)); });
                if (!any) say(nullptr);
                return;
            }
            case ExprKind::Deref: return types(e->a, depth + 1, fn);
            case ExprKind::AddrOf: return types(e->a, depth - 1, fn);
            case ExprKind::FuncRef: return say(p.strict_ann(e->fn));
            case ExprKind::Int: {
                const bool fp = e->ty->is_ptr() && e->ty->base->kind == TypeKind::Func;
                const Func* g = fp ? p.func_of_id(e->ival) : nullptr;
                return say(g ? p.strict_ann(g) : nullptr);
            }
            case ExprKind::Cast:
                if (const StrictDecl* d = p.strict_cast_ann(e)) return say(d);
                return types(e->a, depth, fn);
            case ExprKind::Add:
            case ExprKind::Sub: return types(e->a->ty->is_ptr() || !e->b->ty->is_ptr() ? e->a : e->b, depth, fn);
            case ExprKind::Cond:
                if (!is_null_int(skip_casts(e->b))) types(e->b, depth, fn);
                if (!is_null_int(skip_casts(e->c))) types(e->c, depth, fn);
                return;
            case ExprKind::Comma: return types(e->b, depth, fn);
            case ExprKind::Assign: return types(e->a->kind == ExprKind::Var && e->a->var->is_temp ? e->b : e->a, depth, fn);
            case ExprKind::StmtExpr: return types(e->a, depth, fn);
            case ExprKind::Call: {
                if (!e->fn) return say(nullptr);
                if (!e->fn->dispatcher) return fn(p.strict_return(e->fn), depth);
                return types(e->args()[e->fn->fp_id], 0,
                             [&](const StrictType* t, int) { fn(t && t->fn ? &t->fn->ret : nullptr, depth); });
            }
            default: return say(nullptr);
        }
    }
    static u8 written(const StrictType* t, int level) {
        if (!t || level < 0 || usize(level) >= t->levels.size()) return NonNull;
        const StrictLevel& l = t->levels[usize(level)];
        return l.has(Ann::Nullable) ? MayBeNull : l.has(Ann::NullUnspecified) ? Unchecked : NonNull;
    }
    static bool wrote_nonnull(const StrictType* t) { return t && !t->levels.empty() && t->levels[0].has(Ann::Nonnull); }
    u8 declared(const Expr* e, int depth = 0) const {
        u8 n = NonNull;
        types(e, depth, [&](const StrictType* t, int level) {
            u8 w = written(t, level);
            if (n != MayBeNull && w != NonNull) n = w;
        });
        return n;
    }
    // A local or parameter with no '_Nonnull' holds whatever it was last given.
    bool takes_anything(const Expr* lv) const {
        if (lv->kind != ExprKind::Var || lv->var->global || lv->var->tls) return false;
        const StrictDecl* d = p.strict_ann(lv->var);
        return !wrote_nonnull(d ? &d->type : nullptr);
    }

    // A call through a pointer is checked against the pointer's type only, so a
    // function may be stored only in a type that asks no more of it.
    void check_function_type(const Expr* from, const StrictType* to, const Type* t, SrcLoc loc) {
        if (!settled || !t || !t->is_ptr() || t->base->kind != TypeKind::Func || is_null_int(skip_casts(from))) return;
        // A 'void *' says nothing of parameters; whether it may become a function is the cast rule's.
        if (!from->ty->is_ptr() || from->ty->base->kind != TypeKind::Func) return;
        const Type* ft = t->base;
        const StrictFn* want = to ? to->fn : nullptr;
        types(from, 0, [&](const StrictType* s, int) {
            const StrictFn* have = s ? s->fn : nullptr;
            auto param = [](const StrictFn* x, usize i) {
                return written(x && i < x->params.size() ? &x->params[i] : nullptr, 0);
            };
            for (usize i = 0; i < ft->params.size(); ++i)
                if (ft->params[i]->is_ptr() && param(want, i) == MayBeNull && param(have, i) == NonNull)
                    report(loc, "parameter {} of this function can't be null, but the pointer's type lets a caller pass null; "
                                "declare the parameter '_Nullable' and test it, or drop '_Nullable' from the pointer's type",
                           i + 1);
            if (ft->base->is_ptr() && written(have ? &have->ret : nullptr, 0) == MayBeNull
                && written(want ? &want->ret : nullptr, 0) == NonNull)
                report(loc, "this function may return null, but the pointer's type says its result is never null; "
                            "declare the result '_Nullable' in the pointer's type");
        });
    }

    // ---- States

    static bool may_be_null(u8 n) { return n == MayBeNull || n == Unset; }
    static void meet(Vec<u32>& a, const Vec<u32>& b) { erase_if(a, [&](u32 x) { return !contains(b, x); }); }
    static void join(NullState& a, const NullState& b) {
        if (!b.live) return;
        if (!a.live) return void(a = b);
        a.null.resize(max(a.null.size(), b.null.size()), NullUnknown);
        for (usize i = 0; i < a.null.size(); ++i) {
            const u8 x = a.null[i], y = b.at(u32(i));
            a.null[i] = x == y ? x : u8(may_be_null(x) || may_be_null(y) ? MayBeNull : NullUnknown);
        }
        erase_if(a.same, [&](const PlacePair& x) { return !contains(b.same, x); });
        erase_if(a.to, [&](const PlacePair& x) { return !contains(b.to, x); });
        for (Implied& x : a.flags) {
            auto y = find(b.flags, x.flag, &Implied::flag);
            if (y == b.flags.end()) x.yes.clear(), x.no.clear();
            else meet(x.yes, y->yes), meet(x.no, y->no), x.boolean &= y->boolean;
        }
        erase_if(a.flags, [](const Implied& x) { return x.yes.empty() && x.no.empty(); });
    }
    static NullState dead() {
        NullState s;
        s.live = false;
        return s;
    }
    // Enters a loop head or label: what is kept there only loses facts.
    void arrive(NullState& at) {
        NullState was = at;
        join(at, st);
        // Places found since then grow the vector without changing what it says.
        was.null.resize(max(was.null.size(), at.null.size()), NullUnknown);
        at.null.resize(was.null.size(), NullUnknown);
        changed |= !(was == at);
    }

    // The value at 'top' was replaced: what was known through it is about another object now.
    void forget(u32 top, bool inside_only = false) {
        const Var* v = top && places[top].kind == Place::Root ? places[top].var : nullptr;
        drop([&](u32 q) {
            if (inside_only && q == top) return false;
            for (u32 k = q; k; k = places[k].up)
                if (k == top || (v && places[k].kind == Place::VarElem && places[k].var == v)) return true;
            return false;
        });
    }
    // Another name for an element shares no root with it, so a store into a field
    // forgets that field in every element. Without a field, in whole elements.
    void forget_elements(const StructDef* sd, u64 off) {
        drop([&](u32 q) {
            if (!places[q].elem) return false;
            for (u32 k = q; k; k = places[k].up)
                if (!sd || (places[k].kind == Place::Field && places[k].off == off && places[k].sd == sd)) return true;
            return false;
        });
    }
    template <class F>
    void drop(F&& gone) {
        Vec<u8> out(places.size());
        for (u32 q = 1; q < places.size(); ++q) out[q] = gone(q);
        for (u32 q = 1; q < st.null.size(); ++q)
            if (out[q]) st.null[q] = NullUnknown;
        auto either = [&](const PlacePair& x) { return out[x.first] || out[x.second]; };
        erase_if(st.same, either);
        erase_if(st.to, either);
        for (Implied& x : st.flags) {
            erase_if(x.yes, [&](u32 q) { return out[q]; });
            erase_if(x.no, [&](u32 q) { return out[q]; });
        }
        erase_if(st.flags, [&](const Implied& x) { return out[x.flag] || (x.yes.empty() && x.no.empty()); });
    }

    void narrow(u32 q) {
        if (!followed(q)) return;
        Vec<u32> work{q}, seen;
        while (!work.empty()) {
            const u32 x = work.back();
            work.pop_back();
            if (contains(seen, x)) continue;
            seen.push_back(x);
            st.set(x, NonNull);
            for (auto [a, b] : st.same)
                if (a == x || b == x) work.push_back(a == x ? b : a);
            // 'q = p ? &p->x : NULL': testing q tests p.
            if (auto i = find(st.flags, x, &Implied::flag); i != st.flags.end())
                work.insert(work.end(), i->yes.begin(), i->yes.end());
        }
    }
    void narrow(const Vec<u32>& qs) {
        for (u32 q : qs) narrow(q);
    }
    static Vec<u32> learned(const NullState& in, const NullState& joined) {
        Vec<u32> out;
        if (in.live)
            for (u32 q = 0; q < in.null.size(); ++q)
                if (in.null[q] == NonNull && joined.at(q) != NonNull) out.push_back(q);
        return out;
    }

    // ---- Values

    void deref(const Expr* ptr, const NullValue& v, SrcLoc loc) {
        if (v.null == MayBeNull) report(loc, "{} may be null here; test it before reading or writing through it", named(ptr));
    }

    // The place an lvalue names, after running what is inside it.
    u32 lvalue(const Expr* e) {
        switch (e->kind) {
            case ExprKind::Var: return null_volatile(e) ? 0 : root(e->var);
            case ExprKind::Member: {
                const u32 of = lvalue(e->a);
                return child(null_volatile(e) ? 0 : of, Place::Field, u64(e->ival), nullptr, e->a->ty->sd);
            }
            case ExprKind::Deref: {
                NullValue v = eval(e->a);
                deref(e->a, v, e->loc);
                return null_volatile(e) ? 0 : v.obj;
            }
            case ExprKind::Comma: return eval(e->a), lvalue(e->b);
            case ExprKind::StmtExpr: return stmt(e->body_stmt()), lvalue(e->a);
            default: return eval(e), 0;
        }
    }

    NullValue load(const Expr* e, u32 at) {
        NullValue v;
        // A struct parameter is passed as the address of a copy.
        if (e->ty->kind == TypeKind::Ref) return v.obj = child(at, Place::Deref, 0), v;
        if (!e->ty->is_scalar()) return v;
        if (e->ty->is_ptr()) {
            v.obj = child(at, Place::Deref, 0);
            v.plain_var = e->kind == ExprKind::Var;
            if (auto i = find(st.to, at, &PlacePair::first); at && i != st.to.end()) v.obj = i->second;
        }
        const bool known = followed(at);
        if (known) {
            v.place = at;
            if (auto i = find(st.flags, at, &Implied::flag); i != st.flags.end())
                v.yes = i->yes, v.no = i->no, v.boolean = i->boolean;
        }
        if (e->ty->is_ptr()) {
            const u8 n = known ? st.at(at) : u8(NullUnknown);
            v.null = n == Unset ? MayBeNull : n != NullUnknown ? n : declared(e) == MayBeNull ? MayBeNull : NonNull;
        }
        return v;
    }

    static const Expr* pointer_as_int(const Expr* e) {
        return e->kind == ExprKind::Cast && e->a->ty->is_ptr() ? e->a : nullptr;
    }
    void arithmetic(const Expr* ptr, const NullValue& v, SrcLoc loc) {
        if (v.null == MayBeNull && v.plain_var)
            report(loc, "{} may be null here; test it before moving it", named(ptr));
    }

    NullValue eval(const Expr* e) {
        if (!e) return {};
        switch (e->kind) {
            case ExprKind::Int: {
                NullValue v;
                v.zero = e->ival == 0, v.boolean = e->ival == 0 || e->ival == 1;
                if (e->ty->is_ptr() && v.zero) v.null = MayBeNull;
                return v;
            }
            case ExprKind::Float:
            case ExprKind::Str:
            case ExprKind::FuncRef: return {};
            case ExprKind::Var:
            case ExprKind::Member:
            case ExprKind::Deref: return load(e, lvalue(e));
            case ExprKind::AddrOf: return address(e);
            case ExprKind::Add:
            case ExprKind::Sub: {
                NullValue a = eval(e->a), b = eval(e->b), v;
                if (!e->ty->is_ptr()) {
                    // 'p - q' arrives as the difference of two addresses.
                    const Expr *l = pointer_as_int(e->a), *r = pointer_as_int(e->b);
                    if (e->kind == ExprKind::Sub && l && r) arithmetic(l, a, e->loc), arithmetic(r, b, e->loc);
                    return v;
                }
                const bool left = e->a->ty->is_ptr();
                const Expr *ptr = left ? e->a : e->b, *by = left ? e->b : e->a;
                NullValue& from = left ? a : b;
                if (!is_null_int(by)) arithmetic(ptr, from, e->loc);
                v.null = from.null;
                v.obj = e->kind == ExprKind::Add ? indexed(from.obj, by) : 0;
                return v;
            }
            case ExprKind::LogNot:
            case ExprKind::LogAnd:
            case ExprKind::LogOr:
            case ExprKind::Eq:
            case ExprKind::Ne:
            case ExprKind::Cond: return tested_value(e);
            case ExprKind::Assign: return assign(e);
            case ExprKind::PreInc:
            case ExprKind::PostInc: {
                const u32 at = lvalue(e->a);
                NullValue v = load(e->a, at);
                if (e->ty->is_ptr()) arithmetic(e->a, v, e->loc);
                store_forgets(e->a, at);
                if (e->ty->is_ptr() && followed(at)) st.set(at, v.null);
                NullValue out;
                out.null = v.null;
                return out;
            }
            case ExprKind::Comma: return eval(e->a), eval(e->b);
            case ExprKind::StmtExpr: return stmt(e->body_stmt()), eval(e->a);
            case ExprKind::Cast: return cast(e);
            case ExprKind::Call: return call(e);
            case ExprKind::Syscall: {
                const bool atomic = asm_kind(e) >= AsmOp::AtomicLoad && asm_kind(e) <= AsmOp::AtomicXor;
                for (usize i = 0; i < e->args().size(); ++i) {
                    const Expr* a = e->args()[i];
                    NullValue v = eval(a);
                    if (i == 1 && (atomic || asm_kind(e) == AsmOp::AtomicNand)) deref(a, v, e->loc);
                }
                return {};
            }
            case ExprKind::InitList: return init_list(e, e->ty, nullptr, 0, false), NullValue{};
            default: break;
        }
        eval(e->a), eval(e->b), eval(e->third());
        for (const Expr* a : e->args()) eval(a);
        return {};
    }

    // A condition kept as a value remembers what each answer proves.
    NullValue tested_value(const Expr* e) {
        NullState no;
        NullValue v = split(e, no);
        NullState yes = st;
        join(st, no);
        v.yes = learned(yes, st), v.no = learned(no, st);
        return v;
    }

    NullValue address(const Expr* e) {
        NullValue v;
        v.obj = lvalue(e->a);
        const Type* t = e->a->ty;
        // A store nobody sees may change an index now, or fill in a zeroed struct.
        if (v.obj && places[v.obj].kind == Place::Root && t->is_integer()) {
            const Var* i = places[v.obj].var;
            drop([&](u32 q) {
                for (; q; q = places[q].up)
                    if (places[q].kind == Place::VarElem && places[q].var == i) return true;
                return false;
            });
        }
        if (v.obj && t->is_struct())
            for (u32 q = 1; q < st.null.size(); ++q)
                if (may_be_null(st.null[q]) && under(q, v.obj)) st.null[q] = NullUnknown;
        return v;
    }

    NullValue cast(const Expr* e) {
        if (const StrictNote* n = p.strict_forge(e); n && n->kind == Ann::Take) return take(e);
        if (e->ty->kind == TypeKind::Bool && e->a->ty->is_ptr()) return tested_value(e);
        NullValue v = eval(e->a);
        if (e->ty->kind == TypeKind::Void) return {};
        // Cutting bits off can turn a nonzero value into zero.
        if (e->ty->is_integer() && e->ty->kind != TypeKind::Bool && e->ty->size < e->a->ty->size && !v.boolean) v.no.clear();
        if (const StrictDecl* d = p.strict_cast_ann(e); d && e->ty->is_ptr()) {
            if (wrote_nonnull(&d->type) && !v.zero) v.null = NonNull;
            check_function_type(e->a, &d->type, e->ty, e->loc);
        }
        return v;
    }

    // Owners whose address went to an owner out parameter: the ownership check says when to test them again.
    UnorderedSet<u32> given_out;
    // _Take(lv) reads the pointer through the address of lv and leaves null there.
    NullValue take(const Expr* e) {
        const Expr* lv = nullptr;
        auto look = [&](auto& self, const Stmt* s) -> void {
            if (!s || lv) return;
            if (s->kind == StmtKind::Decl && s->expr && s->expr->kind == ExprKind::Assign && s->expr->b->ty->is_ptr()) {
                const Expr* x = s->expr->b;
                if (x->kind == ExprKind::AddrOf) return void(lv = x->a);
                // The parser turned '&a[i]' and '&*pp' into 'a + i' and 'pp'.
                Expr* d = p.mk(ExprKind::Deref, x->ty->base, x->loc);
                d->a = const_cast<Expr*>(x);
                lv = d;
                return;
            }
            for (const Stmt* x : s->list()) self(self, x);
        };
        const Expr* body = skip_casts(e);
        if (body->kind == ExprKind::StmtExpr) look(look, body->body_stmt());
        if (!lv || !lv->ty->is_ptr()) return eval(e->a);
        const u32 at = lvalue(lv);
        NullValue v = load(lv, at);
        if (declared(lv) != MayBeNull)
            report(e->loc, "'_Take' leaves null behind, so {} must be declared '_Nullable'", named(lv));
        store_forgets(lv, at);
        if (followed(at)) st.set(at, given_out.contains(at) ? v.null : MayBeNull);
        NullValue out;
        out.null = v.null;
        return out;
    }

    // Runs a condition. The state becomes the one where it holds; 'no' gets the other.
    NullValue split(const Expr* e, NullState& no) {
        switch (e->kind) {
            case ExprKind::LogNot: {
                NullState yes;
                split(e->a, yes);
                no = std::move(st), st = std::move(yes);
                return truth();
            }
            case ExprKind::Eq:
            case ExprKind::Ne: {
                const Expr *a = e->a, *b = e->b;
                if (skip_casts(a)->kind == ExprKind::Int) swap(a, b);
                const Expr* k = skip_casts(b);
                if (k->kind != ExprKind::Int || (k->ival && a->ty->is_ptr())) {
                    eval(e->a), eval(e->b);
                    no = st;
                    return truth();
                }
                NullValue v = split(a, no);
                if (k->ival) {
                    // Equal to a nonzero constant is nonzero; different from it may still be nonzero.
                    if (!v.boolean) join(no, st);
                    if (v.boolean && k->ival != 1) join(no, st), st = no;
                }
                if ((e->kind == ExprKind::Eq) == (k->ival == 0)) swap(st, no);
                return truth();
            }
            case ExprKind::LogAnd: {
                NullState first;
                split(e->a, first);
                split(e->b, no);
                join(no, first);
                return truth();
            }
            case ExprKind::LogOr: {
                NullState rest, yes;
                split(e->a, rest);
                yes = exchange(st, std::move(rest));
                split(e->b, no);
                join(st, yes);
                return truth();
            }
            case ExprKind::Cond: return choose(e, no);
            case ExprKind::Comma: return eval(e->a), split(e->b, no);
            case ExprKind::StmtExpr: return stmt(e->body_stmt()), split(e->a, no);
            case ExprKind::Cast: {
                if (p.strict_forge(e) || !e->ty->is_scalar() || p.strict_cast_ann(e)) break;
                NullValue v = split(e->a, no);
                if (e->ty->kind == TypeKind::Bool) v.boolean = true;
                if (e->ty->is_integer() && e->ty->kind != TypeKind::Bool && e->ty->size < e->a->ty->size && !v.boolean)
                    join(no, st);
                return v;
            }
            case ExprKind::Call:
                if (e->fn && interner().name(e->fn->name).starts_with("__builtin_expect") && !e->args().empty())
                    return split(e->args()[0], no);
                break;
            default: break;
        }
        NullValue v = eval(e);
        no = st;
        if (e->kind == ExprKind::Int) return (v.zero ? st : no) = dead(), v;
        if (e->ty->is_ptr()) {
            narrow(v.place);
            if (e->kind == ExprKind::Var && contains(f->params, e->var) && !contains(tested, e->var)) tested.push_back(e->var);
        }
        narrow(v.yes);
        swap(st, no), narrow(v.no), swap(st, no);
        return v;
    }
    static NullValue truth() {
        NullValue v;
        v.boolean = true;
        return v;
    }

    NullValue choose(const Expr* e, NullState& no) {
        NullState other;
        split(e->a, other);
        const bool scalar = e->ty->is_scalar();
        NullState no_b, no_c;
        NullValue b = scalar ? split(e->b, no_b) : eval(e->b);
        if (!scalar) no_b = st;
        // Null in this arm if it is null on some path that runs the arm: a trap in it is not one.
        const bool b_runs = st.live || no_b.live;
        NullState yes = exchange(st, std::move(other));
        NullValue c = scalar ? split(e->c, no_c) : eval(e->c);
        if (!scalar) no_c = st;
        const bool c_runs = st.live || no_c.live;
        join(st, yes);
        no = std::move(no_b);
        join(no, no_c);

        NullValue v;
        v.boolean = b.boolean && c.boolean;
        v.zero = b.zero && c.zero;
        v.null = (b_runs && b.null == MayBeNull) || (c_runs && c.null == MayBeNull) ? MayBeNull : NonNull;
        if (b.obj == c.obj) v.obj = b.obj;
        if (e->ty->is_ptr() && b.zero != c.zero && (b.zero ? c : b).null == NonNull) {
            const Expr* flag = skip_casts(e->a);
            bool flip = b.zero;
            for (; flag->kind == ExprKind::LogNot || (flag->kind == ExprKind::Eq && is_null_int(flag->b)); flip = !flip)
                flag = skip_casts(flag->a);
            if (flag->kind == ExprKind::Var && flag->var->ty->is_integer() && !null_volatile(flag))
                v.when = root(flag->var), v.when_not = flip;
        }
        return v;
    }

    // ---- Stores

    void store_forgets(const Expr* lv, u32 at) {
        if (at) forget(at);
        if (lv->kind == ExprKind::Member) forget_elements(lv->a->ty->sd, u64(lv->ival));
        else if (lv->ty->is_struct() && lv->kind != ExprKind::Var) forget_elements(nullptr, 0);
        // '*pp' may be this variable.
        if (lv->kind == ExprKind::Var && lv->var->addr_taken && lv->ty->is_ptr())
            drop([&](u32 q) { return places[q].kind == Place::Deref && followed(q); });
    }
    Implied& flag(u32 at) {
        auto i = find(st.flags, at, &Implied::flag);
        if (i == st.flags.end()) i = st.flags.insert(std::ranges::upper_bound(st.flags, at, {}, &Implied::flag), Implied{at});
        return *i;
    }
    static void add(Vec<u32>& to, u32 q) {
        if (!contains(to, q)) to.push_back(q), sort(to);
    }

    NullValue assign(const Expr* e) {
        const Expr* lv = e->a;
        u32 at = lvalue(lv);
        if (e->b->kind == ExprKind::InitList) {
            store_forgets(lv, at);
            const StrictDecl* d = lv->kind == ExprKind::Var ? p.strict_ann(lv->var) : nullptr;
            init_list(e->b, lv->ty, d ? &d->type : nullptr, at, lv->kind == ExprKind::Var && lv->var->is_const);
            return {};
        }
        NullValue v = eval(e->b);
        if (!lv->ty->is_scalar()) return store_forgets(lv, at), NullValue{};
        if (lv->ty->is_ptr()) {
            const u8 want = takes_anything(lv) ? u8(Unchecked) : declared(lv);
            if (v.null == MayBeNull && want == NonNull)
                report(e->b->loc.line ? e->b->loc : e->loc,
                       "null may be stored in {}, which is nonnull; test the value first, or declare {} '_Nullable'",
                       named(lv), named(lv));
            types(lv, 0, [&](const StrictType* t, int) { check_function_type(e->b, t, lv->ty, e->loc); });
        }
        put(lv, at, v);
        return v.yes.clear(), v.no.clear(), v.place = followed(at) ? at : 0, v;
    }

    void put(const Expr* lv, u32 at, const NullValue& v) {
        const bool ptr = lv->ty->is_ptr();
        // Every name of the value that the store does not change is a name of this place too.
        Vec<u32> names;
        if (ptr && v.place) {
            names.push_back(v.place);
            for (auto [a, b] : st.same)
                if (a == v.place || b == v.place) names.push_back(a == v.place ? b : a);
        }
        // Dropping facts below also drops a pair that names what the store changed, so
        // ask by leaving a mark that would be dropped with it.
        Vec<PlacePair> marks;
        for (u32 q : names) marks.push_back({q, q});
        for (u32 q : v.yes) marks.push_back({q, q});
        for (u32 q : v.no) marks.push_back({q, q});
        if (v.when) marks.push_back({v.when, v.when});
        st.same.insert(st.same.end(), marks.begin(), marks.end());
        store_forgets(lv, at);
        Vec<u32> alive;
        for (usize i = st.same.size(); i-- > 0 && st.same[i].first == st.same[i].second;) alive.push_back(st.same[i].first);
        st.same.resize(st.same.size() - alive.size());

        if (ptr && !at && v.null == MayBeNull && lv->kind == ExprKind::Deref) unseen_null();
        if (ptr && at && !followed(at) && v.null == MayBeNull) unseen_null();
        if (ptr && at && places[at].kind == Place::Deref && v.null == MayBeNull) unseen_null();
        if (!followed(at)) return;
        if (ptr) {
            st.set(at, v.null);
            for (u32 q : names)
                if (q != at && contains(alive, q)) st.same.push_back({min(q, at), max(q, at)});
            sort(st.same);
            st.same.erase(std::unique(st.same.begin(), st.same.end()), st.same.end());
            if (v.obj && fixed(v.obj)) st.to.push_back({at, v.obj}), sort(st.to);
        }
        Vec<u32> yes, no;
        for (u32 q : v.yes)
            if (q != at && contains(alive, q)) yes.push_back(q);
        for (u32 q : v.no)
            if (q != at && contains(alive, q)) no.push_back(q);
        if (ptr) no.clear();
        if (!yes.empty() || !no.empty()) {
            Implied& x = flag(at);
            x.yes = std::move(yes), x.no = std::move(no), x.boolean = v.boolean;
        }
        if (ptr && v.when && contains(alive, v.when)) {
            Implied& x = flag(v.when);
            add(v.when_not ? x.no : x.yes, at);
        }
    }

    // Null went through a pointer we can't follow: it may point to any pointer
    // variable whose address was taken.
    void unseen_null() {
        for (const auto& [v, q] : roots)
            if (v->addr_taken && v->ty->is_ptr() && !v->global) st.set(q, MayBeNull);
    }

    // A pointer variable or field that starts out null and was given nothing yet.
    void starts_null(u32 at, const Type* t, int depth = 0) {
        if (!at) return;
        if (t->is_ptr()) return st.set(at, depth || places[at].kind == Place::Field ? MayBeNull : Unset);
        if (!t->is_struct() || !t->sd || t->sd->is_union || depth > 8) return;
        for (const Field& x : t->sd->fields)
            if (!x.in_union) starts_null(child(at, Place::Field, x.offset, nullptr, t->sd), x.ty, depth + 1);
    }

    // cst: the elements can't be changed later. zeros: the list, or one around it, was written with plain zeros only.
    void init_list(const Expr* list, const Type* t, const StrictType* ann, u32 at, bool cst, bool zeros = false) {
        zeros = zeros || p.strict_.zero_lists.contains(list);
        const auto& xs = list->args();
        const bool whole = zeros && all_zero(list);
        if (t->kind == TypeKind::Array) {
            const Type* el = t->base;
            for (const Expr* x : xs) {
                if (x->kind == ExprKind::InitList) {
                    if (!(x->ty && x->ty->kind == TypeKind::Void)) init_list(x, el, ann, 0, cst, zeros);
                    continue;
                }
                NullValue v = eval(x);
                if (!el->is_ptr()) continue;
                if (v.null == MayBeNull && written(ann, 0) == NonNull && !(whole && !cst))
                    report(x->loc.line ? x->loc : list->loc,
                           "null in an array of nonnull pointers; declare the elements '_Nullable', or leave null out");
                check_function_type(x, ann, el, x->loc);
            }
            bool missing = i64(xs.size()) < t->count;
            for (usize i = 0; i < xs.size(); ++i) missing |= left_out(list, i);
            if (missing && el->is_ptr() && cst && written(ann, 0) == NonNull)
                report(list->loc, "elements left out of this list are null, in an array of nonnull pointers; "
                                  "declare the elements '_Nullable', or give each one a value");
            return;
        }
        if (!t->is_struct() || !t->sd) {
            for (const Expr* x : xs) eval(x);
            return;
        }
        starts_null(at, t);
        for (usize i = 0; i < xs.size(); ++i) {
            if (left_out(list, i)) continue;
            const Expr* x = xs[i];
            if (i >= t->sd->fields.size()) {
                eval(x);
                continue;
            }
            const Field& fd = t->sd->fields[i];
            const StrictDecl* d = p.strict_ann(t->sd, fd);
            const StrictType* type = d ? &d->type : nullptr;
            const u32 to = child(at, Place::Field, fd.offset, nullptr, t->sd);
            if (x->kind == ExprKind::InitList) {
                init_list(x, fd.ty, type, to, fd.is_const, zeros);
                continue;
            }
            NullValue v = eval(x);
            if (!fd.ty->is_ptr()) {
                // A struct copied in whole says nothing about its fields.
                if (fd.ty->is_struct() && to) forget(to);
                continue;
            }
            if (v.null == MayBeNull && written(type, 0) == NonNull && !whole)
                report(x->loc.line ? x->loc : list->loc,
                       "null given to '{}', a nonnull member; give it a value, or declare it '_Nullable'",
                       interner().name(fd.name));
            check_function_type(x, type, fd.ty, x->loc);
            if (to) st.set(to, v.null);
        }
    }

    // ---- Calls

    struct Callee {
        const Func* fn;
        const StrictFn* through = nullptr; // a call through a pointer: what its type says
        bool pointer = false, system = false;
        StringView name;
    };
    const StrictType* param(const Callee& c, usize i) const {
        if (!c.pointer) return p.strict_param(c.fn, i);
        return c.through && i < c.through->params.size() ? &c.through->params[i] : nullptr;
    }
    // System headers rarely say which parameters accept null, so there only a
    // written annotation or a function known to need the pointer counts.
    static bool libc_needs(StringView n, usize i) {
        struct Row {
            StringView name;
            u32 mask;
        };
        static constexpr Row rows[] = {
            {"fclose", 1},  {"fgetc", 1},   {"getc", 1},    {"feof", 1},     {"ferror", 1},  {"clearerr", 1}, {"fileno", 1},
            {"ftell", 1},   {"rewind", 1},  {"fseek", 1},   {"fputc", 2},    {"putc", 2},    {"ungetc", 2},   {"fputs", 3},
            {"fopen", 3},   {"rename", 3},  {"fgets", 5},   {"fread", 9},    {"fwrite", 9},  {"printf", 1},   {"scanf", 1},
            {"puts", 1},    {"remove", 1},  {"fprintf", 3}, {"vfprintf", 3}, {"fscanf", 3},  {"sprintf", 3},  {"sscanf", 3},
            {"snprintf", 4}, {"vsnprintf", 4}, {"strlen", 1}, {"strnlen", 1}, {"strdup", 1}, {"strndup", 1},  {"strchr", 1},
            {"strrchr", 1}, {"strcmp", 3},  {"strncmp", 3}, {"strcasecmp", 3}, {"strncasecmp", 3}, {"strcpy", 3}, {"strncpy", 3},
            {"strcat", 3},  {"strncat", 3}, {"strstr", 3},  {"strpbrk", 3},  {"strspn", 3},  {"strcspn", 3},  {"strtok", 2},
            {"memcpy", 3},  {"memmove", 3}, {"memcmp", 3},  {"memset", 1},   {"memchr", 1},  {"atoi", 1},     {"atol", 1},
            {"atoll", 1},   {"atof", 1},    {"strtol", 1},  {"strtoul", 1},  {"strtoll", 1}, {"strtoull", 1}, {"strtod", 1},
            {"strtof", 1},  {"strtold", 1}, {"getenv", 1},  {"setenv", 3},   {"unsetenv", 1}, {"opendir", 1}, {"closedir", 1},
            {"readdir", 1}, {"open", 1},    {"access", 1},  {"unlink", 1},   {"rmdir", 1},   {"mkdir", 1},    {"chdir", 1},
            {"stat", 3},    {"lstat", 3},   {"fstat", 2},   {"mktime", 1}, {"timegm", 1},
        };
        auto r = find(rows, n, &Row::name);
        return r != std::end(rows) && i < 32 && (r->mask >> i & 1);
    }
    bool needs(const Callee& c, usize i, int level) const {
        const StrictType* t = param(c, i);
        const bool wrote = t && usize(level) < t->levels.size()
            && (t->levels[usize(level)].has(Ann::Nonnull) || written(t, level) != NonNull);
        if (c.system && !wrote) return level == 0 && libc_needs(c.name, i);
        return written(t, level) == NonNull;
    }

    NullValue call(const Expr* e) {
        const Func* fn = e->fn;
        if (!fn) {
            eval(e->a);
            for (const Expr* a : e->args()) eval(a);
            return {};
        }
        Callee c{fn};
        c.name = interner().name(fn->name);
        const auto& args = e->args();
        if (c.name.starts_with("__builtin_expect") && !args.empty()) {
            NullValue v = eval(args[0]);
            for (usize i = 1; i < args.size(); ++i) eval(args[i]);
            return v;
        }
        c.pointer = fn->dispatcher;
        c.system = !c.pointer && (fn->runtime || !fn->loc.line || diag_line_in_system_header(fn->loc.line));
        Vec<NullValue> vals;
        for (const Expr* a : args) vals.push_back(eval(a));
        if (c.pointer) {
            const Expr* fp = args[fn->fp_id];
            if (vals[fn->fp_id].null == MayBeNull)
                report(e->loc, "{} may be null here; test it before calling through it", named(fp));
            types(fp, 0, [&](const StrictType* t, int) {
                if (t && t->fn && !c.through) c.through = t->fn;
            });
        }
        auto each_param = [&](auto&& body) {
            for (usize k = fn->hidden, i = 0; k < args.size() && k < fn->ty->params.size(); ++k)
                if (!(c.pointer && k == fn->fp_id)) {
                    if (fn->ty->params[k]->is_ptr()) body(i, args[k], vals[k], fn->ty->params[k]);
                    ++i;
                }
        };
        // The pointer variable an argument points to, if the callee may see it.
        auto pointed = [&](const NullValue& v, const Type* t) {
            return t->base->is_ptr() && v.obj && places[v.obj].kind == Place::Root && places[v.obj].var->ty->is_ptr() ? v.obj : 0;
        };
        each_param([&](usize i, const Expr* a, const NullValue& v, const Type* t) {
            const SrcLoc loc = a->loc.line ? a->loc : e->loc;
            if (v.null == MayBeNull && needs(c, i, 0)) null_argument(c, i, loc, named(a));
            check_function_type(a, param(c, i), t, loc);
            if (const u32 x = pointed(v, t); x && needs(c, i, 1)) {
                const Var* var = places[x].var;
                const StrictDecl* d = p.strict_ann(var);
                const u8 n = st.at(x) ? st.at(x) : written(d ? &d->type : nullptr, 0);
                if (n == MayBeNull)
                    report(loc, "'{}' may be null here, and the function may read it as nonnull through this address; "
                                "test it first, or declare what the parameter points to '_Nullable'",
                           interner().name(var->name));
            }
        });
        each_param([&](usize i, const Expr*, const NullValue& v, const Type* t) {
            // Coming back from the call proves it was not null.
            if (v.place && wrote_nonnull(param(c, i))) st.set(v.place, NonNull);
            const u32 x = pointed(v, t);
            if (!x || ((t->pcv | t->base->cv) & Type::cv_const)) return;
            // An owner out parameter: the ownership check asks for the test after the call.
            if (const StrictType* a = param(c, i); a && a->levels.size() > 1 && (a->levels[1].has(Ann::Owned) || a->levels[1].has(Ann::OwnedBy))) return void(given_out.insert(x));
            const bool may_be_null = written(param(c, i), 1) == MayBeNull;
            forget(x);
            st.set(x, may_be_null ? MayBeNull : NonNull);
        });
        if (never_returns(fn)) st.live = false;

        NullValue out;
        if (!e->ty->is_ptr()) return out;
        u8 n = declared(e);
        if (n == NonNull && !c.pointer && libc_returns_null(c.name) && !wrote_nonnull(p.strict_return(fn))) n = MayBeNull;
        out.null = n == MayBeNull ? MayBeNull : NonNull;
        return out;
    }

    // A function that tests a parameter nobody annotated takes null there, if its
    // body holds up when it gets one. The body may come later in the file.
    void null_argument(const Callee& c, usize i, SrcLoc loc, const String& what) {
        if (!settled || quiet || !st.live) return;
        const StrictType* t = param(c, i);
        if (!c.pointer && !c.system && i < 64 && !wrote_nonnull(t)) {
            auto it = p.strict_.takes_null.find(c.fn);
            if (it != p.strict_.takes_null.end()) {
                if (it->second >> i & 1) return;
            } else if (!trial) {
                return p.strict_.null_args.push_back({c.fn, u32(i), loc, what});
            }
        }
        report(loc, "{} may be null here, and parameter {} can't be; test it first", what, i + 1);
    }

    // ---- Statements

    void stmt(const Stmt* s) {
        if (!s) return;
        const bool covered = p.strict_in_unsafe(s);
        quiet += covered;
        run(s);
        quiet -= covered;
    }

    void loop(const Stmt* s, const Expr* cond, const Stmt* body, const Expr* step, bool test_first) {
        NullState out = dead(), again = dead();
        NullState& head = kept.try_emplace(s, dead()).first->second;
        arrive(head);
        st = head;
        NullState no = dead();
        if (test_first && cond) split(cond, no), join(out, no);
        breaks.push_back(&out), continues.push_back(&again);
        stmt(body);
        breaks.pop_back(), continues.pop_back();
        join(st, again);
        if (!test_first && cond) split(cond, no), join(out, no);
        if (step) eval(step);
        arrive(kept.find(s)->second);
        st = std::move(out);
    }

    void run(const Stmt* s) {
        switch (s->kind) {
            case StmtKind::Block:
                for (const Stmt* x : s->list()) stmt(x);
                return;
            case StmtKind::Expr: return void(eval(s->expr));
            case StmtKind::Decl: {
                const Var* v = s->var;
                const u32 at = v ? root(v) : 0;
                if (v) forget(at); // each time round a loop it is a new variable
                if (!s->expr) {
                    if (v) starts_null(at, v->ty);
                } else if (s->expr->kind == ExprKind::InitList && v) {
                    const StrictDecl* d = p.strict_ann(v);
                    init_list(s->expr, v->ty, d ? &d->type : nullptr, at, v->is_const);
                } else {
                    eval(s->expr);
                }
                return;
            }
            case StmtKind::If: {
                stmt(s->init);
                NullState no;
                split(s->expr, no);
                stmt(s->body);
                NullState yes = exchange(st, std::move(no));
                stmt(s->else_stmt());
                join(st, yes);
                return;
            }
            case StmtKind::While: return stmt(s->init), loop(s, s->expr, s->body, nullptr, true);
            case StmtKind::DoWhile: return loop(s, s->expr, s->body, nullptr, false);
            case StmtKind::For: return stmt(s->init), loop(s, s->expr, s->body, s->step_expr(), true);
            case StmtKind::Return: {
                const Type* t = f->ty->base;
                NullValue v = eval(s->expr);
                if (s->expr && t && t->is_ptr()) {
                    const SrcLoc loc = s->expr->loc.line ? s->expr->loc : s->loc;
                    const StrictType* want = p.strict_return(f);
                    if (v.null == MayBeNull && written(want, 0) == NonNull)
                        report(loc, "{} may be null here, and this function's result can't be; "
                                    "test it first, or declare the result '_Nullable'", named(s->expr));
                    check_function_type(s->expr, want, t, loc);
                }
                st.live = false;
                return;
            }
            case StmtKind::Break:
                if (!breaks.empty()) join(*breaks.back(), st);
                st.live = false;
                return;
            case StmtKind::Continue:
                if (!continues.empty()) join(*continues.back(), st);
                st.live = false;
                return;
            case StmtKind::Switch: {
                stmt(s->init);
                eval(s->expr);
                const NullState in = st;
                NullState out = dead();
                st.live = false;
                breaks.push_back(&out), switches.push_back(&in);
                stmt(s->body);
                breaks.pop_back(), switches.pop_back();
                join(st, out);
                if (none_of(s->list(), [](const Stmt* x) { return x->is_default; })) join(st, in);
                return;
            }
            case StmtKind::Case:
                if (!switches.empty()) join(st, *switches.back());
                return;
            case StmtKind::Goto:
                if (s->expr) {
                    // A computed goto may reach any label.
                    eval(s->expr);
                    for (i64 l : all_labels) arrive(labels.try_emplace(l, dead()).first->second);
                } else {
                    arrive(labels.try_emplace(s->label, dead()).first->second);
                }
                st.live = false;
                return;
            case StmtKind::Label: {
                NullState& at = labels.try_emplace(s->label, dead()).first->second;
                arrive(at);
                st = at;
                return;
            }
            case StmtKind::Try:
                report(s->loc, "--strict does not check exceptions yet");
                for (const Stmt* x : s->list()) stmt(x);
                return stmt(s->body);
            case StmtKind::Empty: return;
        }
    }

    Vec<i64> all_labels;
    void find_labels(const Stmt* s) {
        if (!s) return;
        if (s->kind == StmtKind::Label) all_labels.push_back(s->label);
        find_labels(s->init), find_labels(s->body), find_labels(s->else_stmt());
        for (const Stmt* x : s->list()) find_labels(x);
    }

    void function(const Stmt* body) {
        find_labels(body);
        // Each walk removes at least one fact from a kept state, so this ends;
        // the bound is for a body too large to wait for.
        auto walk = [&] {
            st = {};
            for (const Var* v : maybe_null) st.set(root(v), MayBeNull);
            stmt(body);
        };
        for (int i = 0; i < 1000; ++i) {
            changed = false;
            walk();
            if (!changed) return settled = true, walk();
        }
        failed = true;
        if (trial) return;
        error(f->loc, "this function is too complicated to check for null pointers; split it up");
    }
};

void Parser::strict_null_function(Func* f, Stmt* body) {
    // What the parser made of a statement with an error in it says nothing about the pointers.
    if (strict_unsafe(f) || f->body_errors) return;
    StrictNull n{*this, f};
    n.function(body);
    u64 takes = 0;
    Vec<const Var*> ok;
    for (usize i = f->hidden; i < f->params.size() && i < f->hidden + 64u; ++i) {
        const StrictType* t = strict_param(f, i - f->hidden);
        if (!contains(n.tested, f->params[i]) || StrictNull::wrote_nonnull(t)) continue;
        StrictNull again{*this, f};
        again.trial = true;
        again.maybe_null = ok, again.maybe_null.push_back(f->params[i]);
        again.function(body);
        if (!again.failed) ok.push_back(f->params[i]), takes |= u64{1} << (i - f->hidden);
    }
    strict_.takes_null[f] = takes;
}

void Parser::strict_null_end() {
    for (const StrictTables::NullArg& a : strict_.null_args) {
        auto it = strict_.takes_null.find(a.fn);
        if (it == strict_.takes_null.end() || !(it->second >> a.param & 1))
            error(a.loc, "{} may be null here, and parameter {} can't be; test it first", a.what, a.param + 1);
    }
    strict_.null_args.clear();
}

void Parser::strict_null_list(const Expr* written, const Expr* checked) {
    if (strict_safe && written->kind == ExprKind::InitList && !spells_null(written)) strict_.zero_lists.insert(checked);
}

// A variable that lives as long as the program, or a compound literal like one
// (v is null). Its initializer is a constant, so there is no flow to follow.
void Parser::strict_null_static(const Var* v, const Type* t, const Expr* init, SrcLoc loc) {
    if (v && strict_safe && !soft_depth && !in_runtime()) strict_own_literal(v, v->is_const, init, loc);
    if (v && strict_safe) strict_library_global(v, init, loc);
    if (strict_safe) strict_callback_global(init);
    if (!strict_safe || soft_depth || in_runtime() || strict_.unsafe_depth || (fn_ && strict_unsafe(fn_))
        || diag_line_in_system_header(loc.line))
        return;
    const StrictDecl* d = v ? strict_ann(v) : nullptr;
    if (!d && v) d = strict_.pending;
    if (d && d->own.has(Ann::Unsafe)) return;
    const StrictType* ann = d ? &d->type : nullptr;
    strict_bounds_static(v, t, init, ann, loc);
    Func none{};
    StrictNull n{*this, &none};
    n.settled = true;
    if (init && init->kind == ExprKind::InitList) return n.init_list(init, t, ann, 0, v && v->is_const);
    if (!t->is_ptr()) return;
    NullValue x;
    if (init) x = n.eval(init);
    else x.null = MayBeNull;
    if (x.null == MayBeNull && StrictNull::written(ann, 0) == NonNull)
        n.report(init && init->loc.line ? init->loc : loc,
                 "'{}' is nonnull and starts out null; give it a value, or declare it '_Nullable'", interner().name(v->name));
    if (init) n.check_function_type(init, ann, t, loc);
}

}
