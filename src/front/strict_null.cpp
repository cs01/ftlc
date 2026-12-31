// MIT License, see LICENSE
// --strict: a pointer that may be null is tested before it is used, and null never
// reaches a place declared nonnull.
//
// An analysis over the graph of plugin/analysis.h: the state is what is known about
// each place (a variable, or a field reached from one) and the values read but not
// used yet. All order and all control flow are the graph's and the driver's.

#include "front/parser_impl.h"
#include "plugin/analysis.h"

namespace Ftl {

namespace {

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

struct NullValue {
    u8 null = NonNull;
    bool zero = false;    // a constant 0 or null
    bool boolean = false; // 0 or 1
    bool plain_var = false;
    bool assumed = false; // nonnull only because nothing says otherwise: stored, it leaves the place what its type says
    bool picked = false;  // by '?:': what it proves is known once it is stored, not where it is tested
    bool can_true = true, can_false = true;
    u32 place = 0; // the pointer it was read from, which still holds it
    u32 obj = 0;   // what it points to
    Vec<u32> yes, no; // nonnull if this is nonzero, if it is zero
    u32 when = 0;     // nonnull exactly when this flag is nonzero (or zero, with when_not)
    bool when_not = false;
    // One arm of 'flag ? a : b', until the arms meet.
    u32 chosen_by = 0;
    bool chosen_not = false, second = false;
    Vec<u32> names; // while it is being stored: every place that holds it
    bool operator==(const NullValue&) const = default;
};

struct NullState {
    Vec<u8> null;        // by place; missing means NullUnknown: what the declaration says holds
    Vec<PlacePair> same; // both hold the same pointer
    Vec<PlacePair> to;   // the first points to the second
    Vec<Implied> flags;
    // Owners whose address went to an owner out parameter: the ownership check says when to test them again.
    Vec<u32> given_out;
    Plugin::Pending<NullValue> vals;
    u8 at(u32 p) const { return p < null.size() ? null[p] : u8(NullUnknown); }
    void set(u32 p, u8 n) {
        if (p >= null.size()) null.resize(p + 1, NullUnknown);
        null[p] = n;
    }
    bool operator==(const NullState&) const = default;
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

}

struct NullFlow {
    using State = NullState;
    using Element = Plugin::Element;
    using EK = Element::Kind;
    using Edge = Plugin::Edge;
    static constexpr u32 none = Plugin::no_step;

    const Plugin::FunctionIn& in;
    const Plugin::Annotations& notes;
    Plugin::Diags& out;
    NullState* st = nullptr; // the state of the step being run
    NullValue* held = nullptr; // a value being stored: what the store forgets, it forgets too
    Vec<Place> places{Place{}}; // 0 is "not a place we follow"
    UnorderedMap<const Var*, u32> roots;
    UnorderedSet<u64> told; // one error for each place in the source
    bool settled = false;   // the last visit, the one that reports
    bool quiet = false;     // in an '__unsafe' statement
    bool trial = false;     // no errors, only whether there would be one
    bool failed = false;

    // The initializer of a global, where there is no function.
    struct Static {
        const Var* var;
        const Type* type;
        const Expr* init;
        const StrictType* ann;
        SrcLoc loc;
    };
    const Static* global = nullptr;

    // ---- Errors

    bool fresh(SrcLoc loc) {
        if (!settled || quiet) return false;
        failed = true;
        return !trial && told.insert(u64{loc.line} << 32 | loc.col).second;
    }
    void report(SrcLoc loc, SafeC code, const char* msg) {
        if (fresh(loc)) out.error(Plugin::Node::pos(loc), with_code(msg, code));
    }
    template <class T, class... Ts>
    void report(SrcLoc loc, SafeC code, FmtFor<T, Ts...> fmt, const T& a, const Ts&... as) {
        if (fresh(loc)) out.error(Plugin::Node::pos(loc), with_code(fmt_args(fmt.text, {FmtArg(a), FmtArg(as)...}), code));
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
            case ExprKind::Var: return say(notes.of(e->var));
            case ExprKind::Member: {
                bool any = false;
                fields(e, [&](const StructDef* sd, const Field& x) { any = true, say(notes.of(sd, x)); });
                if (!any) say(nullptr);
                return;
            }
            case ExprKind::Deref: return types(e->a, depth + 1, fn);
            case ExprKind::AddrOf: return types(e->a, depth - 1, fn);
            case ExprKind::FuncRef: return say(notes.of(e->fn));
            case ExprKind::Int: {
                const bool fp = e->ty->is_ptr() && e->ty->base->kind == TypeKind::Func;
                const Func* g = fp ? notes.function_of(e->ival) : nullptr;
                return say(g ? notes.of(g) : nullptr);
            }
            case ExprKind::Cast:
                if (const StrictDecl* d = notes.cast(e)) return say(d);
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
                if (!e->fn->dispatcher) return fn(notes.result(e->fn), depth);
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
    bool said_nonnull(const Expr* e) const {
        bool all = true, any = false;
        types(e, 0, [&](const StrictType* t, int level) {
            any = true, all &= t && level >= 0 && usize(level) < t->levels.size() && t->levels[usize(level)].has(Ann::Nonnull);
        });
        return any && all;
    }
    static u8 stored(const NullValue& v) { return v.null == NonNull && v.assumed ? u8(NullUnknown) : v.null; }
    // A local or parameter with no '_Nonnull' holds whatever it was last given.
    bool takes_anything(const Expr* lv) const {
        if (lv->kind != ExprKind::Var || lv->var->global || lv->var->tls) return false;
        const StrictDecl* d = notes.of(lv->var);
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
                    report(loc, SafeC::FunctionType, "parameter {} of this function can't be null, but the pointer's type lets a caller pass null; "
                                "declare the parameter '_Nullable' and test it, or drop '_Nullable' from the pointer's type",
                           i + 1);
            if (ft->base->is_ptr() && written(have ? &have->ret : nullptr, 0) == MayBeNull
                && written(want ? &want->ret : nullptr, 0) == NonNull)
                report(loc, SafeC::FunctionType, "this function may return null, but the pointer's type says its result is never null; "
                            "declare the result '_Nullable' in the pointer's type");
        });
    }

    // ---- States

    static bool may_be_null(u8 n) { return n == MayBeNull || n == Unset; }
    static void meet(Vec<u32>& a, const Vec<u32>& b) { erase_if(a, [&](u32 x) { return !contains(b, x); }); }

    // Two paths settled a value differently. What a nonzero one proves on both
    // proves it here: by the value, or because that path knew it anyway.
    static void join(NullValue& x, const NullValue& y, const NullState& a, const NullState& b) {
        auto proves = [&](const Vec<u32>& l, bool l_can, const Vec<u32>& r, bool r_can) {
            Vec<u32> all;
            if (!l_can && !r_can) return all;
            auto try_place = [&](u32 q) {
                const bool la = a.at(q) == NonNull, ra = b.at(q) == NonNull;
                if ((!l_can || la || contains(l, q)) && (!r_can || ra || contains(r, q)) && !(la && ra)) all.push_back(q);
            };
            u32 n = u32(max(a.null.size(), b.null.size()));
            for (const Vec<u32>* v : {&l, &r})
                for (u32 q : *v) n = max(n, q + 1);
            for (u32 q = 1; q < n; ++q)
                if (a.at(q) == NonNull || b.at(q) == NonNull || contains(l, q) || contains(r, q)) try_place(q);
            return all;
        };
        Vec<u32> yes = proves(x.yes, x.can_true, y.yes, y.can_true), no = proves(x.no, x.can_false, y.no, y.can_false);
        x.yes = std::move(yes), x.no = std::move(no);
        // 'n ? p : NULL' is nonnull exactly when n is nonzero.
        const NullValue& first = x.second ? y : x;
        if (x.chosen_by && x.chosen_by == y.chosen_by && x.second != y.second && x.zero != y.zero && (x.zero ? y : x).null == NonNull && !(x.zero ? y : x).assumed)
            x.when = x.chosen_by, x.when_not = first.zero != first.chosen_not;
        else if (x.when != y.when || x.when_not != y.when_not) x.when = 0, x.when_not = false;
        x.chosen_by = 0, x.chosen_not = x.second = false, x.picked |= y.picked;
        x.null = x.null == MayBeNull || y.null == MayBeNull ? MayBeNull : NonNull;
        x.assumed |= y.assumed;
        x.zero &= y.zero, x.boolean &= y.boolean, x.plain_var &= y.plain_var;
        x.can_true |= y.can_true, x.can_false |= y.can_false;
        if (x.place != y.place) x.place = 0;
        if (x.obj != y.obj) x.obj = 0;
    }
    bool join(NullState& a, NullState&& b, const Edge& to, bool) {
        const bool head = in.blocks[to.to].loop_head;
        NullState was;
        if (head) was = a;
        for (usize i = a.vals.all.size(); i-- > 0;) {
            auto& [step, x] = a.vals.all[i];
            if (const NullValue* y = b.vals.get(step); !y) a.vals.all.erase(a.vals.all.begin() + isize(i));
            else if (!(x == *y)) join(x, *y, a, b);
        }
        a.null.resize(max(a.null.size(), b.null.size()), NullUnknown);
        for (usize i = 0; i < a.null.size(); ++i) {
            const u8 x = a.null[i], y = b.at(u32(i));
            a.null[i] = x == y ? x : u8(may_be_null(x) || may_be_null(y) ? MayBeNull : NullUnknown);
        }
        if (a.same != b.same) erase_if(a.same, [&](const PlacePair& x) { return !std::ranges::binary_search(b.same, x); });
        erase_if(a.to, [&](const PlacePair& x) { return !contains(b.to, x); });
        for (Implied& x : a.flags) {
            auto y = find(b.flags, x.flag, &Implied::flag);
            if (y == b.flags.end()) x.yes.clear(), x.no.clear();
            else meet(x.yes, y->yes), meet(x.no, y->no), x.boolean &= y->boolean;
        }
        erase_if(a.flags, [](const Implied& x) { return x.yes.empty() && x.no.empty(); });
        for (u32 q : b.given_out) add(a.given_out, q);
        if (!head) return true;
        // Places found since then grow the vector without changing what it says.
        was.null.resize(a.null.size(), NullUnknown);
        return !(was == a);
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
        Vec<u8> dead(places.size());
        for (u32 q = 1; q < places.size(); ++q) dead[q] = gone(q);
        for (u32 q = 1; q < st->null.size(); ++q)
            if (dead[q]) st->null[q] = NullUnknown;
        auto either = [&](const PlacePair& x) { return dead[x.first] || dead[x.second]; };
        auto is_dead = [&](u32 q) { return bool(dead[q]); };
        erase_if(st->same, either);
        // A new value in a named object does not change what points to it.
        erase_if(st->to, [&](const PlacePair& x) { return dead[x.first] || (dead[x.second] && !fixed(x.second)); });
        for (Implied& x : st->flags) erase_if(x.yes, is_dead), erase_if(x.no, is_dead);
        erase_if(st->flags, [&](const Implied& x) { return dead[x.flag] || (x.yes.empty() && x.no.empty()); });
        auto value = [&](NullValue& v) {
            erase_if(v.yes, is_dead), erase_if(v.no, is_dead), erase_if(v.names, is_dead);
            if (dead[v.place]) v.place = 0;
            if (dead[v.when]) v.when = 0;
            if (dead[v.chosen_by]) v.chosen_by = 0;
            // The address of a named object stays what it was. One found through a pointer names another object now.
            if (dead[v.obj] && !fixed(v.obj)) v.obj = 0;
        };
        for (auto& [step, v] : st->vals.all) value(v);
        if (held) value(*held);
    }

    // The places that are nonnull once 'from' are: other names of them, and what testing them tests.
    Vec<u32> proven(Vec<u32> work) const {
        Vec<u32> seen;
        while (!work.empty()) {
            const u32 x = work.back();
            work.pop_back();
            if (!followed(x) || contains(seen, x)) continue;
            seen.push_back(x);
            for (auto [a, b] : st->same)
                if (a == x || b == x) work.push_back(a == x ? b : a);
            // 'q = p ? &p->x : NULL': testing q tests p.
            if (auto i = find(st->flags, x, &Implied::flag); i != st->flags.end()) work.insert(work.end(), i->yes.begin(), i->yes.end());
        }
        return seen;
    }
    Vec<u32> proven(const NullValue& v, bool nonzero) const {
        Vec<u32> from = nonzero ? v.yes : v.no;
        if (nonzero && v.place) from.push_back(v.place);
        return proven(std::move(from));
    }
    // As a fact to keep with a value: only what is not known here anyway.
    Vec<u32> learned(const NullValue& v, bool nonzero) const {
        Vec<u32> all = proven(v, nonzero);
        erase_if(all, [&](u32 q) { return st->at(q) == NonNull; });
        return sort(all), all;
    }

    // ---- Values

    void deref(const Expr* ptr, const NullValue& v, SrcLoc loc) {
        if (v.null == MayBeNull) report(loc, SafeC::MayBeNull, "{} may be null here; test it before reading or writing through it", named(ptr));
    }

    NullValue load(const Expr* e, u32 at) {
        NullValue v;
        // A struct parameter is passed as the address of a copy.
        if (e->ty->kind == TypeKind::Ref) return v.obj = child(at, Place::Deref, 0), v;
        if (!e->ty->is_scalar()) return v;
        const bool ptr = e->ty->is_ptr(), known = followed(at);
        if (ptr) {
            v.obj = child(at, Place::Deref, 0);
            v.plain_var = e->kind == ExprKind::Var;
            if (auto i = find(st->to, at, &PlacePair::first); at && i != st->to.end()) v.obj = i->second;
            const u8 n = known ? st->at(at) : u8(NullUnknown);
            v.null = n == Unset ? MayBeNull : n != NullUnknown ? n : declared(e) == MayBeNull ? MayBeNull : NonNull;
            v.assumed = n == NullUnknown && !said_nonnull(e);
        }
        if (known) {
            if (ptr) v.place = at;
            if (auto i = find(st->flags, at, &Implied::flag); i != st->flags.end())
                v.yes = i->yes, v.no = i->no, v.boolean = i->boolean;
        }
        return v;
    }

    static const Expr* pointer_as_int(const Expr* e) {
        return e->kind == ExprKind::Cast && e->a->ty->is_ptr() ? e->a : nullptr;
    }
    void arithmetic(const Expr* ptr, const NullValue& v, SrcLoc loc) {
        if (v.null == MayBeNull && v.plain_var)
            report(loc, SafeC::MayBeNull, "{} may be null here; test it before moving it", named(ptr));
    }

    static NullValue truth() {
        NullValue v;
        v.boolean = true;
        return v;
    }
    // Conditions are read in the forms Safe C reads, and no others: a pointer or a flag, tested by itself, with '!', '&&' and
    // '||', or compared with a constant. A truth value that is computed with is a number like any other.
    static bool flag_place(const Expr* e) {
        while (e->kind == ExprKind::Cast && !e->spelled) e = e->a;
        return e->ty->is_ptr() || e->kind == ExprKind::Var || e->kind == ExprKind::Member || e->kind == ExprKind::Deref;
    }
    NullValue negated(const NullValue& v) const {
        NullValue r = truth();
        if (!v.picked) r.yes = learned(v, false), r.no = learned(v, true);
        r.can_true = v.can_false, r.can_false = v.can_true;
        return r;
    }

    NullValue compared(const Expr* e, const NullValue& l, const NullValue& r) const {
        const Expr *a = e->a, *b = e->b;
        const bool turned = skip_casts(a)->kind == ExprKind::Int;
        if (turned) swap(a, b);
        const Expr* k = skip_casts(b);
        if (k->kind != ExprKind::Int || (k->ival && a->ty->is_ptr())) return truth();
        if (!e->spelled && a->ty->is_integer() && !flag_place(a)) return truth(); // a '!' is written '== 0' in the tree
        const NullValue& v = turned ? r : l;
        NullValue zero = negated(v); // 'v == 0'
        if (k->ival) {
            // Equal to a nonzero constant is nonzero; different from it may still be nonzero.
            swap(zero.yes, zero.no), swap(zero.can_true, zero.can_false);
            if (!v.boolean || k->ival != 1) {
                meet(zero.no, zero.yes);
                if (v.boolean) zero.yes = zero.no;
                zero.can_true = zero.can_false = true;
            }
        }
        if (e->kind == ExprKind::Ne) swap(zero.yes, zero.no), swap(zero.can_true, zero.can_false);
        return zero;
    }

    NullValue address(const Expr* e, u32 obj) {
        NullValue v;
        v.obj = obj;
        const Type* t = e->a->ty;
        // An array or a function used as a pointer: nothing in the source says '&'.
        v.assumed = (t->kind == TypeKind::Array || t->kind == TypeKind::Func) && !e->spelled && e->ty->base != t;
        // A store nobody sees may change an index now, or fill in a zeroed struct.
        if (obj && places[obj].kind == Place::Root && t->is_integer()) {
            const Var* i = places[obj].var;
            drop([&](u32 q) {
                for (; q; q = places[q].up)
                    if (places[q].kind == Place::VarElem && places[q].var == i) return true;
                return false;
            });
        }
        if (obj && t->is_struct())
            for (u32 q = 1; q < st->null.size(); ++q)
                if (may_be_null(st->null[q]) && under(q, obj)) st->null[q] = NullUnknown;
        return v;
    }

    NullValue cast(const Expr* e, NullValue v) {
        if (e->ty->kind == TypeKind::Void) return {};
        if (e->ty->kind == TypeKind::Bool) {
            NullValue r = truth();
            if (!v.picked || !e->spelled) r.yes = learned(v, true), r.no = learned(v, false);
            r.picked = v.picked && !e->spelled;
            return r.zero = v.zero, r.can_true = v.can_true, r.can_false = v.can_false, r;
        }
        if (e->ty->is_integer() && e->spelled) v.yes.clear(), v.no.clear(), v.place = 0, v.can_true = v.can_false = true;
        // Cutting bits off can turn a nonzero value into zero.
        if (e->ty->is_integer() && e->ty->size < e->a->ty->size && !v.boolean) v.no.clear(), v.can_false = true;
        const StrictDecl* d = e->ty->is_ptr() ? notes.cast(e) : nullptr;
        // Such a cast is taken at its word here; what it is stored in goes by its own type.
        const StrictType* says = d ? &d->type : nullptr;
        if ((wrote_nonnull(says) || (notes.vouched(e) && written(says, 0) == NonNull)) && !v.zero) v.assumed |= v.null != NonNull, v.null = NonNull;
        if (d) check_function_type(e->a, says, e->ty, e->loc);
        return v;
    }

    // ---- Stores

    void store_forgets(const Expr* lv, u32 at) {
        if (!by_name(lv)) unseen_write();
        if (at) forget(at);
        if (lv->kind == ExprKind::Member) forget_elements(lv->a->ty->sd, u64(lv->ival));
        else if (lv->ty->is_struct() && lv->kind != ExprKind::Var) forget_elements(nullptr, 0);
        // '*pp' may be this variable.
        if (lv->kind == ExprKind::Var && lv->var->addr_taken && lv->ty->is_ptr())
            drop([&](u32 q) { return places[q].kind == Place::Deref && followed(q); });
    }
    Implied& flag(u32 at) {
        auto i = find(st->flags, at, &Implied::flag);
        if (i == st->flags.end()) i = st->flags.insert(std::ranges::upper_bound(st->flags, at, {}, &Implied::flag), Implied{at});
        return *i;
    }
    static void add(Vec<u32>& to, u32 q) {
        if (!contains(to, q)) to.push_back(q), sort(to);
    }

    static bool same_variable(const Expr* a, const Expr* b) {
        a = skip_casts(a);
        return a->kind == ExprKind::Var && b->kind == ExprKind::Var && a->var == b->var;
    }
    NullValue assign(const Expr* e, u32 at, NullValue v) {
        const Expr* lv = e->a;
        if (!lv->ty->is_scalar()) return store_forgets(lv, at), NullValue{};
        const bool ptr = lv->ty->is_ptr();
        if (ptr) {
            const u8 want = takes_anything(lv) ? u8(Unchecked) : declared(lv);
            if (v.null == MayBeNull && want == NonNull)
                report(e->b->loc.line ? e->b->loc : e->loc, SafeC::MayBeNull,
                       "null may be stored in {}, which is nonnull; test the value first, or declare {} '_Nullable'",
                       named(lv), named(lv));
            types(lv, 0, [&](const StrictType* t, int) { check_function_type(e->b, t, lv->ty, e->loc); });
        }
        if (!ptr && same_variable(e->b, lv)) v.yes.clear(), v.no.clear(); // 'ok = ok' is a new value of 'ok'
        put(lv, at, v);
        v.yes.clear(), v.no.clear(), v.names.clear(), v.picked = false;
        v.place = ptr && followed(at) ? at : 0;
        // The value of 'v = p' goes by the type of 'v'; a test of it is a test of 'v'.
        if (ptr && declared(lv) == MayBeNull) v.null = MayBeNull;
        v.assumed = ptr;
        if (ptr && !v.obj) v.obj = child(at, Place::Deref, 0);
        return v;
    }

    void put(const Expr* lv, u32 at, NullValue& v) {
        const bool ptr = lv->ty->is_ptr();
        // Every name of the value that the store does not change is a name of this place too.
        if (ptr && v.place) {
            v.names.push_back(v.place);
            for (auto [a, b] : st->same)
                if (a == v.place || b == v.place) v.names.push_back(a == v.place ? b : a);
        }
        held = &v;
        store_forgets(lv, at);
        held = nullptr;

        if (ptr && !at && v.null == MayBeNull && lv->kind == ExprKind::Deref) unseen_null();
        if (ptr && at && !followed(at) && v.null == MayBeNull) unseen_null();
        if (ptr && at && places[at].kind == Place::Deref && v.null == MayBeNull) unseen_null();
        if (!followed(at)) return;
        if (ptr) {
            st->set(at, stored(v));
            const isize before = isize(st->same.size());
            for (u32 q : v.names) st->same.push_back({min(q, at), max(q, at)});
            std::sort(st->same.begin() + before, st->same.end());
            std::inplace_merge(st->same.begin(), st->same.begin() + before, st->same.end());
            st->same.erase(std::unique(st->same.begin(), st->same.end()), st->same.end());
            if (v.obj && fixed(v.obj)) st->to.push_back({at, v.obj}), sort(st->to);
        }
        if (!v.yes.empty() || (!ptr && !v.no.empty())) {
            Implied& x = flag(at);
            x.yes = v.yes, x.no = ptr ? Vec<u32>() : v.no, x.boolean = v.boolean;
        }
        if (ptr && v.when) {
            Implied& x = flag(v.when);
            add(v.when_not ? x.no : x.yes, at);
        }
    }

    // Someone else's code ran, or something was written that no name here says: any flag it could reach may hold
    // another value now, and says nothing of other places.
    void unseen_write() {
        auto reached = [&](u32 q) {
            for (; places[q].kind == Place::Field; q = places[q].up) {}
            return q && (places[q].kind != Place::Root || places[q].var->global || places[q].var->tls || places[q].var->addr_taken);
        };
        erase_if(st->flags, [&](const Implied& x) { return reached(x.flag); });
        for (auto& [step, v] : st->vals.all) {
            if (reached(v.when)) v.when = 0;
            if (reached(v.chosen_by)) v.chosen_by = 0;
        }
    }
    static bool by_name(const Expr* lv) {
        while (lv->kind == ExprKind::Member) lv = lv->a;
        return lv->kind == ExprKind::Var;
    }

    // Null went through a pointer we can't follow: it may point to any pointer
    // variable whose address was taken.
    void unseen_null() {
        for (const auto& [v, q] : roots)
            if (v->addr_taken && v->ty->is_ptr() && !v->global) st->set(q, MayBeNull);
    }

    // A pointer variable or field that starts out null and was given nothing yet.
    void starts_null(u32 at, const Type* t, int depth = 0) {
        if (!at) return;
        if (t->is_ptr()) return st->set(at, depth || places[at].kind == Place::Field ? MayBeNull : Unset);
        if (!t->is_struct() || !t->sd || t->sd->is_union || depth > 8) return;
        for (const Field& x : t->sd->fields)
            if (!x.in_union) starts_null(child(at, Place::Field, x.offset, nullptr, t->sd), x.ty, depth + 1);
    }

    // The expressions of a braced list ran before the list is written: this hands
    // them to the fields in the same order.
    struct Leaves {
        NullFlow& a;
        Span<const u32> steps;
        // Taken one by one, each moves all that wait behind it: a table of thousands is taken at once.
        Vec<NullValue> all = {};
        usize i = 0;
        NullValue next() { return all.empty() ? a.take(steps[i++]) : std::move(all[i++]); }
    };
    static void skip_leaves(const Expr* list, Leaves& leaf) {
        for (const Expr* x : list->args())
            if (x->kind == ExprKind::InitList) skip_leaves(x, leaf);
            else leaf.next();
    }
    // An expression in a list with nothing to go to.
    void loose(const Expr* x, Leaves& leaf) {
        if (x->kind == ExprKind::InitList) init_list(x, x->ty, nullptr, 0, false, leaf);
        else leaf.next();
    }

    // cst: the elements can't be changed later. zeros: the list, or one around it, was written with plain zeros only.
    void init_list(const Expr* list, const Type* t, const StrictType* ann, u32 at, bool cst, Leaves& leaf, bool zeros = false) {
        zeros = zeros || notes.plain_zeros(list);
        const auto& xs = list->args();
        const bool whole = zeros && all_zero(list);
        if (t->kind == TypeKind::Array) {
            const Type* el = t->base;
            for (const Expr* x : xs) {
                if (x->kind == ExprKind::InitList) {
                    if (x->ty && x->ty->kind == TypeKind::Void) skip_leaves(x, leaf);
                    else init_list(x, el, ann, 0, cst, leaf, zeros);
                    continue;
                }
                const NullValue v = leaf.next();
                if (!el->is_ptr()) continue;
                if (v.null == MayBeNull && written(ann, 0) == NonNull && !(whole && !cst))
                    report(x->loc.line ? x->loc : list->loc, SafeC::MayBeNull,
                           "null in an array of nonnull pointers; declare the elements '_Nullable', or leave null out");
                check_function_type(x, ann, el, x->loc);
            }
            bool missing = i64(xs.size()) < t->count;
            for (usize i = 0; i < xs.size(); ++i) missing |= left_out(list, i);
            if (missing && el->is_ptr() && cst && written(ann, 0) == NonNull)
                report(list->loc, SafeC::MayBeNull, "elements left out of this list are null, in an array of nonnull pointers; "
                                  "declare the elements '_Nullable', or give each one a value");
            return;
        }
        if (!t->is_struct() || !t->sd) {
            for (const Expr* x : xs) loose(x, leaf);
            return;
        }
        starts_null(at, t);
        for (usize i = 0; i < xs.size(); ++i) {
            if (left_out(list, i)) continue;
            const Expr* x = xs[i];
            if (i >= t->sd->fields.size()) {
                loose(x, leaf);
                continue;
            }
            const Field& fd = t->sd->fields[i];
            const StrictDecl* d = notes.of(t->sd, fd);
            const StrictType* type = d ? &d->type : nullptr;
            const u32 to = child(at, Place::Field, fd.offset, nullptr, t->sd);
            if (x->kind == ExprKind::InitList) {
                init_list(x, fd.ty, type, to, fd.is_const, leaf, zeros);
                continue;
            }
            const NullValue v = leaf.next();
            if (!fd.ty->is_ptr()) {
                // A struct copied in whole says nothing about its fields.
                if (fd.ty->is_struct() && to) forget(to);
                continue;
            }
            if (v.null == MayBeNull && written(type, 0) == NonNull && !whole)
                report(x->loc.line ? x->loc : list->loc, SafeC::MayBeNull,
                       "null given to '{}', a nonnull member; give it a value, or declare it '_Nullable'",
                       interner().name(fd.name));
            check_function_type(x, type, fd.ty, x->loc);
            if (to) st->set(to, stored(v));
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
        if (!c.pointer) return notes.param(c.fn, i);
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

    NullValue call(const Expr* e, Span<const u32> steps) {
        const Func* fn = e->fn;
        Vec<NullValue> vals;
        for (u32 s : steps) vals.push_back(take(s));
        if (!fn) return unseen_write(), NullValue{};
        Callee c{fn};
        c.name = interner().name(fn->name);
        const auto& args = e->args();
        if (Builtin::first(c.name) && !args.empty()) return vals[0];
        c.pointer = fn->dispatcher;
        c.system = !c.pointer && (fn->runtime || !fn->loc.line || diag_line_in_system_header(fn->loc.line));
        if (!(c.system && Libc::has(c.name, Libc::WritesNothing))) unseen_write();
        if (c.pointer) {
            const Expr* fp = args[fn->fp_id];
            if (vals[fn->fp_id].null == MayBeNull)
                report(e->loc, SafeC::MayBeNull, "{} may be null here; test it before calling through it", named(fp));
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
                const StrictDecl* d = notes.of(var);
                const u8 n = st->at(x) ? st->at(x) : written(d ? &d->type : nullptr, 0);
                if (n == MayBeNull)
                    report(loc, SafeC::MayBeNull, "'{}' may be null here, and the function may read it as nonnull through this address; "
                                "test it first, or declare what the parameter points to '_Nullable'",
                           interner().name(var->name));
            }
        });
        // Coming back from the call proves an argument was not null. It says nothing of
        // what the call stored, so this comes before the out parameters: 'f(&p, p)'.
        each_param([&](usize i, const Expr*, const NullValue& v, const Type*) {
            if (v.place && wrote_nonnull(param(c, i))) st->set(v.place, NonNull);
        });
        each_param([&](usize i, const Expr*, const NullValue& v, const Type* t) {
            const u32 x = pointed(v, t);
            if (!x || ((t->pcv | t->base->cv) & Type::cv_const)) return;
            // An owner out parameter: the ownership check asks for the test after the call.
            if (const StrictType* a = param(c, i); a && a->levels.size() > 1 && (a->levels[1].has(Ann::Owned) || a->levels[1].has(Ann::OwnedBy)))
                return add(st->given_out, x);
            const bool may_be_null = written(param(c, i), 1) == MayBeNull;
            forget(x);
            st->set(x, may_be_null ? MayBeNull : NonNull);
        });

        NullValue r;
        if (!e->ty->is_ptr()) return r;
        u8 n = declared(e);
        if (n == NonNull && !c.pointer && Libc::has(c.name, Libc::MayBeNull) && !wrote_nonnull(notes.result(fn))) n = MayBeNull;
        r.null = n == MayBeNull ? MayBeNull : NonNull;
        r.assumed = !said_nonnull(e);
        return r;
    }

    // A function that tests a parameter nobody annotated takes null there, if its
    // body holds up when it gets one. The body may come later in the file.
    void null_argument(const Callee& c, usize i, SrcLoc loc, const String& what) {
        if (!settled || quiet) return;
        const StrictType* t = param(c, i);
        if (!c.pointer && !c.system && i < 64 && !wrote_nonnull(t)) {
            auto it = notes.tables().takes_null.find(c.fn);
            if (it != notes.tables().takes_null.end()) {
                if (it->second >> i & 1) return;
            } else if (!trial) {
                return notes.tables().null_args.push_back({c.fn, u32(i), loc, what});
            }
        }
        report(loc, SafeC::MayBeNull, "{} may be null here, and parameter {} can't be; test it first", what, i + 1);
    }

    // ---- Steps

    NullValue take(u32 step) { return step == none ? NullValue() : st->vals.take(step); }
    // The place an operand names. A value that is no place (a struct a call returned) names none.
    u32 place_of(u32 step) {
        const NullValue v = take(step);
        return in.elements[step].kind == EK::Place ? v.obj : 0;
    }

    NullValue place(const Expr* e, Span<const u32> on) {
        NullValue v;
        switch (e->kind) {
            case ExprKind::Var: v.obj = null_volatile(e) ? 0 : root(e->var); break;
            case ExprKind::Member: {
                const u32 of = place_of(on[0]);
                v.obj = child(null_volatile(e) ? 0 : of, Place::Field, u64(e->ival), nullptr, e->a->ty->sd);
                break;
            }
            case ExprKind::Deref: {
                const NullValue ptr = take(on[0]);
                deref(e->a, ptr, e->loc);
                v.obj = null_volatile(e) ? 0 : ptr.obj;
                break;
            }
            default: break;
        }
        return v;
    }

    NullValue compute(const Expr* e, Span<const u32> on) {
        NullValue v = computed(e, on);
        if (v.assumed && in.annotations->tables().address_of.contains(e)) v.assumed = false; // '&a[i]'
        return v;
    }
    NullValue computed(const Expr* e, Span<const u32> on) {
        switch (e->kind) {
            case ExprKind::Int: {
                NullValue v;
                v.zero = e->ival == 0, v.boolean = e->ival == 0 || e->ival == 1;
                v.can_true = !v.zero, v.can_false = v.zero;
                if (e->ty->is_ptr() && v.zero) v.null = MayBeNull;
                return v;
            }
            case ExprKind::AddrOf: return address(e, place_of(on[0]));
            case ExprKind::Cast:
                // '&*p' reads nothing, but it says there is an object there.
                if (const auto& known = in.annotations->tables().address_of; known.contains(e) && known.find(e)->second->kind == ExprKind::Deref)
                    {
                    const NullValue v = take(on[0]);
                    return deref(e->a, v, e->loc), cast(e, v);
                }
                return cast(e, take(on[0]));
            case ExprKind::LogNot: return negated(take(on[0]));
            case ExprKind::StmtExpr: return take(on[0]);
            case ExprKind::Eq:
            case ExprKind::Ne: {
                const NullValue a = take(on[0]), b = take(on[1]);
                return compared(e, a, b);
            }
            case ExprKind::Add:
            case ExprKind::Sub: {
                const NullValue a = take(on[0]), b = take(on[1]);
                NullValue v;
                if (!e->ty->is_ptr()) {
                    // 'p - q' arrives as the difference of two addresses.
                    const Expr *l = pointer_as_int(e->a), *r = pointer_as_int(e->b);
                    if (e->kind == ExprKind::Sub && l && r) arithmetic(l, a, e->loc), arithmetic(r, b, e->loc);
                    return v;
                }
                const bool left = e->a->ty->is_ptr();
                const Expr *ptr = left ? e->a : e->b, *by = left ? e->b : e->a;
                const NullValue& from = left ? a : b;
                if (!is_null_int(by)) arithmetic(ptr, from, e->loc);
                v.null = from.null, v.assumed = from.assumed;
                v.obj = e->kind == ExprKind::Add ? indexed(from.obj, by) : 0;
                return v;
            }
            case ExprKind::Syscall: {
                const bool atomic = (asm_kind(e) >= AsmOp::AtomicLoad && asm_kind(e) <= AsmOp::AtomicXor) || asm_kind(e) == AsmOp::AtomicNand;
                for (usize i = 0; i < on.size(); ++i)
                    if (const NullValue v = take(on[i]); i == 1 && atomic) deref(e->args()[i], v, e->loc);
                return unseen_write(), NullValue{};
            }
            default: break;
        }
        for (u32 s : on) take(s);
        return {};
    }

    NullValue update(const Expr* e, u32 at) {
        const NullValue v = load(e->a, at);
        const bool ptr = e->ty->is_ptr();
        if (ptr) arithmetic(e->a, v, e->loc);
        store_forgets(e->a, at);
        if (ptr && followed(at)) st->set(at, stored(v));
        NullValue r;
        r.null = v.null, r.assumed = v.assumed;
        return r;
    }

    NullValue move_out(const Expr* e, const Expr* lv, u32 at) {
        const NullValue v = load(lv, at);
        if (declared(lv) != MayBeNull)
            report(e->loc, SafeC::MayBeNull, "'_Take' leaves null behind, so {} must be declared '_Nullable'", named(lv));
        store_forgets(lv, at);
        if (followed(at)) st->set(at, contains(st->given_out, at) ? v.null : MayBeNull);
        // What '_Take' gives has the declared type of the place: a test of the place before it says nothing.
        NullValue r;
        r.null = MayBeNull;
        return r;
    }

    void braced(const Expr* e, Span<const u32> on) {
        const Expr* lv = nullptr;
        const Var* v = nullptr;
        u32 at = 0;
        if (on[0] != none) {
            const Element& to = in.elements[on[0]];
            if (to.kind == EK::Decl) v = to.node.var(), at = root(v);
            else lv = to.node.expr(), at = place_of(on[0]);
        }
        Leaves leaf{*this, on.subspan(1)};
        // Filling in a struct that is followed can change what the values after it say.
        const auto at_once = [&](const Type* t) { if (!at || !t->is_struct()) leaf.all = st->vals.take(leaf.steps); };
        if (e->kind != ExprKind::InitList) return void(leaf.next());
        if (global && e == global->init) return at_once(global->type), init_list(e, global->type, global->ann, 0, global->var && global->var->is_const, leaf);
        if (lv) store_forgets(lv, at);
        const bool var = lv && lv->kind == ExprKind::Var;
        if (var) v = lv->var;
        const StrictDecl* d = v ? notes.of(v) : nullptr;
        const Type* t = v ? v->ty : lv ? lv->ty : e->ty;
        at_once(t);
        init_list(e, t, d ? &d->type : nullptr, at, v && v->is_const, leaf);
    }

    // The value of one arm, on the way to where the arms meet.
    NullValue choose(const Element& s, NullValue v) {
        const Expr* e = s.node.expr();
        if (e->kind != ExprKind::Cond) {
            v = truth();
            return v.can_true = s.arm, v.can_false = !s.arm, v;
        }
        Vec<u32> yes = learned(v, true), no = learned(v, false);
        v.yes = std::move(yes), v.no = std::move(no);
        v.place = v.when = 0, v.plain_var = v.when_not = false;
        v.second = s.arm, v.chosen_by = 0, v.chosen_not = false, v.picked = true;
        if (!e->ty->is_ptr()) return v;
        const Expr* flag = skip_casts(e->a);
        for (; flag->kind == ExprKind::LogNot || (flag->kind == ExprKind::Eq && is_null_int(flag->b)); v.chosen_not = !v.chosen_not)
            flag = skip_casts(flag->a);
        if (flag->kind == ExprKind::Var && flag->var->ty->is_integer() && !null_volatile(flag) && !reaches(e, flag->var)) v.chosen_by = root(flag->var);
        return v;
    }
    // Does e change v, or take its address? What else e writes counts where v has one.
    static bool reaches(const Expr* e, const Var* v) {
        if (!e) return false;
        const bool writes = e->kind == ExprKind::Call || e->kind == ExprKind::Syscall
            || ((e->kind == ExprKind::Assign || e->kind == ExprKind::PreInc || e->kind == ExprKind::PostInc) && !by_name(e->a));
        if (writes && (v->addr_taken || v->global)) return true;
        if (e->kind == ExprKind::AddrOf || e->kind == ExprKind::Assign || e->kind == ExprKind::PreInc || e->kind == ExprKind::PostInc)
            if (e->a->kind == ExprKind::Var && e->a->var == v) return true;
        if (e->kind == ExprKind::StmtExpr) return true;
        return reaches(e->a, v) || reaches(e->b, v) || reaches(e->third(), v) || any_of(e->args(), [&](const Expr* x) { return reaches(x, v); });
    }

    void returns(const Expr* e, SrcLoc at, const NullValue& v) {
        if (global) {
            if (e->kind != ExprKind::InitList && global->type->is_ptr()) starts(v);
            return;
        }
        const Type* t = in.fn->ty->base;
        if (!t || !t->is_ptr()) return;
        const SrcLoc loc = e->loc.line ? e->loc : at;
        const StrictType* want = notes.result(in.fn);
        if (v.null == MayBeNull && written(want, 0) == NonNull)
            report(loc, SafeC::MayBeNull, "{} may be null here, and this function's result can't be; "
                        "test it first, or declare the result '_Nullable'", named(e));
        check_function_type(e, want, t, loc);
    }
    void starts(const NullValue& v) {
        const Expr* e = global->init;
        if (v.null == MayBeNull && written(global->ann, 0) == NonNull) {
            const SrcLoc at = e && e->loc.line ? e->loc : global->loc;
            if (global->var)
                report(at, SafeC::MayBeNull,
                       "'{}' is nonnull and starts out null; give it a value, or declare it '_Nullable'", interner().name(global->var->name));
            else // a compound literal: no variable, and what its type was annotated with is not kept
                report(at, SafeC::LengthUnknown,
                       "this compound literal is a pointer that starts out null; declare a '_Nullable' variable and use its address");
        }
        if (e) check_function_type(e, global->ann, global->type, global->loc);
    }

    void step(u32 i, NullState& state, bool last) {
        const Element& s = in.elements[i];
        const bool scope = s.kind == EK::ScopeStart || s.kind == EK::ScopeEnd || s.kind == EK::TempEnd;
        const Span<const u32> on = scope ? Span<const u32>() : in.operands_of(s);
        const Expr* e = s.node.expr();
        st = &state, settled = last;
        quiet = s.stmt != none && notes.trusted(in.stmts[s.stmt]);
        NullValue v;
        switch (s.kind) {
            case EK::Value: v = compute(e, on); break;
            case EK::Place: v = place(e, on); break;
            case EK::Load: v = load(e, place_of(on[0])); break;
            case EK::Store: {
                const u32 at = place_of(on[0]);
                v = assign(e, at, take(on[1]));
                break;
            }
            case EK::Update: v = update(e, place_of(on[0])); break;
            case EK::Init: braced(e, on); break;
            case EK::Call: v = call(e, on); break;
            case EK::Take: {
                const u32 at = place_of(on[0]);
                v = move_out(e, in.elements[on[0]].node.expr(), at);
                break;
            }
            case EK::Choose:
                v = choose(s, take(on[0]));
                if (in.elements[on[1]].used) st->vals.set(on[1], std::move(v));
                return;
            case EK::Decl: {
                const Var* x = s.node.var();
                const u32 at = root(x);
                forget(at); // each time round a loop it is a new variable
                if (!s.node.stmt()->expr) starts_null(at, x->ty);
                return;
            }
            case EK::Return:
                if (on[0] != none) returns(global ? global->init : s.node.stmt()->expr, s.node.loc(), take(on[0]));
                return;
            case EK::Merge: // its arms left the value here
            case EK::ScopeStart:
            case EK::ScopeEnd:
            case EK::TempEnd: return;
        }
        if (s.used) st->vals.set(i, std::move(v));
    }

    bool branch(const Plugin::Block& b, const Edge& to, NullState& state) {
        st = &state;
        const NullValue v = take(b.condition);
        // The graph tests a constant only where both ways count, whatever it is.
        const Expr* c = in.elements[b.condition].node.expr();
        while (c && c->kind == ExprKind::Cast) c = c->a;
        if (c && c->kind == ExprKind::Int) return true;
        if (to.kind != Edge::Kind::True && to.kind != Edge::Kind::False) return true;
        const bool nonzero = to.kind == Edge::Kind::True;
        if (nonzero ? !v.can_true : !v.can_false) return false;
        if (!v.picked)
            for (u32 q : proven(v, nonzero)) st->set(q, NonNull);
        return true;
    }

    // ---- Which parameters the body itself compares with null

    Vec<const Var*> tested() const {
        Vec<const Var*> vars;
        auto test = [&](u32 i) {
            for (;;) {
                if (i == none) return;
                const Element& s = in.elements[i];
                const Expr* e = s.node.expr();
                const bool looks_through = s.kind == EK::Value ? e->kind == ExprKind::Cast && e->ty->is_scalar() && !notes.forged(e) && !notes.cast(e)
                    : s.kind == EK::Call && s.count && e->fn && Builtin::first(interner().name(e->fn->name));
                if (looks_through) {
                    i = in.operands_of(s)[0];
                    continue;
                }
                if (s.kind == EK::Load && e->kind == ExprKind::Var && e->ty->is_ptr() && contains(in.fn->params, e->var) && !contains(vars, e->var))
                    vars.push_back(e->var);
                return;
            }
        };
        for (const Plugin::Block& b : in.blocks)
            if (b.nexts && in.edges[b.next].kind == Edge::Kind::True) test(b.condition);
        for (const Element& s : in.elements) {
            const Expr* e = s.node.expr();
            if (s.kind == EK::Choose && e->ty->is_scalar()) test(in.operands_of(s)[0]);
            if (s.kind != EK::Value) continue;
            const Span<const u32> on = in.operands_of(s);
            if (e->kind == ExprKind::LogNot || (e->kind == ExprKind::Cast && e->ty->kind == TypeKind::Bool && e->a->ty->is_ptr())) test(on[0]);
            if (e->kind != ExprKind::Eq && e->kind != ExprKind::Ne) continue;
            const bool turned = skip_casts(e->a)->kind == ExprKind::Int;
            const Expr *a = turned ? e->b : e->a, *k = skip_casts(turned ? e->a : e->b);
            if (k->kind == ExprKind::Int && !(k->ival && a->ty->is_ptr())) test(on[turned]);
        }
        return vars;
    }

    bool run(const Vec<const Var*>& maybe_null = {}) {
        NullState entry;
        for (const Var* v : maybe_null) entry.set(root(v), MayBeNull);
        return Plugin::solve(in, std::move(entry), *this);
    }
};

// What --strict runs on every body, in the form a plugin's 'analyze' has.
static void null_analyze(const Plugin::FunctionIn& in, Plugin::Diags& out) {
    NullFlow n{in, *in.annotations, out};
    if (!n.run()) out.error(Plugin::Node::pos(in.fn->loc), with_code("this function is too complicated to check for null pointers; split it up", SafeC::NoOwnershipRule));
    const Func* f = in.fn;
    const Vec<const Var*> tested = n.tested();
    u64 takes = 0;
    Vec<const Var*> ok;
    for (usize i = f->hidden; i < f->params.size() && i < f->hidden + 64u; ++i) {
        if (!contains(tested, f->params[i]) || NullFlow::wrote_nonnull(in.annotations->param(f, i - f->hidden))) continue;
        NullFlow again{in, *in.annotations, out};
        again.trial = true;
        Vec<const Var*> maybe_null = ok;
        maybe_null.push_back(f->params[i]);
        if (again.run(maybe_null) && !again.failed) ok.push_back(f->params[i]), takes |= u64{1} << (i - f->hidden);
    }
    in.annotations->tables().takes_null[f] = takes;
}

void Parser::strict_null_function(Func* f, Stmt* body, const FlowBuilder& graph) {
    // What the parser made of a statement with an error in it says nothing about the pointers.
    if (strict_unsafe(f) || f->body_errors) return;
    Plugin::Annotations notes(*this);
    Plugin::Diags out;
    null_analyze(graph.g.view(f, body, &notes), out);
    Plugin::report(nullptr, out.messages, f->loc);
}

void Parser::strict_null_end() {
    for (const StrictTables::NullArg& a : strict_.null_args) {
        auto it = strict_.takes_null.find(a.fn);
        if (it == strict_.takes_null.end() || !(it->second >> a.param & 1))
            strict_error(a.loc, SafeC::MayBeNull, "{} may be null here, and parameter {} can't be; test it first", a.what, a.param + 1);
    }
    strict_.null_args.clear();
}

void Parser::strict_null_list(const Expr* written, const Expr* checked) {
    if (strict_safe && written->kind == ExprKind::InitList && !spells_null(written)) strict_.zero_lists.insert(checked);
}

// A variable that lives as long as the program, or a compound literal like one
// (v is null). Its initializer is a constant: a graph of one block.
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
    strict_bounds_static(t, init, ann, loc);
    if (!t->is_ptr() && !(init && init->kind == ExprKind::InitList)) return;
    FlowGraph g;
    if (init) FlowBuilder{*this, nullptr, g}.initializer(init);
    Plugin::Annotations notes(*this);
    Plugin::Diags out;
    const Plugin::FunctionIn in = g.view(nullptr, init, &notes);
    const NullFlow::Static global{v, t, init, ann, loc};
    NullFlow n{in, notes, out};
    n.global = &global;
    if (init) {
        n.run();
    } else {
        NullValue zero;
        zero.null = MayBeNull;
        n.settled = true, n.starts(zero);
    }
    Plugin::report(nullptr, out.messages, loc);
}

}
