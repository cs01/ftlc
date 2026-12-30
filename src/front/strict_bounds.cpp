// MIT License, see LICENSE
// --strict: every access is proven in bounds at compile time, and a pointer
// never loses or outgrows its length.
//
// One walk over a body carries inequalities 'x - y <= c' between the integers it
// can name: variables, fields reached from one, lengths, and where each local
// pointer stands in its buffer. An index is accepted only if they imply it.
// Loops are walked until the facts at their head stop changing; errors come from
// a last walk over the settled states.

#include "front/parser_impl.h"

namespace Ftl {

namespace {

// Numbers past 'big' are dropped, so sums of a few of them can't overflow.
constexpr i64 none = INT64_MAX, big = i64{1} << 61;

struct LinTerm {
    u32 v;
    i64 k;
    bool operator==(const LinTerm&) const = default;
};
// c + k1*v1 + k2*v2 + ..., in whole numbers that never wrap.
struct Lin {
    static constexpr u32 most = 6;
    LinTerm t[most]{};
    u32 n = 0;
    bool ok = true;       // false: nothing is known of the value
    bool written = false; // a constant in the source, not one found by following values
    i64 c = 0;
};

Lin lin(i64 c) {
    Lin l;
    l.c = c, l.ok = c < big && c > -big;
    return l;
}
Lin lin_var(u32 v, i64 k = 1) {
    Lin l;
    l.t[0] = {v, k}, l.n = 1;
    return l;
}
Lin unknown() {
    Lin l;
    l.ok = false;
    return l;
}
// a + k*b
Lin plus(const Lin& a, const Lin& b, i64 k = 1) {
    Lin r;
    r.ok = a.ok && b.ok;
    if (!r.ok) return r;
    r.written = a.written && b.written;
    i64 bc;
    if (__builtin_mul_overflow(b.c, k, &bc) || __builtin_add_overflow(a.c, bc, &r.c) || r.c >= big || r.c <= -big) return unknown();
    u32 i = 0, j = 0;
    while (i < a.n || j < b.n) {
        LinTerm x{};
        i64 kb = 0;
        if (j < b.n && (__builtin_mul_overflow(b.t[j].k, k, &kb) || kb >= big || kb <= -big)) return unknown();
        if (j >= b.n || (i < a.n && a.t[i].v < b.t[j].v)) x = a.t[i++];
        else if (i >= a.n || b.t[j].v < a.t[i].v) x = {b.t[j++].v, kb};
        else x = {a.t[i].v, a.t[i].k + kb}, ++i, ++j;
        if (!x.k) continue;
        if (r.n == Lin::most || x.k >= big || x.k <= -big) return unknown();
        r.t[r.n++] = x;
    }
    return r;
}
Lin plus(const Lin& a, i64 c) { return plus(a, lin(c)); }
Lin minus(const Lin& a, const Lin& b) { return plus(a, b, -1); }
Lin times(const Lin& a, i64 k) {
    Lin r = plus(lin(0), a, k);
    r.written = a.written && r.ok;
    return r;
}
// l / k, if that is exact for every value of the variables.
Lin divided(Lin l, i64 k) {
    if (!l.ok || k <= 0 || l.c % k) return unknown();
    for (u32 i = 0; i < l.n; ++i) {
        if (l.t[i].k % k) return unknown();
        l.t[i].k /= k;
    }
    l.c /= k;
    return l;
}
bool constant(const Lin& l) { return l.ok && !l.n; }
bool is_const(const Lin& l, i64 c) { return constant(l) && l.c == c; }

i64 floor_div(i64 a, i64 b) { return a / b - (a % b != 0 && (a < 0) != (b < 0)); }

// x - y <= c
struct Fact {
    u32 x, y;
    i64 c;
    bool operator==(const Fact&) const = default;
};

// Something the state is about.
struct Known {
    enum Kind : u8 {
        Num,            // the integer at a place
        Off, Cnt,       // where a local pointer stands in its buffer and how long that is, in elements
        Len,            // strlen of the string a place points to
        Tmp, Hold,      // the value of an expression; a copy of one that later operands can't change
        Spare,
        Sum, Diff,      // a + b, a - b
    };
    Kind kind;
    u32 a = 0, b = 0;
    i64 lo = -none, hi = none; // what its type allows
    const Type* ty = nullptr;
    Vec<u32> uses; // the sums and differences made of it
    bool kept = false; // a sum that was worked out for a store or a condition, see 'keeping'
};

struct Cell {
    enum Kind : u8 { Root, Field, Deref };
    u32 up = 0;
    Kind kind = Root;
    bool followed = false; // what a test shows of it holds until a store or a call that may reach it
    bool through = false;  // a pointer is on the way here
    u64 off = 0;
    const Var* var = nullptr;
    const StructDef* sd = nullptr;
    const StrictType* type = nullptr;
    int level = 0;
    const Type* ty = nullptr;
    Vec<u32> kids;
};

// Whose memory a pointer was given: a fresh allocation is no one else's.
enum class Mem : u8 { Any, Param, Alloc };

struct PtrInfo {
    u32 at;
    u32 obj = 0;  // the place it points to
    u32 base = 0; // names the buffer
    u32 local = 0;
    Mem mem = Mem::Any;
    u32 from = 0;
    enum Unit : u8 { Elements, Bytes, Neither } unit = Elements; // what Off and Cnt count; Neither: they say nothing
    bool operator==(const PtrInfo&) const = default;
};

// A terminator is known to lie in the buffer 'base': at byte 'pos', or (without
// one) somewhere at or after its start provided 'cond' is not negative.
struct Zero {
    u32 base, pos, cond;
    bool operator==(const Zero&) const = default;
};

// lo <= v <= hi
struct Limit {
    u32 v;
    i64 lo = -none, hi = none;
    bool operator==(const Limit&) const = default;
};

struct BoundsState {
    bool live = true;
    Vec<Limit> limits; // sorted by v; none that says nothing
    Vec<Fact> facts; // sorted by x, y
    Vec<u32> nonzero;
    Vec<Zero> zeros;
    Vec<PtrInfo> ptrs; // sorted by place
    bool operator==(const BoundsState&) const = default;
};

struct Ptr {
    enum Kind : u8 { None, Null, Single, Terminated, Wide, Unsafe };
    Lin off, cnt; // bytes
    const StructDef* sd = nullptr; // the field it was taken from
    u64 field = 0;
    const StrictType* type = nullptr;
    const Func* fn = nullptr; // a function by name
    u32 obj = 0, base = 0, local = 0, from = 0;
    int level = 0;
    Kind kind = None;
    bool known = false;    // off and cnt are
    bool literal = false;  // a string literal
    bool no_length = false;
    bool counted = false;
    bool ended = false;    // a '__null_terminated' array
    bool unchecked = false;
    Mem mem = Mem::Any;
};

struct Val {
    Lin n = unknown();
    Ptr p;
    u32 place = 0; // a struct: where it was read from
};

struct Lv {
    const StructDef* sd = nullptr;
    u64 field = 0;
    const StrictType* type = nullptr;
    u32 at = 0;
    u32 local = 0; // the variable it is a part of
    u32 from = 0;
    int level = 0;
    bool mem = false;
    Mem from_mem = Mem::Any;
};

// What a declaration says of a pointer.
struct Said {
    const Expr* count = nullptr;
    i64 unit = 1;
    Ptr::Kind kind = Ptr::None;
    bool unknown = false;  // a length we can't read
    bool or_null = false;
    bool single_written = false;
    bool unchecked = false; // '_Unchecked': a pointer like any other, but only '__unsafe' code follows it
    const StrictType* type = nullptr; // where it was said, for what the levels inside say
    int level = -1;
};

struct Effects {
    Vec<const Var*> reads, writes;
    Vec<Pair<const StructDef*, u64>> field_reads, field_writes;
    bool mem_read = false, mem_write = false;
};

const Expr* bare(const Expr* e) {
    while (e->kind == ExprKind::Cast) e = e->a;
    return e;
}
bool left_out(const Expr* e) { return e->kind == ExprKind::InitList && e->ty && e->ty->kind == TypeKind::Void && e->args().empty(); }

u64 field_key(const Field& f) { return u64{f.offset} << 8 | (f.bit_width ? f.bit_offset + 1u : 0u); }
u64 field_key(const Expr* m) { return u64(m->ival) << 8 | (m->bit_width ? m->bit_offset + 1u : 0u); }

bool same(const Expr* a, const Expr* b) {
    if (a->kind != b->kind) return false;
    switch (a->kind) {
        case ExprKind::Var: return a->var == b->var;
        case ExprKind::Int: return a->ival == b->ival;
        case ExprKind::Member: return a->ival == b->ival && a->bit_offset == b->bit_offset && same(a->a, b->a);
        case ExprKind::Deref:
        case ExprKind::AddrOf:
        case ExprKind::Cast: return same(a->a, b->a);
        case ExprKind::Add:
        case ExprKind::Sub:
        case ExprKind::Mul: return same(a->a, b->a) && same(a->b, b->b);
        default: return false;
    }
}

// For the order of operands: what the compiler works out itself has no effects, and what printf and its kin are
// lowered to writes only to the buffer __ftl_sink_open is given.
bool no_effects(StringView n) {
    return Libc::has(n, Libc::WritesNothing) || n.starts_with("__builtin_") || n.starts_with("__ftl_put_") || n.starts_with("__ftl_sink_");
}
bool stops_here(const Func* f) {
    return (f->attrs & FnAttr::NoReturn) || Libc::has(interner().name(f->name), Libc::Ends);
}

}

struct Parser::StrictBounds {
    Parser& p;
    Func* f;
    bool proven = false; // every access, not only what a '_Pre' asks of callers

    BoundsState st{};
    Vec<Known> known{Known{Known::Num}}; // 0 is the number 0
    UnorderedMap<u64, u32> known_ids;
    Vec<Cell> places{Cell{}};
    UnorderedMap<const Var*, u32> roots;
    UnorderedMap<const Expr*, u32> expr_ids;
    UnorderedMap<const Expr*, u32> visits; // in this walk: one node may stand for two evaluations
    UnorderedMap<i64, BoundsState> labels;
    Vec<BoundsState*> breaks, continues;
    struct Choice {
        const BoundsState* in;
        Lin on;
    };
    Vec<Choice> switches;
    bool changed = false, settled = false;
    int pass = 0, quiet = 0, nested = 0;
    UnorderedSet<u64> told;

    UnorderedMap<const Var*, u8> var_kinds; // Ptr::Kind of a local that says nothing itself
    UnorderedSet<const Var*> one_element;   // given a pointer to one element, and nothing after
    UnorderedSet<const Var*> escapes, assigned, written;
    UnorderedSet<const Var*> decays; // an array of it is used as a pointer, which reaches no other part of it
    bool reached(const Var* v) const { return escapes.contains(v) || decays.contains(v); }
    UnorderedSet<const Var*> newly, stale; // given null or new memory; given anything else
    UnorderedMap<const Expr*, bool> impure_memo;

    // ---- Errors

    bool fresh(SrcLoc loc) { return settled && told.insert(u64{loc.line} << 32 | loc.col).second; }
    // A rule about how pointers are declared and converted holds on every line, reached or not, and in '__unsafe' code
    // too: those words change what a pointer is, not what is allowed.
    void flat(SrcLoc loc, SafeC code, const char* msg) {
        if (fresh(loc)) strict_error(loc, code, msg);
    }
    // What '__unsafe' is there to allow.
    template <class T, class... Ts>
    void made_up(SrcLoc loc, SafeC code, FmtFor<T, Ts...> fmt, const T& a, const Ts&... as) {
        if (!quiet && fresh(loc)) strict_error(loc, code, fmt, a, as...);
    }
    template <class T, class... Ts>
    void flat(SrcLoc loc, SafeC code, FmtFor<T, Ts...> fmt, const T& a, const Ts&... as) {
        if (fresh(loc)) strict_error(loc, code, fmt, a, as...);
    }
    template <class T, class... Ts>
    void unproven(SrcLoc loc, SafeC code, FmtFor<T, Ts...> fmt, const T& a, const Ts&... as) {
        if (st.live && !quiet && fresh(loc)) strict_error(loc, code, fmt, a, as...);
    }

    static String of_name(u32 sym) { return String(interner().name(sym)); }
    String text(const Expr* e, int depth = 0) const {
        e = bare(e);
        if (depth > 6) return "...";
        auto side = [&](const Expr* x) {
            const ExprKind k = bare(x)->kind;
            const bool sum = k == ExprKind::Add || k == ExprKind::Sub, group = sum || k == ExprKind::BitAnd || k == ExprKind::LogOr;
            const String s = text(x, depth + 1);
            const bool alone = e->kind == ExprKind::LogAnd || e->kind == ExprKind::LogOr ? k != ExprKind::LogOr : (sum && x == e->a && e->kind == ExprKind::Add);
            return group && !alone && !bare(x)->ty->is_ptr() ? "(" + s + ")" : s;
        };
        auto two = [&](const char* op) { return side(e->a) + op + side(e->b); };
        switch (e->kind) {
            case ExprKind::Var: return e->var->name && !e->var->is_temp ? of_name(e->var->name) : String("...");
            case ExprKind::Int: return std::to_string(e->ival);
            case ExprKind::Str: return "\"...\"";
            case ExprKind::Member: {
                String name = "...";
                if (e->a->ty->sd)
                    for (const Field& x : e->a->ty->sd->fields)
                        if (field_key(x) == field_key(e) && x.name) { name = of_name(x.name); break; }
                if (e->a->kind == ExprKind::Deref && !index_of(e->a)) {
                    const bool by_value = e->a->a->ty->kind == TypeKind::Ref;
                    return text(e->a->a, depth + 1) + (by_value ? "." : "->") + name;
                }
                return text(e->a, depth + 1) + "." + name;
            }
            case ExprKind::Deref:
                if (index_of(e)) return text(e->a, depth);
                return "*" + text(e->a, depth + 1);
            case ExprKind::AddrOf:
                return e->a->ty->kind == TypeKind::Array || e->a->kind == ExprKind::Str ? text(e->a, depth + 1) : "&" + text(e->a, depth + 1);
            case ExprKind::Add:
                if (e->ty->is_ptr() && e->a->ty->is_ptr()) {
                    const Expr* by = bare(e->b);
                    const i64 size = max<i64>(e->ty->base->size, 1);
                    String i = by->kind == ExprKind::Mul && by->b->kind == ExprKind::Int ? text(by->a, depth + 1)
                        : by->kind == ExprKind::Int ? std::to_string(by->ival / size) : text(by, depth + 1);
                    return text(e->a, depth + 1) + "[" + i + "]";
                }
                return two(" + ");
            case ExprKind::Sub: return two(" - ");
            case ExprKind::Mul: return two(" * ");
            case ExprKind::Div: return two(" / ");
            case ExprKind::Rem: return two(" % ");
            case ExprKind::BitAnd: return two(" & ");
            case ExprKind::Lt: return two(" < ");
            case ExprKind::Le: return two(" <= ");
            case ExprKind::Gt: return two(" > ");
            case ExprKind::Ge: return two(" >= ");
            case ExprKind::Eq: return two(" == ");
            case ExprKind::Ne: return two(" != ");
            case ExprKind::LogAnd: return two(" && ");
            case ExprKind::LogOr: return two(" || ");
            case ExprKind::PreInc: return (e->ival < 0 ? "--" : "++") + text(e->a, depth + 1);
            case ExprKind::PostInc: return text(e->a, depth + 1) + (e->ival < 0 ? "--" : "++");
            case ExprKind::Call: return e->fn && !e->fn->dispatcher ? of_name(e->fn->name) + "(...)" : "(...)";
            case ExprKind::Comma: return text(e->b, depth + 1);
            default: return "...";
        }
    }
    static const Expr* index_of(const Expr* deref) {
        const Expr* a = deref->a;
        return a->kind == ExprKind::Add && a->ty->is_ptr() ? a : nullptr;
    }


    // ---- Names for what is known

    u32 id(Known::Kind kind, u32 a, u32 b = 0, const Type* ty = nullptr, u8 bits = 0) {
        const u64 key = u64(kind) << 60 | u64{a} << 30 | b;
        auto [it, fresh] = known_ids.try_emplace(key, u32(known.size()));
        if (!fresh) return it->second;
        Known k{kind, a, b};
        k.ty = ty;
        if (kind == Known::Len) k.lo = 0, k.ty = Types::ulong_type;
        if (ty) range(ty, bits, k.lo, k.hi);
        known.push_back(std::move(k));
        if (kind >= Known::Sum) known[a].uses.push_back(it->second), known[b].uses.push_back(it->second);
        return it->second;
    }
    static void range(const Type* t, u8 bits, i64& lo, i64& hi) {
        if (t->kind == TypeKind::Bool) return void((lo = 0, hi = 1));
        const u32 n = bits ? bits : t->size * 8;
        const bool uns = bits ? t->bit_unsigned() : t->is_unsigned();
        if (uns) lo = 0;
        if (n < 61) hi = uns ? (i64{1} << n) - 1 : (i64{1} << (n - 1)) - 1;
        if (n < 61 && !uns) lo = -(i64{1} << (n - 1));
    }
    u32 num(u32 place) {
        const Cell& x = places[place];
        return id(Known::Num, place, 0, x.ty);
    }
    static u8 bits_of(const Cell& x) {
        for (const Field& fd : x.sd->fields)
            if (field_key(fd) == x.off) return fd.bit_width;
        return 0;
    }
    u32 slot(Known::Kind kind, const Expr* e, u32 which, const Type* ty = nullptr) {
        const u32 n = expr_ids.try_emplace(e, u32(expr_ids.size())).first->second;
        return id(kind, n, visits[e] * 8 + which, ty);
    }

    static bool past(i64 a, i64 b, i64& r) { return __builtin_add_overflow(a, b, &r) || r > big || r < -big; }
    static bool past_times(i64 a, i64 b, i64& r) { return __builtin_mul_overflow(a, b, &r) || r > big || r < -big; }

    // What is known, and nothing more: a type's own limits hold only once they were said ('ranged').
    // This whole part is Safe C's prover, step for step: a stronger one would accept what it refuses.
    i64 lo(u32 v) const { return lo(st, v); }
    i64 hi(u32 v) const { return hi(st, v); }
    static const Limit* limit(const BoundsState& s, u32 v) {
        auto it = std::ranges::lower_bound(s.limits, v, {}, &Limit::v);
        return it != s.limits.end() && it->v == v ? &*it : nullptr;
    }
    static i64 lo(const BoundsState& s, u32 v) {
        const Limit* x = v ? limit(s, v) : nullptr;
        return !v ? 0 : x ? x->lo : -none;
    }
    static i64 hi(const BoundsState& s, u32 v) {
        const Limit* x = v ? limit(s, v) : nullptr;
        return !v ? 0 : x ? x->hi : none;
    }
    Limit& limit_of(u32 v) {
        auto it = std::ranges::lower_bound(st.limits, v, {}, &Limit::v);
        if (it == st.limits.end() || it->v != v) it = st.limits.insert(it, Limit{v});
        return *it;
    }

    // ---- Facts

    static Vec<Fact>::const_iterator find_fact(const BoundsState& s, u32 x, u32 y) {
        return std::lower_bound(s.facts.begin(), s.facts.end(), Fact{x, y, 0},
                                [](const Fact& a, const Fact& b) { return a.x != b.x ? a.x < b.x : a.y < b.y; });
    }
    static i64 stored(const BoundsState& s, u32 x, u32 y) {
        auto it = find_fact(s, x, y);
        return it != s.facts.end() && it->x == x && it->y == y ? it->c : none;
    }
    static i64 implied(i64 h, i64 l) {
        i64 r;
        return h == none || l == -none || past(h, -l, r) ? none : r;
    }
    // The least c for which x - y <= c is known, or none.
    static i64 apart(const BoundsState& s, u32 x, u32 y) {
        if (x == y) return 0;
        const i64 c = implied(hi(s, x), lo(s, y));
        return x && y ? min(c, stored(s, x, y)) : c;
    }
    void put(u32 x, u32 y, i64 c) {
        auto it = st.facts.begin() + (find_fact(st, x, y) - st.facts.cbegin());
        if (it != st.facts.end() && it->x == x && it->y == y) it->c = min(it->c, c);
        else st.facts.insert(it, {x, y, c});
    }
    // x - y <= c, and all that follows from it. A variable 0 is the number 0.
    void pair(u32 x, u32 y, i64 c) {
        if (!st.live || c > big || c < -big) return;
        if (x == y) return void(st.live = c >= 0);
        if (apart(st, x, y) <= c) return;
        Vec<Pair<u32, i64>> before{{x, 0}}, after{{y, 0}};
        if (x && lo(x) != -none) before.push_back({0, -lo(x)});
        if (y && hi(y) != none) after.push_back({0, hi(y)});
        for (const Fact& z : st.facts) {
            if (x && z.y == x) before.push_back({z.x, z.c});
            if (y && z.x == y) after.push_back({z.y, z.c});
        }
        Vec<Fact> fresh;
        for (auto [a, ka] : before)
            for (auto [b, kb] : after) {
                i64 t, r;
                if (past(ka, c, t) || past(t, kb, r)) continue;
                if (a == b) {
                    if (r < 0) return void(st.live = false);
                } else if (!b) {
                    i64& h = limit_of(a).hi;
                    h = min(h, r);
                } else if (!a) {
                    i64& l = limit_of(b).lo;
                    l = max(l, -r);
                } else {
                    fresh.push_back({a, b, r});
                }
            }
        for (const Fact& z : fresh)
            if (z.c < apart(st, z.x, z.y)) put(z.x, z.y, z.c);
    }
    void upper(u32 v, i64 h) { pair(v, 0, h); }
    void lower(u32 v, i64 l) { pair(0, v, -l); }
    // The value is one its type can hold.
    u32 ranged(u32 v) {
        const i64 l = known[v].lo, h = known[v].hi;
        if (l != -none) lower(v, l);
        if (h != none) upper(v, h);
        return v;
    }

    void drop_var(u32 v) {
        if (const Limit* x = limit(st, v)) st.limits.erase(st.limits.begin() + (x - st.limits.data()));
        erase_if(st.facts, [&](const Fact& x) { return x.x == v || x.y == v; });
        erase_if(st.nonzero, [&](u32 x) { return x == v; });
        erase_if(st.zeros, [&](const Zero& z) { return z.pos == v || z.cond == v; });
    }
    void drop_all(u32 v) {
        drop_var(v);
        const Vec<u32> uses = known[v].uses;
        for (u32 d : uses) drop_all(d);
    }
    // v gets a value nothing is known of. A sum it is part of holds on for a variable that equals v.
    void kill(u32 v) {
        const Known::Kind kind = known[v].kind;
        if (st.live && kind == Known::Num && !known[v].uses.empty()) {
            u32 e = 0;
            any_from(v, false, [&](u32 w, i64 c) { return w && !c && apart(st, w, v) == 0 && !depends(w, v) && (e = w); });
            const Vec<u32> uses = known[v].uses;
            for (u32 d : uses) {
                const Known k = known[d];
                if (!e || k.a == k.b) continue;
                const u32 other = k.a == v ? make(k.kind, e, k.b) : make(k.kind, k.a, e);
                known[other].kept |= k.kept;
                pair(other, d, 0), pair(d, other, 0);
            }
        }
        drop_all(v);
    }
    bool depends(u32 v, u32 on) const { return v == on || (known[v].kind >= Known::Sum && (depends(known[v].a, on) || depends(known[v].b, on))); }
    bool deep(u32 v, int depth = 0) const { return known[v].kind >= Known::Sum && (depth > 2 || deep(known[v].a, depth + 1) || deep(known[v].b, depth + 1)); }
    // v += c
    void shift(u32 v, i64 c) {
        if (!c) return;
        auto move = [&](i64& x, i64 by) {
            if (x != none && x != -none && past(x, by, x)) x = by > 0 ? none : -none;
        };
        if (limit(st, v)) {
            Limit& x = limit_of(v);
            move(x.lo, c), move(x.hi, c);
            if (x.lo == none) x.lo = -none;
            if (x.hi == -none) x.hi = none;
            if (x.lo == -none && x.hi == none) st.limits.erase(st.limits.begin() + (&x - st.limits.data()));
        }
        for (Fact& z : st.facts) {
            if (z.x == v) move(z.c, c);
            else if (z.y == v) move(z.c, -c);
            if (z.c == -none) z.c = none;
        }
        erase_if(st.facts, [](const Fact& z) { return z.c == none; });
        const Vec<u32> uses = known[v].uses;
        for (u32 d : uses) {
            const Known& k = known[d];
            if (k.kind == Known::Diff && k.a == k.b) continue;
            shift(d, k.kind == Known::Diff && k.b == v ? -c : c);
        }
        erase_if(st.nonzero, [&](u32 x) { return x == v; });
        erase_if(st.zeros, [&](const Zero& z) { return z.pos == v || z.cond == v; });
    }

    u32 made(Known::Kind kind, u32 a, u32 b) const {
        if (kind == Known::Sum && a > b) swap(a, b);
        auto it = known_ids.find(u64(kind) << 60 | u64{a} << 30 | b);
        return it == known_ids.end() ? 0 : it->second;
    }
    u32 make(Known::Kind kind, u32 a, u32 b) {
        const u32 v = kind == Known::Sum ? id(kind, min(a, b), max(a, b)) : id(kind, a, b);
        return known[v].kept |= keeping, v;
    }
    // One made for a check elsewhere is not there for this one.
    bool usable(u32 sum) const { return (spot && spot->pure) || known[sum].kept; }

    // Values are 'k*v + c' with k > 0. A sum or difference of two variables is a variable of its own.
    static bool term(const Lin& l) { return l.ok && (!l.n || (l.n == 1 && l.t[0].k > 0)); }
    Lin add(const Lin& a, const Lin& b) {
        if (!term(a) || !term(b)) return unknown();
        if (!a.n || !b.n) return plus(a, b);
        i64 c;
        if (a.t[0].k != b.t[0].k || a.t[0].v == b.t[0].v || past(a.c, b.c, c)) return unknown();
        return plus(lin_var(make(Known::Sum, a.t[0].v, b.t[0].v), a.t[0].k), c);
    }
    Lin sub(const Lin& a, const Lin& b) {
        if (!term(a) || !term(b)) return unknown();
        if (!b.n) return minus(a, b);
        i64 c;
        if (!a.n || a.t[0].k != b.t[0].k || past(a.c, -b.c, c)) return unknown();
        if (a.t[0].v == b.t[0].v) return lin(c);
        return plus(lin_var(make(Known::Diff, a.t[0].v, b.t[0].v), a.t[0].k), c);
    }
    static Lin scaled(const Lin& a, i64 k) { return !term(a) || k <= 0 ? unknown() : times(a, k); }

    // l += k*v, with a sum or difference taken apart if 'open'.
    bool grow(Lin& l, u32 v, i64 k, bool open, int depth = 0) const {
        if (open && depth < 4 && known[v].kind >= Known::Sum)
            return grow(l, known[v].a, k, open, depth + 1) && grow(l, known[v].b, known[v].kind == Known::Sum ? k : -k, open, depth + 1);
        l = plus(l, lin_var(v), k);
        return l.ok;
    }
    static i64 factor(const Lin& l, u32 v) {
        for (u32 i = 0; i < l.n; ++i)
            if (l.t[i].v == v) return l.t[i].k;
        return 0;
    }
    // The most k*v can be, by v's own limits.
    i64 most(u32 v, i64 k) const {
        const i64 b = k > 0 ? hi(v) : lo(v);
        i64 r;
        return b == none || b == -none || past_times(b, k, r) ? none : r;
    }

    // Learns l <= 0.
    void learn(const Lin& l) {
        if (!l.ok || !st.live) return;
        if (!l.n) return void(st.live = l.c <= 0);
        auto [x, a] = l.t[0];
        if (l.n == 1) return a > 0 ? pair(x, 0, floor_div(-l.c, a)) : pair(0, x, floor_div(-l.c, -a));
        if (l.n != 2) return;
        auto [y, b] = l.t[1];
        if (a == -b) return a > 0 ? pair(x, y, floor_div(-l.c, a)) : pair(y, x, floor_div(-l.c, b));
        if (a == b) return learn(plus(lin_var(make(Known::Sum, x, y), a), l.c));
        for (int side = 0; side < 2; ++side) {
            const auto [v, k] = l.t[side];
            const auto [w, kw] = l.t[1 - side];
            const i64 m = most(w, -kw);
            i64 r;
            if (m != none && !past(-l.c, m, r)) k > 0 ? pair(v, 0, floor_div(r, k)) : pair(0, v, floor_div(r, -k));
        }
        if ((a > 0) == (b > 0)) return;
        if (a < 0) swap(x, y), swap(a, b);
        const i64 mg = -b, low = min(a, mg), rest = a > mg ? most(x, -(a - low)) : most(y, mg - low);
        i64 r;
        if (rest != none && !past(-l.c, rest, r)) pair(x, y, floor_div(r, low));
    }
    void learn_equal(const Lin& a, const Lin& b) { learn(minus(a, b)), learn(minus(b, a)); }

    template <class F>
    bool any_fact(u32 x, bool turned, F&& fn) const {
        return any_of(st.facts, [&](const Fact& z) { return (turned ? z.y : z.x) == x && fn(turned ? z.x : z.y, apart(st, z.x, z.y)); });
    }
    // Calls fn(y, c) for each x - y <= c known (or, turned, y - x <= c), 0 first, until it returns true.
    template <class F>
    bool any_from(u32 x, bool turned, F&& fn) const {
        const i64 own = turned ? lo(x) : hi(x);
        const bool bound = own != none && own != -none;
        if (x && bound && fn(0u, turned ? -own : own)) return true;
        Vec<Pair<u32, i64>> on;
        for (const Fact& z : st.facts)
            if ((turned ? z.y : z.x) == x) on.push_back({turned ? z.x : z.y, apart(st, z.x, z.y)});
        for (auto [y, c] : on)
            if (fn(y, c)) return true;
        if (!bound) return false;
        return any_of(st.limits, [&](const Limit& y) {
            if (y.v == x || any_of(on, [&](const auto& q) { return q.first == y.v; })) return false;
            const i64 c = turned ? implied(y.hi, own) : implied(own, y.lo);
            return c != none && fn(y.v, c);
        });
    }

    // Is l <= 0 on every path here?
    bool proves(const Lin& l) {
        if (!l.ok) return false;
        if (!st.live) return true;
        if (proves_terms(l)) return true;
        Lin open = lin(l.c);
        for (u32 i = 0; i < l.n; ++i)
            if (!grow(open, l.t[i].v, l.t[i].k, true)) return false;
        return proves_terms(open);
    }
    bool below(const Lin& a, const Lin& b) { return proves(minus(a, b)); } // a <= b
    // Each term by a limit of its variable, or with a term of the other sign by what is known of their difference.
    bool proves_pairs(const Lin& l, int swapped = 0) const {
        if (!l.n) return l.c <= 0;
        if (l.n > 5) return false;
        if (swapped < 2)
            for (u32 i = 0; i < l.n; ++i) {
                const auto [v, kv] = l.t[i];
                // Only by what is said of the two: their limits alone would try every sum there is.
                if (any_fact(v, kv < 0, [&](u32 w, i64 c) {
                        if (!w || known[w].kind < Known::Sum || factor(l, w) || depends(w, v)) return false;
                        i64 kc;
                        Lin r = l;
                        if (past_times(c, kv > 0 ? kv : -kv, kc) || past(r.c, kc, r.c) || !grow(r, v, -kv, false) || !grow(r, w, kv, true)) return false;
                        return proves_pairs(r, swapped + 1);
                    }))
                    return true;
            }
        const auto [x, a] = l.t[0];
        if (const i64 m = most(x, a); m != none) {
            Lin r = l;
            if (!past(r.c, m, r.c) && grow(r, x, -a, false) && proves_pairs(r, swapped)) return true;
        }
        for (u32 j = 1; j < l.n; ++j) {
            const auto [y, b] = l.t[j];
            if ((a > 0) == (b > 0)) continue;
            const i64 k = min(a > 0 ? a : -a, b > 0 ? b : -b), d = a > 0 ? apart(st, x, y) : apart(st, y, x);
            i64 kd;
            Lin r = l;
            if (d == none || past_times(d, k, kd) || past(r.c, kd, r.c) || !grow(r, x, a > 0 ? -k : k, false) || !grow(r, y, b > 0 ? -k : k, false)) continue;
            if (proves_pairs(r, swapped)) return true;
        }
        return false;
    }
    bool proves_terms(const Lin& l, int depth = 0) const {
        if (!l.ok) return false;
        if (!l.n) return l.c <= 0;
        // A sum or difference that is there for two of the terms.
        auto as_one = [&](u32 d, i64& k) {
            const Known& q = known[d];
            k = factor(l, q.a);
            return q.a != q.b && k && factor(l, q.b) == (q.kind == Known::Sum ? k : -k);
        };
        if (l.n == 2)
            for (u32 d : known[l.t[0].v].uses) {
                i64 k, r;
                if (usable(d) && as_one(d, k) && most(d, k) != none && !past(most(d, k), l.c, r) && r <= 0) return true;
            }
        if (proves_pairs(l)) return true;
        if (depth > 1) return false;
        for (u32 i = 0; !depth && i < l.n; ++i) {
            const auto [v, kv] = l.t[i];
            if (any_from(v, false, [&](u32 w, i64 c) {
                    if (c || !w || known[w].kind < Known::Sum || apart(st, w, v) != 0 || depends(w, v)) return false;
                    Lin r = l;
                    return grow(r, v, -kv, false) && grow(r, w, kv, true) && proves_terms(r, depth + 1);
                }))
                return true;
        }
        if (l.n < 3) return false;
        for (u32 i = 0; i < l.n; ++i)
            for (u32 d : known[l.t[i].v].uses) {
                i64 k;
                if (!usable(d) || !as_one(d, k)) continue;
                Lin r = l;
                if (grow(r, known[d].a, -k, false) && grow(r, known[d].b, -factor(l, known[d].b), false) && grow(r, d, k, false) && proves_terms(r, depth + 1)) return true;
            }
        return false;
    }
    static bool contains_term(const Lin& l, u32 v) { return factor(l, v) != 0; }

    // ---- States

    BoundsState joined(const BoundsState& a, const BoundsState& b) const {
        if (!a.live) return b;
        if (!b.live) return a;
        BoundsState r;

        // Two limits that changed in opposite directions can say less of the difference than both sides did.
        Vec<u32> up_a, up_b, down_a, down_b;
        for (usize i = 0, j = 0; i < a.limits.size() && j < b.limits.size();) {
            const Limit &x = a.limits[i], &y = b.limits[j];
            if (x.v != y.v) {
                x.v < y.v ? ++i : ++j;
                continue;
            }
            ++i, ++j;
            const Limit both{x.v, min(x.lo, y.lo), max(x.hi, y.hi)};
            if (x.hi != none && y.hi != none && x.hi != y.hi) (x.hi > y.hi ? up_a : up_b).push_back(x.v);
            if (x.lo != -none && y.lo != -none && x.lo != y.lo) (x.lo < y.lo ? down_a : down_b).push_back(x.v);
            if (both.lo != -none || both.hi != none) r.limits.push_back(both);
        }
        auto keep = [&](u32 x, u32 y) {
            const i64 p = apart(a, x, y), q = apart(b, x, y);
            if (p != none && q != none && max(p, q) < implied(hi(r, x), lo(r, y))) r.facts.push_back({x, y, max(p, q)});
        };
        for (const Fact& x : a.facts) keep(x.x, x.y);
        for (const Fact& x : b.facts) keep(x.x, x.y);
        for (const auto& [xs, ys] : {Pair{&up_a, &down_b}, Pair{&up_b, &down_a}})
            for (u32 x : *xs)
                for (u32 y : *ys)
                    if (x != y) keep(x, y);
        auto less = [](const Fact& x, const Fact& y) { return x.x != y.x ? x.x < y.x : x.y < y.y; };
        std::sort(r.facts.begin(), r.facts.end(), less);
        r.facts.erase(std::unique(r.facts.begin(), r.facts.end()), r.facts.end());
        for (u32 v : a.nonzero)
            if (contains(b.nonzero, v)) r.nonzero.push_back(v);
        for (const Zero& z : a.zeros)
            if (contains(b.zeros, z)) r.zeros.push_back(z);
        for (const PtrInfo& x : b.ptrs)
            if (x.unit != PtrInfo::Elements && find(a.ptrs, x.at, &PtrInfo::at) == a.ptrs.end()) r.ptrs.push_back({x.at}), r.ptrs.back().unit = PtrInfo::Neither;
        for (const PtrInfo& x : a.ptrs) {
            auto y = find(b.ptrs, x.at, &PtrInfo::at);
            if (y == b.ptrs.end()) {
                if (x.unit != PtrInfo::Elements) r.ptrs.push_back({x.at}), r.ptrs.back().unit = PtrInfo::Neither;
                continue;
            }
            PtrInfo m = x;
            if (m.unit != y->unit) m.unit = PtrInfo::Neither;
            if (m.obj != y->obj) m.obj = 0;
            if (m.base != y->base) m.base = 0;
            if (m.local != y->local) m.local = 0;
            if (m.mem != y->mem || m.from != y->from) m.mem = Mem::Any, m.from = 0;
            r.ptrs.push_back(m);
        }
        std::ranges::sort(r.ptrs, {}, &PtrInfo::at);
        return r;
    }
    void join(BoundsState& a, const BoundsState& b) const { a = joined(a, b); }
    // The state at a loop head after one more round: only what was known before and still is.
    BoundsState widened(const BoundsState& old, const BoundsState& in) const {
        BoundsState r = joined(old, in);
        if (!old.live || !in.live) return r;
        for (Limit& x : r.limits) {
            const Limit* was = limit(old, x.v);
            if (!was || x.lo < was->lo) x.lo = -none;
            if (!was || x.hi > was->hi) x.hi = none;
        }
        erase_if(r.limits, [](const Limit& x) { return x.lo == -none && x.hi == none; });
        erase_if(r.facts, [&](const Fact& x) { return x.c > apart(old, x.x, x.y); });
        return r;
    }
    static bool same_state(const BoundsState& a, const BoundsState& b) {
        if (a.live != b.live || a.nonzero != b.nonzero || a.zeros != b.zeros || a.ptrs != b.ptrs) return false;
        if (a.limits != b.limits) return false;
        auto same_facts = [&](const Vec<Fact>& fs) { return none_of(fs, [&](const Fact& x) { return apart(a, x.x, x.y) != apart(b, x.x, x.y); }); };
        return same_facts(a.facts) && same_facts(b.facts);
    }
    static BoundsState dead() {
        BoundsState s;
        s.live = false;
        return s;
    }

    // ---- Places

    u32 root(const Var* v) {
        auto [it, fresh] = roots.try_emplace(v, u32(places.size()));
        if (fresh) {
            const StrictDecl* d = p.strict_ann(v);
            Cell x;
            x.var = v, x.type = d ? &d->type : nullptr, x.ty = v->ty->kind == TypeKind::Ref ? v->ty->base : v->ty;
            x.followed = !v->global && !v->tls && !(v->cv & Var::obj_vol) && !v->ty->vol && !v->ty->atomic && (!escapes.contains(v) || (v->is_temp && is_wide(v->ty)));
            if (!x.type && f->params.size() > 1 && f->params[1] == v && f->name == interner().intern("main")) x.type = strings();
            places.push_back(std::move(x));
        }
        return it->second;
    }
    // The type of main's argv: a counted array of strings.
    const StrictType* argv_type = nullptr;
    const StrictType* strings() {
        if (argv_type) return argv_type;
        auto* n = arena().make<StrictNote>();
        n->kind = Ann::NullTerminated;
        auto* t = arena().make<StrictType>();
        t->levels.resize(2);
        t->levels[1].add(n);
        return argv_type = t;
    }
    u32 child(u32 up, Cell::Kind kind, u64 off, const StructDef* sd, const Type* ty) {
        if (!up) return 0;
        for (u32 k : places[up].kids)
            // Members of a union have one offset, and only one of them may be a pointer.
            if (places[k].kind == kind && places[k].off == off && (places[k].followed || places[k].ty == ty)) return k;
        const Cell& u = places[up];
        Cell x;
        x.up = up, x.kind = kind, x.off = off, x.sd = sd, x.ty = ty, x.through = u.through || kind == Cell::Deref;
        // What is known of a value goes as far as Safe C's: a local, its fields, and what a local pointer points to.
        x.followed = u.followed && !(kind == Cell::Deref && u.kind != Cell::Root) && !ty->vol && !ty->atomic;
        if (kind == Cell::Deref) {
            x.type = u.type, x.level = u.level + 1;
            x.followed = x.followed && !(((u.ty->pcv | ty->cv) & Type::cv_volatile));
        } else {
            for (const Field& fd : sd->fields)
                if (field_key(fd) == off && fd.name) {
                    if (const StrictDecl* d = p.strict_ann(sd, fd)) x.type = &d->type;
                    if (fd.in_union || fd.is_volatile) x.followed = false;
                    break;
                }
            if (sd->is_union) x.followed = false;
        }
        const u32 id = u32(places.size());
        places.push_back(std::move(x));
        places[up].kids.push_back(id);
        return id;
    }
    u32 pointee(u32 ptr) {
        const Type* t = places[ptr].ty;
        return ptr && t->is_ptr() ? child(ptr, Cell::Deref, 0, nullptr, t->base) : 0;
    }
    bool followed(u32 at) const { return at && places[at].followed; }
    bool under(u32 q, u32 top) const {
        for (; q; q = places[q].up)
            if (q == top) return true;
        return false;
    }
    const Var* var_of(u32 q) const {
        for (; q && places[q].kind != Cell::Root; q = places[q].up) {}
        return q ? places[q].var : nullptr;
    }
    u32 field_named(u32 parent, u32 sym) {
        const Type* t = parent ? places[parent].ty : nullptr;
        if (!t || !t->sd) return 0;
        for (const Field& fd : t->sd->fields)
            if (fd.name == sym) return child(parent, Cell::Field, field_key(fd), t->sd, fd.ty);
        return 0;
    }

    PtrInfo& info(u32 at) {
        auto i = find(st.ptrs, at, &PtrInfo::at);
        if (i == st.ptrs.end()) i = st.ptrs.insert(std::ranges::upper_bound(st.ptrs, at, {}, &PtrInfo::at), PtrInfo{at});
        return *i;
    }
    // The pointer at 'at' is another one now: what was reached through it, or named after it, is gone.
    void forget_pointer(u32 at) {
        forget_inside(at, true);
        for (PtrInfo& x : st.ptrs) {
            if (x.obj && under(x.obj, at)) x.obj = 0;
            if (x.base == at) x.base = 0;
        }
        erase_if(st.zeros, [&](const Zero& z) { return z.base == at; });
        erase_if(st.ptrs, [&](const PtrInfo& x) { return x.at == at; });
        if (u32 v = made(Known::Off, at, 0)) kill(v);
        if (u32 v = made(Known::Cnt, at, 0)) kill(v);
        if (u32 v = made(Known::Len, at, 0)) kill(v);
    }
    void forget_inside(u32 top, bool below_only = false) {
        if (!below_only) {
            if (u32 v = made(Known::Num, top, 0)) kill(v);
            if (places[top].ty && places[top].ty->is_ptr()) forget_pointer(top);
        }
        const Vec<u32> kids = places[top].kids;
        for (u32 k : kids) forget_inside(k);
    }

    // Who wrote to memory: a store through a pointer, or a call.
    struct Writer {
        const Ptr* through = nullptr;
        const StructDef* sd = nullptr;
        u64 field = 0;
        const Var* only = nullptr; // the local it stores to
        u32 except = 0;
        bool pointer = false; // stores a pointer
        bool no_text = false; // it points to a struct with a pointer in it, which no array of bytes is ever cast to
    };
    bool may_hit(const Writer& w, u32 q) const {
        const Var* v = var_of(q);
        const Cell& x = places[q];
        if (w.only && !x.through && v != w.only) return false;
        if (!v || v->global) return true;
        const bool fresh_memory = w.through && w.through->mem == Mem::Alloc;
        if (!x.through) {
            if (!reached(v)) return false;
            if (fresh_memory) return false;
        } else if (fresh_memory) {
            u32 r = q;
            while (places[r].kind != Cell::Root) r = places[r].up;
            auto i = find(st.ptrs, r, &PtrInfo::at);
            const Mem m = i == st.ptrs.end() ? Mem::Any : i->mem;
            if (m == Mem::Param || (m == Mem::Alloc && i->from != w.through->from)) return false;
        }
        if (w.sd && x.kind == Cell::Field) return x.sd == w.sd && x.off == w.field;
        return true;
    }
    void wrote(const Writer& w) {
        for (u32 q = 1; q < places.size(); ++q) {
            const Type* t = places[q].ty;
            if (q == w.except || !t) continue;
            if (t->is_ptr()) {
                // The characters it points to.
                if (u32 v = made(Known::Len, q, 0)) kill(v);
                if (!w.pointer && contents_hit(w, q)) {
                    erase_if(st.zeros, [&](const Zero& z) { return z.base == q; });
                }
                if ((w.pointer || !w.sd) && may_hit(w, q) && (places[q].through || !w.through || w.pointer)) forget_pointer(q);
            } else if (t->kind == TypeKind::Array) {
                if (!w.pointer && contents_hit(w, q)) erase_if(st.zeros, [&](const Zero& z) { return z.base == q; });
            }
        }
        const Mem mem = w.through ? w.through->mem : Mem::Any;
        clobber(w.pointer, mem, w.except);
    }
    // A store, or a call, may change any number that is not a local's own: Safe C does not ask which field or
    // struct was written. Not, though, another field of the object a store names.
    void clobber(bool pointer, Mem mem, u32 except) {
        const bool by_name = except && !pointer && places[except].kind == Cell::Field && places[except].ty->is_integer();
        for (u32 q = 1; q < places.size(); ++q) {
            const Cell& x = places[q];
            const u32 v = x.ty && x.ty->is_integer() ? made(Known::Num, q, 0) : 0;
            if (!v || q == except) continue;
            const Var* r = var_of(q);
            if (!quiet) {
                if (r && !r->global && !x.through && (!by_name || x.kind == Cell::Root)) {
                    if (escapes.contains(r)) kill(v);
                    continue;
                }
                if (pointer && x.kind != Cell::Deref) continue;
                if (except && x.kind == Cell::Field && r == var_of(except)) continue;
                if (mem == Mem::Alloc && r && is_param(r) && !written.contains(r)) continue;
            } else if (x.kind == Cell::Root) {
                continue;
            }
            kill(v);
        }
    }
    bool contents_hit(const Writer& w, u32 q) const {
        if (w.no_text) return false;
        const Var* v = var_of(q);
        const Cell& x = places[q];
        if (x.ty->kind == TypeKind::Array && !x.through && v && !v->global) return reached(v) && !(w.through && w.through->mem == Mem::Alloc);
        return !(w.through && w.through->mem == Mem::Alloc);
    }

    // ---- What declarations say

    static bool to_const(const Type* ptr) { return ptr->const_pointee || ((ptr->pcv | ptr->base->cv) & Type::cv_const); }
    static bool holds_text(const Type* ptr) { return ptr->base->kind == TypeKind::Char && !ptr->base->alt && to_const(ptr); }
    static i64 unit_of(const Type* ptr) { return ptr->base->kind == TypeKind::Void || ptr->base->kind == TypeKind::Func ? 1 : max<i64>(ptr->base->size, 1); }
    static bool opaque(const Type* t) { return t->kind == TypeKind::Struct && t->sd && !t->sd->complete; }

    static Said read(const StrictLevel& l, const Type* ptr) {
        Said s;
        for (const StrictNote* n : l.notes) switch (n->kind) {
            case Ann::CountedBy:
            case Ann::CountedByOrNull:
            case Ann::SizedBy:
            case Ann::SizedByOrNull:
                s.kind = Ptr::Wide, s.count = n->exprs.empty() ? nullptr : n->exprs[0], s.unknown = !s.count;
                s.or_null |= n->kind == Ann::CountedByOrNull || n->kind == Ann::SizedByOrNull;
                s.unit = n->kind == Ann::CountedBy || n->kind == Ann::CountedByOrNull ? unit_of(ptr) : 1;
                break;
            case Ann::Nullable: s.or_null = true; break;
            case Ann::EndedBy: s.kind = Ptr::Wide, s.unknown = true; break;
            case Ann::NullTerminated:
            case Ann::TerminatedBy: s.kind = Ptr::Terminated; break;
            case Ann::Single: s.kind = Ptr::Single, s.single_written = true; break;
            case Ann::Indexable:
            case Ann::BidiIndexable: s.kind = Ptr::Wide; break;
            case Ann::Unchecked: s.unchecked = true; s.kind = Ptr::Unsafe; break;
            case Ann::UnsafeIndexable: s.kind = Ptr::Unsafe; break;
            default: break;
        }
        s.unchecked &= !l.has(Ann::UnsafeIndexable);
        return s;
    }
    // local: the outermost level of a local variable, which keeps the bounds of what it is given.
    Said said(const StrictType* t, int level, const Type* ptr, const Var* local = nullptr) const {
        Said s;
        if (!ptr->is_ptr() || ptr->base->kind == TypeKind::Func) return s;
        if (t && level >= 0 && usize(level) < t->levels.size()) s = read(t->levels[usize(level)], ptr);
        s.type = t, s.level = level;
        if (s.kind != Ptr::None) return s;
        if (local) {
            auto it = var_kinds.find(local);
            s.kind = opaque(ptr->base) ? Ptr::Single : it == var_kinds.end() ? Ptr::Wide : Ptr::Kind(it->second);
            return s;
        }
        s.kind = holds_text(ptr) ? Ptr::Terminated : Ptr::Single;
        return s;
    }
    bool is_param(const Var* v) const { return contains(f->params, v); }
    Said said_place(u32 at) const {
        const Cell& x = places[at];
        if (x.kind == Cell::Root) {
            if (is_param(x.var)) {
                if (auto it = p.strict_.array_params.find(x.var);
                    it != p.strict_.array_params.end() && (!x.type || said(x.type, 0, x.ty).kind == Ptr::Single)) {
                    Said s;
                    s.kind = Ptr::Wide, s.count = it->second, s.unit = unit_of(x.ty);
                    return s;
                }
                if (x.var->ty->is_ptr() && f->name == interner().intern("main") && f->params.size() > 1 && f->params[1] == x.var) {
                    Said s;
                    s.kind = Ptr::Wide, s.count = p.var_ref(f->params[0], f->loc), s.unit = unit_of(x.ty);
                    return s;
                }
            } else if (!x.var->global) {
                return said(x.type, 0, x.ty, x.var);
            }
        }
        Said s = said(x.type, x.level, x.ty);
        return s;
    }

    // ---- The value of a length written in an annotation

    struct Scope {
        u32 parent = 0;                  // the struct whose fields it names
        const Vec<Lin>* args = nullptr;  // the arguments of the call it is about
        const StructDef* sd = nullptr;   // a braced list being read
        const Vec<Val>* entries = nullptr;
        bool plain = false;              // a '_Pre', read over whole numbers that never wrap
    };
    Lin length(const Expr* e, const Scope& in) {
        switch (e->kind) {
            case ExprKind::Int: {
                Lin l = lin(e->ival);
                l.written = true;
                return l;
            }
            case ExprKind::Cast: return length(e->a, in);
            // Worked out as the program would: a sum that may wrap has no known value.
            case ExprKind::Add:
            case ExprKind::Sub:
            case ExprKind::Mul: {
                const Lin a = length(e->a, in), b = length(e->b, in);
                if (in.plain) return e->kind == ExprKind::Add ? plus(a, b) : e->kind == ExprKind::Sub ? minus(a, b) : unknown();
                const Lin r = e->kind == ExprKind::Add ? add(a, b) : e->kind == ExprKind::Sub ? sub(a, b)
                    : constant(b) ? scaled(a, b.c) : constant(a) ? scaled(b, a.c) : unknown();
                return constant(r) || fits(r, e->ty) ? r : unknown();
            }
            case ExprKind::Var: {
                if (auto [sd, sym] = p.strict_field_of(e->var); sd) {
                    if (in.entries) {
                        for (usize i = 0; i < in.sd->fields.size(); ++i)
                            if (in.sd->fields[i].name == sym) return i < in.entries->size() ? (*in.entries)[i].n : lin(0);
                        return unknown();
                    }
                    const u32 at = field_named(in.parent, sym);
                    return followed(at) ? lin_var(ranged(num(at))) : unknown();
                }
                if (const int i = p.strict_param_index(e->var); i >= 0 && in.args) return usize(i) < in.args->size() ? (*in.args)[usize(i)] : unknown();
                const Var* v = e->var;
                if (const int i = p.strict_param_index(v); i >= 0 && !contains(f->params, v) && usize(i) + f->hidden < f->params.size())
                    v = f->params[usize(i) + f->hidden];
                if (v->is_const && v->const_init) return lin(v->const_value);
                const u32 at = root(v);
                return followed(at) && v->ty->is_integer() ? lin_var(ranged(num(at))) : unknown();
            }
            case ExprKind::Deref: {
                const Expr* x = bare(e->a);
                if (x->kind != ExprKind::Var || in.args) return unknown();
                const Var* v = x->var;
                if (const int i = p.strict_param_index(v); i >= 0 && !contains(f->params, v) && usize(i) + f->hidden < f->params.size())
                    v = f->params[usize(i) + f->hidden];
                const u32 at = pointee(root(v));
                return followed(at) && places[at].ty->is_integer() ? lin_var(ranged(num(at))) : unknown();
            }
            default: return unknown();
        }
    }

    // ---- Values

    static bool wide_int(const Type* t) { return t->size > 8 || !t->is_integer(); }
    Lin temp(const Expr* e) {
        const u32 n = expr_ids.try_emplace(e, u32(expr_ids.size())).first->second;
        const u32 v = id(Known::Tmp, n, visits[e] * 8, wide_int(e->ty) ? nullptr : e->ty);
        kill(v);
        return lin_var(v);
    }
    Lin any_value(const Expr* e) {
        const Lin l = temp(e);
        return ranged(l.t[0].v), l;
    }
    // The largest value of 'from' is one 'to' has too, and the same for the least.
    static bool top_fits(const Type* from, const Type* to) {
        if (!from || !from->is_integer() || from->kind == TypeKind::Bool) return false;
        return from->is_unsigned() && !to->is_unsigned() ? from->size < to->size : from->size <= to->size;
    }
    static bool bottom_fits(const Type* from, const Type* to) { return from && from->is_integer() && (from->is_unsigned() || from->size <= to->size); }
    // A value of type 'from' stays what it is as a 'to'.
    bool keeps(const Lin& l, const Type* from, const Type* to) {
        if (!l.ok || from->kind == TypeKind::Bool || to->kind == TypeKind::Bool || wide_int(from) || wide_int(to)) return false;
        if (from->is_unsigned() == to->is_unsigned()) return to->size >= from->size;
        return from->is_unsigned() ? to->size > from->size : to->size >= from->size && proves(times(l, -1));
    }
    // Whether the value, worked out without wrapping, is one the type can hold.
    bool fits(const Lin& l, const Type* t) {
        if (!term(l) || wide_int(t)) return false;
        i64 low = -none, high = none;
        range(t, 0, low, high);
        if (low != -none && !proves(plus(times(l, -1), low))) return false;
        if (high != none) {
            if (proves(plus(l, -high))) return true;
            // At most another variable whose type is no wider, through a sum or difference of the two.
            return l.n && any_of(Vec<u32>(known[l.t[0].v].uses), [&](u32 d) {
                return usable(d) && any_of(std::array{known[d].a, known[d].b}, [&](u32 y) { return y != l.t[0].v && y && top_fits(known[y].ty, t) && below(l, lin_var(y)); });
            });
        }
        if (!l.n) return true;
        const auto [v, k] = l.t[0];
        const bool uns = t->is_unsigned();
        i64 m;
        auto inside = [&](i64 end) { return end != none && end != -none && !past_times(end, k, m) && !past(m, l.c, m); };
        if (k != 1) return inside(hi(v)) && (uns || inside(lo(v)));
        if (!uns && lo(v) == -none && (l.c < 0 || !bottom_fits(known[v].ty, t))) return false;
        if (l.c <= 0 && top_fits(known[v].ty, t)) return true;
        if (hi(v) != none) return true;
        Vec<u32> above;
        if (any_from(v, false, [&](u32 y, i64 c) {
                i64 r;
                if (!y) return false;
                if (top_fits(known[y].ty, t)) {
                    if (!past(c, l.c, r) && r <= 0) return true;
                    if (above.size() < 16) above.push_back(y);
                }
                return !past(c, l.c, r) && hi(y) != none && !past(hi(y), r, m);
            }))
            return true;
        return any_of(above, [&](u32 y) { return below(l, lin_var(y)); });
    }
    Lin value(const Expr* e, const Lin& l) { return fits(l, e->ty) ? l : any_value(e); }

    // A copy that what runs next can't change.
    Lin held(const Lin& l, const Expr* e, u32 which) {
        if (!l.ok || !l.n) return l;
        const u32 v = slot(Known::Hold, e, which, l.n == 1 && l.t[0].k == 1 && !l.c ? known[l.t[0].v].ty : nullptr);
        // '4*n + 8' is kept as four times a copy of n, plus 8: facts are about whole variables.
        i64 k = 0;
        for (u32 i = 0; i < l.n; ++i)
            for (i64 a = l.t[i].k < 0 ? -l.t[i].k : l.t[i].k; a;) swap(k, a), a = a % k;
        if (contains_term(l, v)) return l;
        kill(v);
        learn_equal(lin_var(v), divided(plus(l, -l.c), k));
        return plus(lin_var(v, k), l.c);
    }
    void hold(Val& v, const Expr* e) {
        v.n = held(v.n, e, 1);
        if (v.p.known) v.p.off = held(v.p.off, e, 2), v.p.cnt = held(v.p.cnt, e, 3);
    }

    // The value of an operand is asked for once, and what it says of the result is said by now.
    void used_up(const Lin& l, const Lin& result) {
        if (l.ok && l.n == 1 && known[l.t[0].v].kind == Known::Tmp && !(result.n && depends(result.t[0].v, l.t[0].v))) drop_all(l.t[0].v);
    }

    // ---- What running an expression reads and writes

    bool impure(const Expr* e) {
        if (!e) return false;
        switch (e->kind) {
            case ExprKind::Int:
            case ExprKind::Float:
            case ExprKind::Str:
            case ExprKind::Var:
            case ExprKind::FuncRef: return false;
            case ExprKind::Assign:
            case ExprKind::PreInc:
            case ExprKind::PostInc:
            case ExprKind::Call:
            case ExprKind::StmtExpr:
            case ExprKind::Syscall:
            case ExprKind::Ovf: return true;
            default: break;
        }
        auto it = impure_memo.find(e);
        if (it != impure_memo.end()) return it->second;
        const bool r = impure(e->a) || impure(e->b) || impure(e->third()) || any_of(e->args(), [&](const Expr* x) { return impure(x); });
        return impure_memo[e] = r;
    }
    void effects(const Expr* e, Effects& x) const {
        if (!e) return;
        auto wrote_to = [&](const Expr* lv) {
            if (lv->kind == ExprKind::Var) x.writes.push_back(lv->var), x.mem_write |= lv->var->global;
            else if (lv->kind == ExprKind::Member) x.field_writes.push_back({lv->a->ty->sd, field_key(lv)}), effects(lv->a, x);
            else x.mem_write = true;
        };
        switch (e->kind) {
            case ExprKind::Var: return void(e->var->global ? (void)(x.mem_read = true) : x.reads.push_back(e->var));
            case ExprKind::Member: x.field_reads.push_back({e->a->ty->sd, field_key(e)}); break;
            case ExprKind::Deref: x.mem_read |= e->a->ty->kind != TypeKind::Ref; break;
            case ExprKind::Assign: wrote_to(e->a), effects(e->b, x); if (e->a->kind != ExprKind::Var) effects(e->a, x); return;
            case ExprKind::PreInc:
            case ExprKind::PostInc: wrote_to(e->a); break;
            case ExprKind::Call:
                if (!e->fn || !no_effects(interner().name(e->fn->name))) x.mem_write = true;
                break;
            case ExprKind::Syscall:
            case ExprKind::Ovf: x.mem_write = true; break;
            case ExprKind::StmtExpr: effects(e->body_stmt(), x); break;
            default: break;
        }
        effects(e->a, x), effects(e->b, x), effects(e->third(), x);
        for (const Expr* a : e->args()) effects(a, x);
    }
    void effects(const Stmt* s, Effects& x) const {
        if (!s) return;
        effects(s->expr, x), effects(s->init, x), effects(s->body, x), effects(s->else_stmt(), x), effects(s->step_expr(), x);
        for (const Stmt* k : s->list()) effects(k, x);
    }
    // C fixes no order for the operands of most operators, so when one may change
    // what the other reads neither value is known.
    bool collide(const Expr* a, const Expr* b) {
        const bool ia = impure(a), ib = impure(b);
        if (!ia && !ib) return false;
        Effects x, y;
        effects(a, x), effects(b, y);
        auto disturbs = [&](const Effects& w, const Effects& r) {
            for (const Var* v : r.reads)
                if (contains(w.writes, v) || (w.mem_write && reached(v))) return true;
            for (const auto& q : r.field_reads)
                if (w.mem_write || contains(w.field_writes, q)) return true;
            return r.mem_read && w.mem_write;
        };
        return disturbs(x, y) || disturbs(y, x);
    }

    // The order FTLC runs them in is not one to rest a proof on.
    void unordered(const Expr* a, const Expr* b, SrcLoc loc) {
        if (!proven || (!impure(a) && !impure(b))) return;
        Effects x, y;
        effects(a, x), effects(b, y);
        for (const bool first : {true, false})
            for (const Var* v : (first ? x : y).writes)
                if (!v->is_temp && contains((first ? y : x).reads, v))
                    return unproven(loc, SafeC::OrderOfEvaluation,
                                    "'{}' is changed by one operand and read by the other, in no fixed order; change it in a statement of its own", of_name(v->name));
    }

    // ---- Pointers

    Ptr one_object(const Type* ptr) {
        Ptr v;
        v.kind = Ptr::Single, v.known = true, v.off = lin(0), v.cnt = lin(sized(ptr) ? ptr->base->size : 0);
        return v;
    }
    static bool sized(const Type* ptr) { return ptr->base->kind != TypeKind::Void && ptr->base->kind != TypeKind::Func && ptr->base->size; }

    // The value of a pointer declared as s, read from a place or returned by a call.
    Ptr declared(const Said& s, const Type* t, const Scope& in, u32 at) {
        Ptr v;
        switch (s.kind) {
            case Ptr::Single: v = one_object(t); break;
            case Ptr::Wide:
                v.kind = Ptr::Wide;
                if (s.count) {
                    const Lin n = length(s.count, in);
                    v.counted = true;
                    v.off = lin(0), v.cnt = times(n, s.unit), v.known = v.cnt.ok;
                    // A pointer that is never null has a length that is never negative.
                    if (v.known && !s.or_null) learn(times(n, -1));
                }
                break;
            default: v.kind = s.kind, v.off = lin(0); break;
        }
        v.unchecked = s.unchecked;
        v.base = at;
        return v;
    }

    struct Frozen {
        u32 at;
        Lin cnt;
    };
    Vec<Frozen> frozen; // lengths from before the first of the assignments that replace a pointer and its count

    Val load(const Expr* e, const Lv& l) {
        Val v;
        const Type* t = e->ty;
        if (t->is_struct()) return v.place = l.at, v;
        if (t->is_integer()) {
            v.n = followed(l.at) && !wide_int(t) && !(e->kind == ExprKind::Deref && e->spelled) ? lin_var(ranged(num(l.at))) : any_value(e);
            // A narrow bit-field is read as an int, though its limits are its type's.
            if (e->bit_width && e->bit_width < 32 && t->size == 4 && !fits(v.n, Types::int_type)) v.n = any_value(e);
            return v;
        }
        if (!t->is_ptr()) return v;
        const Var* var = l.at && places[l.at].kind == Cell::Root && !places[l.at].var->global ? places[l.at].var : nullptr;
        const Said s = l.at ? said_place(l.at) : said(l.type, l.level, t);
        const Scope in{l.at ? places[l.at].up : 0};
        v.p = declared(s, t, in, l.at);
        if (auto x = find(frozen, l.at, &Frozen::at); l.at && x != frozen.end()) v.p.cnt = x->cnt, v.p.known = x->cnt.ok;
        v.p.type = l.type, v.p.level = l.level;
        v.p.obj = followed(l.at) || (l.at && places[l.at].kind == Cell::Field) ? pointee(l.at) : 0;
        if (s.kind == Ptr::Wide && !s.count && !s.unknown && var) {
            const auto held_in = find(st.ptrs, l.at, &PtrInfo::at);
            const PtrInfo::Unit unit = held_in == st.ptrs.end() ? PtrInfo::Elements : held_in->unit;
            const i64 u = unit == PtrInfo::Bytes ? 1 : unit_of(t);
            const u32 off = id(Known::Off, l.at), cnt = id(Known::Cnt, l.at);
            auto now = [&](u32 v) { return lo(v) != -none && lo(v) == hi(v) ? times(lin(lo(v)), u) : lin_var(v, u); };
            v.p.off = now(off), v.p.cnt = now(cnt), v.p.known = unit != PtrInfo::Neither;
        }
        if (auto i = find(st.ptrs, l.at, &PtrInfo::at); l.at && i != st.ptrs.end()) {
            if (i->obj) v.p.obj = i->obj;
            v.p.base = i->base ? i->base : l.at, v.p.local = i->local, v.p.mem = i->mem, v.p.from = i->from;
            if (i->mem == Mem::Alloc && !(var && !s.count && newly.contains(var) && !stale.contains(var))) v.p.mem = Mem::Any;
        }
        return v;
    }

    void access(const Expr* e, const Ptr& v) {
        const Type* t = e->ty;
        if (v.no_length) {
            flat(e->loc, SafeC::LengthUnknown,
                 "'{}' has no length, so no access to its elements can be proven; declare one with '__counted_by(n)'", text(e));
            return;
        }
        if (v.kind == Ptr::Unsafe) {
            const int before = diag_errors();
            unproven(e->loc, SafeC::UncheckedPointer, "'{}' goes through a pointer nothing bounds ('__unsafe_indexable' or '_Unchecked'); "
                                "do it in '__unsafe' code, or give the pointer a length", text(e));
            return p.strict_told_early(before);
        }
        if (v.kind != Ptr::Wide || !proven || t->kind == TypeKind::Func) return;
        if (!v.known) return unproven(e->loc, SafeC::NotProven,
                                      "cannot prove that '{}' is in bounds: the length of what it points into is not known here", text(e));
        const bool low = proves(times(v.off, -1)), high = below(plus(v.off, i64(t->size)), v.cnt);
        if (!low && !high)
            unproven(e->loc, SafeC::NotProven, "cannot prove that '{}' is in bounds; test the index against 0 and the length first", text(e));
        else if (!low)
            unproven(e->loc, SafeC::NotProven, "cannot prove that '{}' is not before the start; test that the index is not negative first", text(e));
        else if (!high)
            unproven(e->loc, SafeC::NotProven, "cannot prove that '{}' is before the end; test the index against the length first", text(e));
    }

    Lv lvalue(const Expr* e) {
        Lv l;
        switch (e->kind) {
            case ExprKind::Var: {
                l.at = root(e->var);
                l.local = e->var->global ? 0 : l.at, l.mem = e->var->global;
                l.type = places[l.at].type;
                return l;
            }
            case ExprKind::Member: {
                const Lv of = lvalue(e->a);
                l = of;
                const StructDef* sd = e->a->ty->sd;
                l.type = nullptr, l.level = 0;
                l.sd = sd && !sd->is_union ? sd : nullptr, l.field = field_key(e);
                l.at = of.at && sd ? child(of.at, Cell::Field, field_key(e), sd, e->ty) : 0;
                if (l.at) {
                    l.type = places[l.at].type;
                } else if (sd) {
                    for (const Field& x : sd->fields)
                        if (field_key(x) == l.field && x.name) {
                            if (const StrictDecl* d = p.strict_ann(sd, x)) l.type = &d->type;
                            break;
                        }
                }
                return l;
            }
            case ExprKind::Deref: {
                if (e->a->kind == ExprKind::Var && e->a->var->ty->kind == TypeKind::Ref) return lvalue(e->a);
                if (is_wide(e->ty) && e->a->kind == ExprKind::Cast) return l.at = wide_place(e->a), l.mem = !l.at, l;
                const Val v = on_the_spot(!impure(e->a), [&] {
                    const Val at = eval_pointer(e->a, e);
                    return access(e, at.p), at;
                });
                l.at = v.p.known || v.p.kind != Ptr::Wide ? is_const(v.p.off, 0) || moved_to_object(v.p) ? v.p.obj : 0 : v.p.obj;
                if (v.p.kind == Ptr::Wide && !is_const(v.p.off, 0) && !moved_to_object(v.p)) l.at = 0;
                l.local = v.p.local, l.mem = !v.p.local;
                l.from_mem = v.p.mem, l.from = v.p.from;
                l.sd = v.p.sd, l.field = v.p.field;
                l.type = v.p.type, l.level = v.p.level + 1;
                return l;
            }
            case ExprKind::Comma: return eval(e->a), lvalue(e->b);
            case ExprKind::StmtExpr: return ++nested, stmt(e->body_stmt()), --nested, lvalue(e->a);
            default: {
                const Val v = eval(e);
                l.at = v.place, l.mem = !v.place;
                return l;
            }
        }
    }
    // A local pointer names the object it points to wherever it stands in the buffer,
    // so '*p' means the same until p moves. obj is reset when it does.
    static bool moved_to_object(const Ptr& v) { return v.obj && v.off.ok && v.off.n == 1 && !v.off.c && v.kind == Ptr::Wide; }

    Val address(const Expr* e) {
        Val v;
        const Expr* x = e->a;
        if (x->kind == ExprKind::Str) {
            v.p.kind = Ptr::Wide, v.p.known = true, v.p.literal = true;
            v.p.off = lin(0), v.p.cnt = lin(x->ty->size);
            return v;
        }
        if (x->kind == ExprKind::FuncRef) return eval(x);
        const Lv l = lvalue(x);
        const Type* t = x->ty;
        v.p.kind = Ptr::Wide, v.p.known = true, v.p.off = lin(0), v.p.cnt = lin(t->size);
        v.p.obj = l.at, v.p.base = l.at, v.p.local = l.local, v.p.mem = l.from_mem, v.p.from = l.from;
        v.p.sd = l.sd, v.p.field = l.field, v.p.type = l.type, v.p.level = l.level - 1;
        if (t->kind == TypeKind::Func) v.p.kind = Ptr::None;
        if (t->kind != TypeKind::Array) return v;
        v.p.obj = 0;
        if (l.type)
            for (const StrictNote* q : l.type->array.notes) v.p.ended |= q->kind == Ann::NullTerminated;
        // The elements carry the annotations of the array's own type.
        v.p.level = l.level - 1;
        if (t->count >= 0) return v;
        const StrictNote* n = nullptr;
        if (l.type)
            for (const StrictNote* q : l.type->array.notes)
                if (q->kind == Ann::CountedBy || q->kind == Ann::SizedBy || q->kind == Ann::CountedByOrNull || q->kind == Ann::SizedByOrNull) n = q;
        if (!n || n->exprs.empty()) return v.p.known = false, v.p.no_length = !n, v;
        const Lin c = length(n->exprs[0], Scope{l.at ? places[l.at].up : 0});
        v.p.counted = true;
        v.p.cnt = times(c, n->kind == Ann::CountedBy || n->kind == Ann::CountedByOrNull ? max<i64>(t->base->size, 1) : 1);
        v.p.known = v.p.cnt.ok;
        if (v.p.known) learn(times(c, -1));
        return v;
    }

    // deref: the access this address is for, or null when the address itself is wanted.
    Val eval_pointer(const Expr* e, const Expr* deref = nullptr) {
        const bool step = e->ty->is_ptr() && (e->kind == ExprKind::Add || e->kind == ExprKind::Sub);
        if (!step) return eval(e);
        ++visits[e];
        const bool left = e->a->ty->is_ptr() || e->a->ty->kind == TypeKind::Array;
        const Expr *ptr = left ? e->a : e->b, *by = left ? e->b : e->a;
        const i64 u = unit_of(e->ty);
        // A wrapped offset names the same address, so the index is taken for the number it is.
        const Expr* i = by;
        i64 scale = 1;
        if (bare64(i)->kind == ExprKind::Mul && bare64(i)->b->kind == ExprKind::Int && bare64(i)->b->ival == u && u > 1)
            scale = u, i = bare64(i)->a;
        i = bare64(i);
        Val v, n;
        if (left) {
            v = eval(ptr);
            if (impure(by)) hold(v, e);
            n = eval(i);
        } else {
            n = eval(i);
            if (impure(ptr)) hold(n, e);
            v = eval(ptr);
        }
        if (collide(ptr, by)) n.n = any_value(i), v.p.known = false;
        // Moving back is a distance with a minus: 'move' takes it off.
        Lin d = constant(n.n) || scale == 1 ? times(n.n, scale) : scaled(n.n, scale);
        if (e->kind == ExprKind::Sub) d = times(d, -1);
        const bool still = is_const(d, 0);
        const SrcLoc loc = deref ? deref->loc : e->loc;
        move(v, ptr, d, u, loc, deref && deref->loc.line == e->loc.line && deref->loc.col == e->loc.col);
        if (!still) v.p.obj = 0;
        return v;
    }
    static const Expr* bare64(const Expr* e) {
        while (e->kind == ExprKind::Cast && e->ty->size == 8 && e->a->ty->is_integer() && e->a->ty->size == 8) e = e->a;
        return e;
    }
    // p + d, in bytes.
    void move(Val& v, const Expr* ptr, const Lin& d, i64 u, SrcLoc loc, bool index) {
        if (is_const(d, 0)) return;
        switch (v.p.kind) {
            case Ptr::Single: {
                // Not a 'va_list', which 'va_arg' moves.
                if (!p.strict_.va_moves.contains(ptr) || !quiet) flat(loc, SafeC::LengthUnknown,
                                                                      "'{}' points to one element, so it can't be {}; declare its length with '__counted_by(n)'", text(ptr),
                     index ? "indexed past 0" : "moved");
                v.p = {};
                return;
            }
            case Ptr::Terminated:
                if (index)
                    flat(loc, SafeC::LengthUnknown, "'{}' is a string, whose length is not known, so it can only be read one step at a time; "
                              "take its bounds with '__null_terminated_to_indexable'", text(ptr));
                else if (!is_const(d, u))
                    flat(loc, SafeC::Terminator, "'{}' is a string, so it can only move forward by one; take its bounds with "
                              "'__null_terminated_to_indexable'", text(ptr));
                else if (const Expr* s = bare(ptr); proven && !(s->kind == ExprKind::Var && contains(st.nonzero, made(Known::Len, root(s->var), 0))))
                    unproven(loc, SafeC::NotProven,
                             "cannot prove that this does not step past the terminator of '{}'; test '*{}' first", text(ptr), text(ptr));
                v.p.base = 0;
                return;
            case Ptr::Wide:
                if (constant(d) && d.c < 0 && says(v.p, Ann::Indexable))
                    flat(loc, SafeC::OutOfBounds,
                         "'{}' is '__indexable', which keeps no lower bound, so it can't move back; declare it '__bidi_indexable'", text(ptr));
                if (const Expr* x = bare(ptr); x->kind == ExprKind::Var && one_element.contains(x->var))
                    flat(loc, SafeC::OutOfBounds, "'{}' was given a pointer to one element, so it can't be moved or indexed past 0; "
                              "declare the length where that pointer comes from", text(ptr));
                if (index && constant(d) && st.live && ptr->kind == ExprKind::AddrOf && ptr->a->ty->kind == TypeKind::Array && ptr->a->ty->count > 0
                    && (d.c < 0 || d.c / u >= ptr->a->ty->count))
                    made_up(loc, SafeC::OutOfBounds, "'{}' has {} elements, so there is none at {}", text(ptr), ptr->a->ty->count, floor_div(d.c, u));
                v.p.off = d.n && d.t[0].k < 0 ? sub(v.p.off, times(d, -1)) : add(v.p.off, d), v.p.known = v.p.known && v.p.off.ok;
                return;
            default: return;
        }
    }

    Val eval(const Expr* e) {
        Val v = value_of(e);
        if (e && !p.strict_.lowered_calls.empty() && p.strict_.lowered_calls.contains(e) && !assuming) wrote({});
        if (e && !p.strict_.star_texts.empty() && p.strict_.star_texts.contains(e) && v.p.kind == Ptr::Wide && !v.p.literal) flat(e->loc, SafeC::Terminator,
                                                                                                                                  "{}", String(strict_star_text));
        return v;
    }
    Val value_of(const Expr* e) {
        Val v;
        if (!e) return v;
        ++visits[e];
        switch (e->kind) {
            case ExprKind::Int:
                if (e->ty->is_ptr()) {
                    if (e->ty->base->kind == TypeKind::Func) function_value(e, p.func_of_id(e->ival), v);
                    else if (!e->ival) v.p.kind = Ptr::Null, v.p.known = true, v.p.off = lin(0), v.p.cnt = lin(0);
                    return v;
                }
                if (e->ival < 0 && e->ty->is_unsigned()) return v.n = any_value(e), v;
                v.n = lin(e->ival), v.n.written = true;
                return v;
            case ExprKind::FuncRef: return function_value(e, e->fn, v), v;
            case ExprKind::Float:
            case ExprKind::Str: return v;
            case ExprKind::Member:
                // The low half, for a value that fits in it.
                if (is_wide(e->a->ty) && !e->ival) {
                    const Lv of = lvalue(e->a);
                    if (!followed(of.at)) return v.n = any_value(e), v;
                    const Lin w = lin_var(whole(of.at));
                    return v.n = proves(times(w, -1)) && proves(plus(w, -(big - 1))) ? w : any_value(e), v;
                }
                [[fallthrough]];
            case ExprKind::Var:
            case ExprKind::Deref: return load(e, lvalue(e));
            case ExprKind::AddrOf: return address(e);
            case ExprKind::Add:
            case ExprKind::Sub:
                if (e->ty->is_ptr()) return eval_pointer(e);
                [[fallthrough]];
            case ExprKind::Mul:
            case ExprKind::Div:
            case ExprKind::Rem:
            case ExprKind::Shl:
            case ExprKind::Shr:
            case ExprKind::BitAnd:
            case ExprKind::BitOr:
            case ExprKind::BitXor: {
                Val a = eval(e->a);
                if (impure(e->b)) hold(a, e);
                Val b = eval(e->b);
                unordered(e->a, e->b, e->loc);
                if (!e->ty->is_integer()) return v;
                if (collide(e->a, e->b)) return v.n = any_value(e), v;
                v.n = arithmetic(e, a.n, b.n);
                return used_up(a.n, v.n), used_up(b.n, v.n), v;
            }
            case ExprKind::Neg: {
                const Lin a = eval(e->a).n;
                if (e->ty->is_integer()) v.n = constant(a) ? value(e, times(a, -1)) : any_value(e);
                return v;
            }
            case ExprKind::LogNot:
            case ExprKind::LogAnd:
            case ExprKind::LogOr:
            case ExprKind::Eq:
            case ExprKind::Ne:
            case ExprKind::Lt:
            case ExprKind::Le:
            case ExprKind::Gt:
            case ExprKind::Ge: {
                // 0 or 1: which one says nothing of what was compared. A '!' is any int.
                BoundsState no;
                const u32 seq = visits[e];
                split(e, no);
                visits[e] = seq;
                join(st, no);
                if (e->spelled) return v.n = any_value(e), v;
                v.n = temp(e);
                return lower(v.n.t[0].v, 0), upper(v.n.t[0].v, 1), v;
            }
            case ExprKind::Cond: return choose(e);
            case ExprKind::Assign: return assign(e);
            case ExprKind::PreInc:
            case ExprKind::PostInc: return step(e);
            case ExprKind::Comma: return eval(e->a), eval(e->b);
            case ExprKind::StmtExpr:
                ++nested, stmt(e->body_stmt()), --nested;
                v = eval(e->a);
                if (e->ty->is_integer()) v.n = any_value(e);
                if (v.p.kind == Ptr::Wide && !v.p.literal) v.p.known = false;
                return v;
            case ExprKind::Cast: return cast(e);
            case ExprKind::Call: return call(e);
            case ExprKind::InitList: {
                init_list(e, e->ty, nullptr, 0);
                return v;
            }
            default: break;
        }
        eval(e->a), eval(e->b), eval(e->third());
        for (const Expr* a : e->args()) eval(a);
        if (e->kind == ExprKind::Syscall || e->kind == ExprKind::Ovf) wrote({});
        if (e->ty && e->ty->is_integer()) v.n = any_value(e);
        return v;
    }

    // A call through a pointer would not prove what the function asks.
    void function_value(const Expr* e, const Func* fn, Val& v) {
        v.p.fn = fn;
        if (const StrictDecl* d = fn ? p.strict_ann(fn) : nullptr) v.p.type = &d->type;
        if (fn && p.strict_flag(fn, Ann::Pre))
            made_up(e->loc, SafeC::NotProven,
                    "'{}' has a '_Pre', which a call through a pointer would not prove; call it by name", of_name(fn->name));
    }

    Lin arithmetic(const Expr* e, const Lin& a, const Lin& b) {
        const Type* t = e->ty;
        if (wide_int(t)) return any_value(e);
        auto result = [&](const Lin& l) {
            Lin r = value(e, l);
            r.written = a.written && b.written && r.ok && !r.n;
            return r;
        };
        // The operations Safe C reasons about, and what it learns of each. Any other gives a value nothing is known of.
        if (constant(a) && constant(b)) return folded(e, a, b);
        const bool positive = proves(times(a, -1)), counts = proves(plus(lin(1), b, -1)); // 0 <= a, 1 <= b
        switch (e->kind) {
            case ExprKind::Add: return a.n && b.n ? sum(e, a, b, true) : result(add(a, b));
            case ExprKind::Sub: {
                const bool gone = a.n && b.n && a.ok && b.ok && a.t[0].v == b.t[0].v && a.t[0].k == b.t[0].k;
                return b.ok && b.n && !gone && b.t[0].k == 1 && (!a.n || a.t[0].k == 1) ? sum(e, a, b, false) : result(sub(a, b));
            }
            case ExprKind::Mul: {
                const Lin &by = constant(a) ? a : b, &of = constant(a) ? b : a;
                return constant(by) && !by.c ? lin(0) : result(constant(by) ? scaled(of, by.c) : unknown());
            }
            case ExprKind::Rem: {
                const Lin r = any_value(e);
                if (!counts) return r;
                learn(plus(minus(r, b), 1));
                if (positive) learn(times(r, -1)), learn(minus(r, a));
                return r;
            }
            case ExprKind::BitAnd: {
                const Lin r = any_value(e);
                for (const Lin* m : {&a, &b})
                    if (proves(times(*m, -1))) learn(times(r, -1)), learn(minus(r, *m));
                return r;
            }
            case ExprKind::Div:
            case ExprKind::Shr: {
                const bool div = e->kind == ExprKind::Div;
                const Lin r = any_value(e);
                if (!positive || !(div ? counts : proves(times(b, -1)))) return r;
                learn(times(r, -1)), learn(minus(r, a));
                if (i64 m; div && constant(b) && a.n && hi(a.t[0].v) != none && !past_times(hi(a.t[0].v), a.t[0].k, m) && !past(m, a.c, m))
                    learn(plus(r, -floor_div(m, b.c)));
                return r;
            }
            default: return any_value(e);
        }
    }
    Lin folded(const Expr* e, const Lin& a, const Lin& b) {
        const i64 x = a.c, y = b.c;
        const bool shift = y >= 0 && y < 61 && x >= 0;
        Lin l = unknown();
        switch (e->kind) {
            case ExprKind::Add: l = plus(a, b); break;
            case ExprKind::Sub: l = minus(a, b); break;
            case ExprKind::Mul: l = times(a, y); break;
            case ExprKind::Div: if (y) l = lin(x / y); break;
            case ExprKind::Rem: if (y) l = lin(x % y); break;
            case ExprKind::Shl: if (shift) l = times(a, i64{1} << y); break;
            case ExprKind::Shr: if (shift) l = lin(x >> y); break;
            case ExprKind::BitAnd: l = lin(x & y); break;
            case ExprKind::BitOr: l = lin(x | y); break;
            case ExprKind::BitXor: l = lin(x ^ y); break;
            default: break;
        }
        const bool written = a.written && b.written;
        l = value(e, l);
        l.written = written && constant(l);
        return l;
    }
    // a + b or a - b of two variables, which no 'k*v + c' holds: a variable for the sum, unless it may wrap.
    Lin sum(const Expr* e, const Lin& a, const Lin& b, bool adds) {
        if (!a.ok || !b.ok || !term(a) || !term(b) || (adds && (a.t[0].k != 1 || b.t[0].k != 1))) return any_value(e);
        auto end = [&](const Lin& x, bool top) {
            if (!x.n) return x.c;
            const i64 l = top ? hi(x.t[0].v) : lo(x.t[0].v);
            i64 r;
            return l == none || l == -none || past(l, x.c, r) ? none : r;
        };
        const Type* t = e->ty;
        const bool uns = t->is_unsigned();
        i64 low = -none, high = none, d;
        range(t, 0, low, high);
        const i64 al = end(a, false), ah = end(a, true), bl = end(b, false), bh = end(b, true);
        // What b does to the result at its least and at its most.
        const i64 up = adds ? bh : bl == none ? none : -bl, down = adds ? bl : bh == none ? none : -bh;
        const i64 max_of = high == none ? big + 1 : high, min_of = low == -none ? -big - 1 : low;
        bool top = ah != none && up != none && !past(ah, up, d) && d <= max_of;
        bool bottom = al != none && down != none && !past(al, down, d) && d >= min_of;
        if (adds) {
            bottom |= uns;
            if (!top && bottom && uns) top = sum_below(a, b, t);
        } else {
            top = top || uns || (high != none && proves(plus(minus(a, b), -high)));
            bottom = bottom || (low != -none && proves(plus(minus(b, a), low)));
        }
        if (!top || !bottom) return any_value(e);
        // Sums of sums of sums are not taken apart again, and what is known of each grows with all before it.
        if (deep(a.n ? a.t[0].v : 0) || deep(b.t[0].v)) return any_value(e);
        Lin r = adds ? add(a, b) : sub(a, b);
        if (!r.ok || !r.n) r = temp(e);
        if (!keeping && known[r.t[0].v].kind >= Known::Sum) {
            if (spot && !spot->taken) spot->taken = true, spot->limits = st.limits, spot->facts = st.facts;
        }
        if (low != -none) learn(plus(times(r, -1), low));
        if (high != none) learn(plus(r, -high));
        auto near = [&](const Lin& x, i64 least, i64 most) { // x + least <= r <= x + most
            if (least != none) learn(minus(plus(x, least), r));
            if (most != none) learn(minus(r, plus(x, most)));
        };
        near(a, down, up);
        if (adds) near(b, al, ah);
        return r;
    }
    // Safe C works out a sum on the way through a function only for a store to a variable or a field and for a
    // condition. For an index, an argument or a result it does so on the spot: what that says is not there after.
    bool keeping = false;
    // One such expression, and what was known before its first sum.
    struct Spot {
        bool pure = false, taken = false; // pure: has no effects
        Vec<Limit> limits;
        Vec<Fact> facts;
    };
    Spot* spot = nullptr;
    template <class F>
    decltype(std::declval<F>()()) on_the_spot(bool pure, F&& fn) {
        Spot here{pure};
        const bool kept = exchange(keeping, false);
        Spot* around = exchange(spot, &here);
        auto v = fn();
        keeping = kept, spot = around;
        if (here.taken) forget_spot(here);
        return v;
    }
    Val at_spot(const Expr* e) { return on_the_spot(!e || !impure(e), [&] { return eval(e); }); }
    // What a call wrote stays, and what it learned of its result.
    void forget_spot(const Spot& x) {
        auto own = [&](u32 v) { return v && known[v].kind < Known::Sum && known[v].kind != Known::Num && !(x.pure && (known[v].kind == Known::Off || known[v].kind == Known::Cnt)); };
        for (Limit& l : st.limits) {
            if (own(l.v)) continue;
            const auto was = find(x.limits, l.v, &Limit::v);
            l.lo = was == x.limits.end() ? -none : min(l.lo, was->lo), l.hi = was == x.limits.end() ? none : max(l.hi, was->hi);
        }
        erase_if(st.limits, [](const Limit& l) { return l.lo == -none && l.hi == none; });
        erase_if(st.facts, [&](Fact& z) {
            if ((own(z.x) && known[z.y].kind < Known::Sum) || (own(z.y) && known[z.x].kind < Known::Sum)) return false;
            for (const Fact& w : x.facts)
                if (w.x == z.x && w.y == z.y) return z.c = max(z.c, w.c), false;
            return true;
        });
    }
    // a + b is at most a variable of an unsigned type no wider than t, so it does not wrap in t.
    bool sum_below(const Lin& a, const Lin& b, const Type* t) {
        Lin l = lin(0);
        for (const Lin* x : {&a, &b})
            if (!grow(l, x->t[0].v, x->t[0].k, true)) return false;
        i64 c;
        if (past(a.c, b.c, c) || past(l.c, c, l.c)) return false;
        Vec<u32> tries;
        auto push = [&](u32 v) {
            if (!v || tries.size() >= 16 || contains(tries, v)) return;
            tries.push_back(v);
            if (known[v].kind < Known::Sum) return;
            for (u32 part : {known[v].a, known[v].b})
                if (tries.size() < 16 && !contains(tries, part)) tries.push_back(part);
        };
        for (u32 i = 0; i < l.n; ++i)
            if (l.t[i].k > 0) push(l.t[i].v), any_from(l.t[i].v, false, [&](u32 w, i64) { return push(w), false; });
        for (u32 v : tries) {
            const Type* q = known[v].ty;
            if (!q || !q->is_integer() || !q->is_unsigned() || q->kind == TypeKind::Bool || q->size > t->size) continue;
            if (Lin g = l; grow(g, v, -1, false) && proves_terms(g)) return true;
        }
        return false;
    }

    Val cast(const Expr* e) {
        const StrictNote* forge = p.strict_forge(e);
        if (forge && forge->kind == Ann::Take) return take(e);
        Val v = eval(e->a);
        const Type *t = e->ty, *from = e->a->ty;
        if (t->is_ptr()) {
            if (forge) return forged(e, *forge, v);
            const Expr* zero = e->a;
            while (zero->kind == ExprKind::Cast && zero->ty->is_integer() && zero->a->ty->is_integer()) zero = zero->a;
            if (!from->is_ptr() && !(zero->kind == ExprKind::Int && !zero->ival)) {
                v = {};
                if (t->base->kind != TypeKind::Func) v.p.kind = Ptr::Unsafe;
                return v;
            }
            if (const StrictDecl* d = p.strict_cast_ann(e)) {
                Said s = said(&d->type, 0, t);
                if (!d->type.levels.empty() && read(d->type.levels[0], t).kind != Ptr::None && v.p.kind != Ptr::Null) {
                    give(v, s, t, e->a, e->loc, Cast, {});
                    if (s.kind == Ptr::Terminated) {
                        const u32 base = v.p.base;
                        const bool literal = v.p.literal;
                        v.p = {}, v.p.kind = Ptr::Terminated, v.p.off = lin(0), v.p.base = base, v.p.literal = literal;
                    }
                    if (s.kind == Ptr::Unsafe) v.p.kind = Ptr::Unsafe;
                    if (s.kind == Ptr::Single) v.p = one_object(t);
                }
                v.p.type = &d->type, v.p.level = 0;
            }
            // One element of a smaller type is only that much.
            if (v.p.kind == Ptr::Single && v.p.known && !v.p.counted && constant(v.p.cnt) && is_const(v.p.off, 0) && sized(t) && t->base->size < v.p.cnt.c)
                v.p.cnt = lin(t->base->size);
            // Text read as another kind of character is still text; as anything else it is one object.
            if (v.p.kind == Ptr::Terminated && t->base->size != 1 && t->base->kind != TypeKind::Void) v.p = one_object(t);
            return v;
        }
        if (!t->is_integer()) return Val{};
        if (!from->is_integer()) return v = {}, v.n = any_value(e), v;
        if (t->kind == TypeKind::Bool) return v.n = constant(v.n) && v.n.written ? lin(v.n.c != 0) : any_value(e), v;
        const bool written = v.n.written;
        if (!fits(v.n, t) && !keeps(v.n, from, t)) v.n = any_value(e);
        v.n.written = written && constant(v.n);
        return v;
    }

    Val forged(const Expr* e, const StrictNote& n, Val v) {
        const Type* t = e->ty;
        const bool reads_only = to_const(t);
        Ptr r;
        r.type = v.p.type, r.level = v.p.level;
        switch (n.kind) {
            case Ann::ToIndexable:
            case Ann::UnsafeToIndexable:
                if (n.kind == Ann::UnsafeToIndexable && !reads_only)
                    made_up(e->loc, SafeC::TurnsOffChecks,
                            "this makes up {}, which nothing checks; do it in '__unsafe' code", "a writable view of a string's terminator");
                r.kind = Ptr::Wide, r.off = lin(0);
                if (v.p.kind == Ptr::Terminated && v.p.base && is_const(v.p.off, 0)) {
                    r.known = true, r.cnt = lin_var(ranged(id(Known::Len, v.p.base)));
                    if (n.kind == Ann::UnsafeToIndexable) r.cnt = plus(r.cnt, 1);
                    r.obj = v.p.obj, r.base = v.p.base;
                } else if (v.p.literal) {
                    r = v.p;
                }
                break;
            case Ann::UnsafeFromIndexable:
            case Ann::ForgeTerminated:
                made_up(e->loc, SafeC::TurnsOffChecks, "nothing checks that this {}; do it in '__unsafe' code", "pointer has a terminator");
                r.kind = Ptr::Terminated, r.off = lin(0);
                break;
            case Ann::ForgeSingle:
                made_up(e->loc, SafeC::TurnsOffChecks, "nothing checks that this {}; do it in '__unsafe' code", "points to an object");
                r = one_object(t);
                break;
            case Ann::ForgeBidi: {
                made_up(e->loc, SafeC::TurnsOffChecks, "nothing checks {}; do it in '__unsafe' code", "the length this makes up");
                r.kind = Ptr::Wide, r.off = lin(0);
                if (!n.exprs.empty()) r.cnt = length(n.exprs[0], {}), r.known = r.cnt.ok;
                break;
            }
            default: r = v.p; break;
        }
        v.p = r;
        return v;
    }

    // ---- Conditions

    // Runs a condition. The state becomes the one where it holds; 'no' gets the other.
    // This is the condition as one number: of 'a && b' only that both hold says anything, of 'a || b' only that neither
    // does. 'test' is for one that branches by its parts.
    void split(const Expr* e, BoundsState& no) {
        switch (e->kind) {
            case ExprKind::LogNot: {
                BoundsState yes;
                split(e->a, yes);
                no = std::move(st), st = std::move(yes);
                return;
            }
            case ExprKind::LogAnd:
            case ExprKind::LogOr: {
                // 'on' is where b is asked, 'off' where a already decided.
                const bool both = e->kind == ExprKind::LogAnd;
                BoundsState off;
                split(e->a, off);
                if (!both) swap(st, off);
                BoundsState on = st;
                split(e->b, no);
                if (!both) swap(st, no);
                no = impure(e->b) ? joined(st, no) : std::move(on);
                join(no, off);
                if (!both) swap(st, no);
                return;
            }
            case ExprKind::Comma: return void((eval(e->a), split(e->b, no)));
            case ExprKind::Cast:
                if (e->ty->is_integer() && !e->spelled && e->a->ty->is_integer() && (e->ty->kind == TypeKind::Bool || e->ty->size >= e->a->ty->size))
                    return split(e->a, no);
                break;
            case ExprKind::Call:
                if (e->fn && Builtin::first(interner().name(e->fn->name)) && !e->args().empty()) {
                    // The call is over before its value decides anything, and it may have written to any object.
                    const Expr* on = e->args()[0];
                    if (assuming) return split(on, no);
                    if (!impure(on)) {
                        eval(on), wrote({});
                        ++quiet, split(on, no), --quiet;
                        return;
                    }
                    split(on, no);
                    swap(st, no), wrote({}), swap(st, no), wrote({});
                    return;
                }
                break;
            case ExprKind::Eq:
                // How the parser writes '!x'.
                if (e->spelled && e->b->kind == ExprKind::Int && !e->b->ival && e->a->ty->is_integer() && !wide_call(e->a)) {
                    split(e->a, no);
                    return swap(st, no);
                }
                [[fallthrough]];
            case ExprKind::Ne:
            case ExprKind::Lt:
            case ExprKind::Le:
            case ExprKind::Gt:
            case ExprKind::Ge: return compare(e, no);
            default: break;
        }
        const Val v = eval(e);
        no = st;
        if (!e->ty->is_integer() || !v.n.ok) return;
        if (constant(v.n) && v.n.written) return void((v.n.c ? no : st).live = false);
        not_the_end(e), differ(v.n, lin(0));
        swap(st, no), learn_equal(v.n, lin(0)), note_zero(e), swap(st, no);
    }
    static bool logical(const Expr* e) { return e->kind == ExprKind::LogAnd || e->kind == ExprKind::LogOr; }
    static u32 parts(const Expr* e) { return logical(e) ? parts(e->a) + parts(e->b) : 1; }
    // A whole condition, which branches after each part of its '&&' and '||'.
    void test(const Expr* e, BoundsState& no) {
        const bool kept = exchange(keeping, true);
        whole_test(e, no);
        keeping = kept;
    }
    void whole_test(const Expr* e, BoundsState& no) {
        const Expr* x = e;
        while (x->kind == ExprKind::Cast && !x->spelled && x->a->ty->is_integer()) x = x->a;
        if (!logical(x)) return split(e, no);
        chain(x, no, x, true);

    }
    // told: what is assumed again on the way out of e's last part. For 'a && b && c' that is a; then a and b; then all
    // three, so a is learned again once b is known, but never once only c is. A stronger order would prove what Safe C can't.
    void chain(const Expr* e, BoundsState& no, const Expr* told, bool whole) {
        if (logical(e)) {
            const bool both = e->kind == ExprKind::LogAnd;
            BoundsState off;
            chain(e->a, off, e->a, false);
            if (!both) swap(st, off);
            chain(e->b, no, told, whole);
            join(both ? no : st, off);
            return;
        }
        // (On the way to the rest of the condition only 'told' is assumed, which may say nothing of e.)
        const bool says_true = whole || leads(told, e, true), says_false = whole || leads(told, e, false);
        const BoundsState before = says_true && says_false ? BoundsState() : st;
        split(e, no);
        if (!says_true) rerun(e, before);
        if (!says_false) swap(st, no), rerun(e, before), swap(st, no);
        const u32 n = parts(told);
        if (n < 2 || n > 32 || (n == 2 && !calls_out(told)) || changes(told)) return;
        const bool was = exchange(settled, false);
        again(told, true, whole);
        swap(st, no), again(told, false, whole), swap(st, no);
        settled = was;
    }
    // Is there a call in e that the compiler works out itself?
    bool calls_out(const Expr* e) const {
        if (!e) return false;
        if (e->kind == ExprKind::Call || p.strict_.lowered_calls.contains(e)) return true;
        return calls_out(e->a) || calls_out(e->b) || calls_out(e->third()) || any_of(e->args(), [&](const Expr* x) { return calls_out(x); });
    }
    bool changes(const Expr* e) const {
        Effects x;
        effects(e, x);
        return x.mem_write || !x.writes.empty() || !x.field_writes.empty();
    }
    // Whether 'told' being true (or false) says the same of its last part e.
    static bool leads(const Expr* told, const Expr* e, bool truth) {
        for (; told != e; told = told->b)
            if ((told->kind == ExprKind::LogAnd) != truth) return false;
        return true;
    }
    void rerun(const Expr* e, const BoundsState& before) {
        const bool was = exchange(settled, false);
        st = before, eval(e), settled = was;
    }
    void again(const Expr* told, bool truth, bool whole) {
        assume(told, truth);
        for (; whole && logical(told); assume(told, truth)) told = told->b;
    }
    int assuming = 0; // what is learned again of a condition does not run it again
    void assume(const Expr* e, bool truth) {
        ++assuming, assume_it(e, truth), --assuming;
    }
    void assume_it(const Expr* e, bool truth) {
        if (!st.live) return;
        if (logical(e)) {
            if ((e->kind == ExprKind::LogAnd) == truth) assume(e->a, truth), assume(e->b, truth);
            return;
        }
        BoundsState no;
        split(e, no);
        if (!truth) st = std::move(no);
    }
    // Learns a != b.
    void differ(const Lin& a, const Lin& b) {
        if (!term(a) || !term(b)) return;
        if (a.n && b.n) {
            const u32 x = a.t[0].v, y = b.t[0].v;
            i64 k;
            if (a.t[0].k != 1 || b.t[0].k != 1 || x == y || past(b.c, -a.c, k)) return;
            if (apart(st, x, y) == k) pair(x, y, k - 1);
            if (apart(st, y, x) == -k) pair(y, x, -k - 1);
            return;
        }
        const Lin &l = a.n ? a : b, &c = a.n ? b : a;
        if (!l.n || l.t[0].k != 1) return;
        const u32 v = l.t[0].v;
        if (lo(v) != -none && lo(v) + l.c == c.c) lower(v, lo(v) + 1);
        if (hi(v) != none && hi(v) + l.c == c.c) upper(v, hi(v) - 1);
    }
    // e, the character a string pointer is at, is not the terminator.
    void not_the_end(const Expr* e) {
        while (e->kind == ExprKind::Cast && e->ty->is_integer() && e->a->ty->is_integer() && e->ty->size >= e->a->ty->size && !e->spelled) e = e->a;
        if (e->kind != ExprKind::Deref) return;
        const Expr* q = bare(e->a);
        if (q->kind == ExprKind::Add && bare(q->b)->kind == ExprKind::Int && !bare(q->b)->ival) q = bare(q->a);
        if (q->kind != ExprKind::Var || !st.live) return;
        const u32 at = root(q->var);
        if (!followed(at) || !places[at].ty->is_ptr() || said_place(at).kind != Ptr::Terminated) return;
        if (const u32 v = id(Known::Len, at); !contains(st.nonzero, v)) st.nonzero.push_back(v), sort(st.nonzero);
    }
    void compare(const Expr* e, BoundsState& no) {
        if (wide_call(e->a) && interner().name(e->a->fn->name).ends_with("cmp") && e->b->kind == ExprKind::Int && !e->b->ival) return compare_wide(e, no);
        Val a = eval(e->a);
        if (impure(e->b)) hold(a, e);
        const Val b = eval(e->b);
        no = st;
        if (!e->a->ty->is_integer() || !a.n.ok || !b.n.ok || collide(e->a, e->b)) return;
        const Lin d = minus(a.n, b.n), back = minus(b.n, a.n);
        // Which side of an '==' is the character a string is at, and what it is compared with.
        auto head = [&](bool equal) {
            for (const auto& [x, other] : {Pair{e->a, b.n}, Pair{e->b, a.n}})
                if (constant(other) && equal == (other.c != 0)) not_the_end(x);
        };
        auto in_no = [&](auto&& fn) { swap(st, no), fn(), swap(st, no); };
        switch (e->kind) {
            case ExprKind::Lt: learn(plus(d, 1)), in_no([&] { learn(back); }); return;
            case ExprKind::Le: learn(d), in_no([&] { learn(plus(back, 1)); }); return;
            case ExprKind::Gt: learn(plus(back, 1)), in_no([&] { learn(d); }); return;
            case ExprKind::Ge: learn(back), in_no([&] { learn(plus(d, 1)); }); return;
            default: break;
        }
        head(true), learn_equal(a.n, b.n);
        in_no([&] { head(false), differ(a.n, b.n); });
        if (is_const(b.n, 0)) note_zero(e->a);
        if (e->kind == ExprKind::Ne) swap(st, no);
    }
    // The element just read is 0 here: a string that starts before it ends there.
    void note_zero(const Expr* e) {
        e = bare(e);
        if (!st.live || e->kind != ExprKind::Deref || e->ty->size != 1 || impure(e->a)) return;
        const bool was = exchange(settled, false);
        const Ptr v = eval_pointer(e->a, e).p;
        settled = was;
        if (v.kind != Ptr::Wide || !v.known || !v.base) return;
        const u32 pos = slot(Known::Hold, e, 6);
        kill(pos);
        learn_equal(lin_var(pos), v.off);
        st.zeros.push_back({v.base, pos, 0});
    }

    static bool by_name(const Val& v, const Expr* x) { return v.p.counted && bare(x)->kind != ExprKind::Add && bare(x)->kind != ExprKind::Sub; }
    Val choose(const Expr* e) {
        BoundsState other;
        const u32 seq = visits[e];
        bool named = false;
        test(e->a, other);
        Val v;
        auto arm = [&](const Expr* x, Val& out) {
            out = eval(x);
            const u32 now = visits[e];
            visits[e] = seq;
            if (e->ty->is_integer()) {
                const u32 r = slot(Known::Tmp, e, 1, wide_int(e->ty) ? nullptr : e->ty);
                kill(r);
                if (!impure(x) && fits(out.n, e->ty)) learn_equal(lin_var(r), out.n);
                ranged(r);
            } else if (e->ty->is_ptr()) {
                const u32 off = slot(Known::Hold, e, 2), cnt = slot(Known::Hold, e, 3);
                kill(off), kill(cnt);
                // (A counted pointer by its name is no step of its own in Safe C's flow graph, so it says nothing.)
                named |= by_name(out, x);
                if (out.p.known && !impure(x)) learn_equal(lin_var(off), out.p.off), learn_equal(lin_var(cnt), out.p.cnt);
                lower(cnt, 0);
            }
            visits[e] = now;
        };
        Val b, c;
        arm(e->b, b);
        const bool b_runs = st.live;
        BoundsState yes = exchange(st, std::move(other));
        arm(e->c, c);
        const bool c_runs = st.live;
        join(st, yes);
        visits[e] = seq;
        if (e->ty->is_integer()) return v.n = lin_var(slot(Known::Tmp, e, 1, wide_int(e->ty) ? nullptr : e->ty)), v;
        if (!e->ty->is_ptr()) return v;
        // Both arms have to agree, also one that never runs. Null goes with any pointer, and a literal with a string.
        const auto string = [](const Ptr& x) { return x.kind == Ptr::Terminated; };
        const bool no_b = b.p.kind == Ptr::Null, no_c = c.p.kind == Ptr::Null;
        if (string(b.p) != string(c.p) && !no_b && !no_c) {
            if (b.p.literal || c.p.literal) return v.p = string(b.p) ? b.p : c.p, v;
            flat(e->loc, SafeC::Terminator,
                 "one side of this '?:' is a string and the other is not; convert the string with '__null_terminated_to_indexable'");
        }
        // One arm is the value, and its bounds are known if the other never runs.
        if (no_b || no_c || !b_runs || !c_runs) {
            const bool second = no_b || (!b_runs && !no_c);
            v.p = second ? c.p : b.p;
            return v.p.known &= v.p.kind != Ptr::Wide || (!named && !(second ? b_runs : c_runs)), v;
        }
        v.p = b.p;
        if (b.p.kind != c.p.kind) v.p.kind = Ptr::Wide;
        v.p.known = b.p.known && c.p.known && !(named && v.p.kind == Ptr::Wide);
        v.p.off = lin_var(slot(Known::Hold, e, 2)), v.p.cnt = lin_var(slot(Known::Hold, e, 3));
        if (v.p.kind == Ptr::Terminated || v.p.kind == Ptr::Single) v.p.off = lin(0), v.p.cnt = constant(c.p.cnt) && !(constant(b.p.cnt) && b.p.cnt.c <= c.p.cnt.c) ? c.p.cnt : b.p.cnt;
        v.p.literal = b.p.literal && c.p.literal;
        v.p.obj = b.p.obj == c.p.obj ? b.p.obj : 0, v.p.base = b.p.base == c.p.base ? b.p.base : 0;
        v.p.local = b.p.local == c.p.local ? b.p.local : 0;
        if (b.p.mem != c.p.mem || b.p.from != c.p.from) v.p.mem = Mem::Any, v.p.from = 0;
        return v;
    }

    // ---- Stores

    void set_number(u32 at, const Lin& l) {
        const u32 v = num(at);
        const Cell& x = places[at];
        i64 least = -none, most = none;
        range(x.ty, x.kind == Cell::Field && (x.off & 0xff) ? bits_of(x) : u8(0), least, most);
        bool ok = term(l);
        if (ok && least != -none) ok = proves(plus(lin(least), l, -1));
        if (ok && most != none) ok = proves(plus(l, -most));
        set(v, ok ? l : unknown());
        ranged(v);
    }
    void set(u32 v, const Lin& l) {
        if (!l.ok) return kill(v);
        if (!l.n || !depends(l.t[0].v, v)) return kill(v), learn_equal(lin_var(v), l);
        if (l.t[0].v == v && l.t[0].k == 1) return shift(v, l.c);
        const u32 spare = id(Known::Spare, v);
        kill(spare);
        learn_equal(lin_var(spare), l);
        kill(v);
        learn_equal(lin_var(v), lin_var(spare));
        kill(spare);
    }
    void set_pointer(u32 at, Ptr v) {
        const Type* t = places[at].ty;
        const Said s = said_place(at);
        i64 u = unit_of(t);
        const bool wide = s.kind == Ptr::Wide && !s.count && !s.unknown;
        const u32 off = id(Known::Off, at), cnt = id(Known::Cnt, at);
        auto whole_ones = [&](const Lin& l) { return l.n && l.t[0].k != u ? unknown() : divided(l, u); };
        // In elements, or in bytes where that does not come out even.
        if (wide && v.known && !(whole_ones(v.off).ok && whole_ones(v.cnt).ok)) u = 1;
        const PtrInfo::Unit unit = u == unit_of(t) ? PtrInfo::Elements : PtrInfo::Bytes;
        const Lin o = v.known ? whole_ones(v.off) : unknown(), n = v.known ? whole_ones(v.cnt) : unknown();
        // The lengths may be in terms of the pointer's own old place.
        const u32 so = id(Known::Spare, off), sc = id(Known::Spare, cnt);
        const bool keep_cnt = wide && n.ok && n.n == 1 && n.t[0].v == cnt && n.t[0].k == 1 && !n.c;
        const bool shifted = wide && info(at).unit == unit && o.ok && o.n == 1 && o.t[0].v == off && o.t[0].k == 1 && keep_cnt;
        if (shifted) {
            const PtrInfo was = info(at);
            forget_inside(at, true);
            for (PtrInfo& x : st.ptrs)
                if (x.obj && under(x.obj, at)) x.obj = 0;
            PtrInfo& i = info(at);
            i = was, i.obj = 0;
            return shift(off, o.c);
        }
        kill(so), kill(sc);
        if (wide && o.ok) learn_equal(lin_var(so), o);
        if (wide && n.ok) learn_equal(lin_var(sc), n);
        const bool own_obj = v.obj && under(v.obj, at), own_base = v.base == at;
        // *q is *p for as long as both point there.
        u32 same_len = 0;
        if (s.kind == Ptr::Terminated && v.kind == Ptr::Terminated && v.base && v.base != at && is_const(v.off, 0)) same_len = id(Known::Len, v.base);
        forget_pointer(at);
        if (wide && o.ok) learn_equal(lin_var(off), lin_var(so));
        if (wide && n.ok) learn_equal(lin_var(cnt), lin_var(sc));
        kill(so), kill(sc);
        if (same_len) learn_equal(lin_var(ranged(id(Known::Len, at))), lin_var(same_len));
        PtrInfo& i = info(at);
        // '*q' and '*p' are two places, even where q is p. A temporary is only a name the parser gave the first.
        i.obj = own_obj || !(places[at].var && places[at].var->is_temp) ? 0 : v.obj, i.base = own_base ? 0 : v.base, i.local = v.local, i.mem = v.mem, i.from = v.from, i.unit = !wide ? PtrInfo::Elements : o.ok && n.ok ? unit : PtrInfo::Neither;
        if (v.obj && !own_obj && !followed(v.obj)) i.obj = 0;
    }

    // A call through a pointer goes by the pointer's type, so a function put there must
    // take pointers of the same kinds.
    void callback(const Ptr& v, const StrictType* to, const Type* t, SrcLoc loc) {
        if (!v.fn || t->base->kind != TypeKind::Func) return;
        const StrictFn *want = to ? to->fn : nullptr, *have = v.type ? v.type->fn : nullptr;
        const auto &as = t->base->params, &bs = v.fn->ty->params;
        for (usize i = 0; i < as.size() && i < bs.size(); ++i) {
            const Type *a = as[i], *b = bs[i];
            for (int k = 0; a->is_ptr() && b->is_ptr() && a->base->kind != TypeKind::Func; ++k, a = a->base, b = b->base) {
                const Said x = said(want && i < want->params.size() ? &want->params[i] : nullptr, k, a);
                const Said y = said(have && i < have->params.size() ? &have->params[i] : nullptr, k, b);
                if (x.kind == y.kind) continue;
                flat(loc, SafeC::FunctionType,
                     "parameter {} of this function has other bounds than the pointer's type says, and a caller goes by the type; "
                     "annotate both the same way", i + 1);
                return;
            }
        }
    }

    // Where a pointer goes, which decides what may be converted on the way.
    enum Use : u8 { Store, Argument, Result, Cast, Initial };

    struct Site {
        Lin bytes = unknown();      // a counted place: the length it needs
        String callee; // for a call
        bool library = false;
    };
    // v goes to a place declared as s.
    static bool says(const Ptr& x, Ann a) { return x.type && x.level >= 0 && usize(x.level) < x.type->levels.size() && x.type->levels[usize(x.level)].has(a); }
    static bool other_end(const Ptr& x) { return says(x, Ann::TerminatedBy); }
    static bool incomplete(const Type* t) { return t->is_ptr() && (t->base->kind == TypeKind::Void || opaque(t->base)); }
    // A pointer to 'void' or to a struct with no body, where no cast says what is there.
    bool points_to_nothing(const Expr* e) const {
        for (;; e = e->a) {
            if (p.strict_forge(e)) return false;
            if (e->kind != ExprKind::Cast || e->spelled || !e->a->ty->is_ptr()) return incomplete(e->ty);
        }
    }
    static bool volatile_in(const Expr* e) {
        if (!e) return false;
        if (e->kind == ExprKind::Var && (e->var->ty->vol || (e->var->ty->cv & Type::cv_volatile) || (e->var->cv & Var::obj_vol))) return true;
        return volatile_in(e->a) || volatile_in(e->b) || volatile_in(e->third());
    }
    void give(Val& v, const Said& s, const Type* t, const Expr* src, SrcLoc loc, Use use, const Site& site) {
        Ptr& x = v.p;
        if (use != Argument && nested_mismatch(src, said(s.type, s.level + 1, t->base), t))
            return flat(loc, SafeC::LengthUnknown,
                        "'{}' keeps bounds next to its pointer, and this would point to a pointer without them; declare it '__single'",
                        text(src->a));
        if (x.kind == Ptr::Null || x.kind == Ptr::None || s.kind == Ptr::None) return;
        if (t->base->is_ptr() && t->base->base->size == 1 && (x.obj || x.type) && !site.library) {
            // A store through this pointer would put a string where none is expected, or lose that there is one.
            const Said have = x.obj ? said_place(x.obj) : said(x.type, x.level + 1, t->base), want = said(s.type, s.level + 1, t->base);
            if (have.kind != Ptr::None && want.kind != Ptr::None && (have.kind == Ptr::Terminated) != (want.kind == Ptr::Terminated))
                return flat(loc, SafeC::Terminator, "only one of '{}' and what it is given to says that the pointer inside is '__null_terminated'; "
                                 "declare both the same", text(src));
        }
        if (s.kind == Ptr::Wide && !s.count && (x.kind == Ptr::Single || x.unchecked) && !x.counted && points_to_nothing(src))
            return flat(loc, SafeC::LengthUnknown,
                        "'{}' does not say what it points to, so it has no bounds to give this pointer; declare this one '__single'", text(src));
        if (x.unchecked) return;
        const bool text_type = t->base->size == 1;
        switch (s.kind) {
            case Ptr::Single:
                if (x.kind == Ptr::Unsafe && use != Cast)
                    return flat(loc, SafeC::LengthUnknown, "'{}' has no bounds ('__unsafe_indexable'), and this needs a pointer to a whole object; "
                                     "convert it in '__unsafe' code", text(src));
                if (x.kind == Ptr::Terminated && text_type && use != Cast)
                    return flat(loc, SafeC::Terminator,
                                "'{}' is a string, and this pointer would lose that; declare the destination '__null_terminated'", text(src));
                if (x.kind != Ptr::Wide || !proven) return;
                if (!x.known)
                    return unproven(loc, SafeC::NotProven, "cannot prove that '{}' points to a whole element, as a pointer without a length must: "
                                         "its length is not known here", text(src));
                if (!proves(times(x.off, -1)) || !below(plus(x.off, sized(t) ? i64(t->base->size) : 0), x.cnt))
                    unproven(loc, SafeC::NotProven, "cannot prove that '{}' points to a whole element, as a pointer without a length must; "
                                  "test the index against the length first", text(src));
                return;
            case Ptr::Terminated: return to_string(x, src, loc, use, site);
            case Ptr::Wide:
                if (x.kind == Ptr::Unsafe)
                    return flat(loc, SafeC::LengthUnknown, "'{}' has no bounds ('__unsafe_indexable') to give this pointer", text(src));
                if (x.kind == Ptr::Terminated && use != Cast)
                    return flat(loc, SafeC::Terminator, "'{}' is a string, and finding its length means reading to the terminator; "
                                     "say so with '__null_terminated_to_indexable'", text(src));
                if (s.count && volatile_in(s.count))
                    return flat(loc, SafeC::CountChanged,
                                "the count of this pointer is 'volatile', so it can change between the bounds check and the use; remove 'volatile'");
                if (s.count) holds(x, site.bytes, src, loc, site);
                return;
            case Ptr::Unsafe:
                if (use != Argument || site.callee.empty()) return;
                if (x.kind == Ptr::Wide && !x.literal)
                    flat(loc, SafeC::LengthUnknown,
                         "'{}' has bounds, and '{}' would use it without them; use a function that takes the length", text(src), site.callee);
                return;
            default: return;
        }
    }
    void holds(const Ptr& x, const Lin& bytes, const Expr* src, SrcLoc loc, const Site& site) {
        if (x.no_length) return;
        const Lin end = plus(x.off, bytes);
        // Too small by what is written right here: a named array, or a pointer to one element.
        const Expr* named = bare(src);
        const bool in_sight = (named->kind == ExprKind::AddrOf && named->a->kind == ExprKind::Var && named->a->ty->kind == TypeKind::Array) || (x.kind == Ptr::Single && !x.counted);
        if (in_sight && x.known && constant(x.cnt) && constant(end) && bytes.written && end.c > x.cnt.c)
            return flat(loc, SafeC::OutOfBounds, "'{}' has {} bytes here, and its count says {}", text(src), x.cnt.c - x.off.c, bytes.c);
        if (!proven) return;
        // What is left after the start is a value of its own: 8 - s is not one the prover works with.
        if (x.known && proves(times(x.off, -1)) && below(x.off, x.cnt) && proves(times(bytes, -1)))
            if (const Lin left = constant(x.cnt) && p.strict_.const_offsets.contains(src) ? unknown() : sub(x.cnt, x.off); left.ok && below(bytes, left)) return;
        if (site.callee.empty())
            unproven(loc, SafeC::NotProven,
                     "cannot prove that '{}' holds as many elements as its count says; assign a count it is known to hold", text(src));
        else
            unproven(loc, SafeC::NotProven,
                     "cannot prove that '{}' holds as much as the size or count passed to '{}' with it; compare them before the call",
                     text(src), site.callee);
    }
    void to_string(const Ptr& x, const Expr* src, SrcLoc loc, Use use, const Site& site) {
        if (x.kind == Ptr::Terminated) return;
        if (x.literal && (is_const(x.off, 0) || use != Argument)) return;
        if (use != Argument || x.kind != Ptr::Wide)
            return made_up(loc, SafeC::Terminator,
                           "nothing shows that '{}' ends with a terminator; pass it to a function that takes a string, or declare it "
                           "'__null_terminated' where it comes from", text(src));
        if (!proven) return;
        const bool inside = x.known && proves(times(x.off, -1));
        for (const Zero& z : Vec<Zero>(st.zeros))
            if (inside && x.base && z.base == x.base
                && (z.pos ? below(x.off, lin_var(z.pos)) : is_const(x.off, 0) && proves(times(lin_var(z.cond), -1))))
                return;
        if (x.literal && inside && below(plus(x.off, 1), x.cnt)) return;
        unproven(loc, SafeC::NotProven, "cannot prove that a terminator lies within '{}'{}", text(src),
                 site.callee.empty() ? String() : " before '" + site.callee + "' reads it as a string");
    }

    void copy_struct(u32 to, u32 from, int depth = 0) {
        const Type* t = places[to].ty;
        if (is_wide(t) && is_wide(places[from].ty)) return set(whole(to), lin_var(whole(from)));
        if (!t->sd || t->sd->is_union || depth > 4) return;
        for (const Field& fd : t->sd->fields) {
            if (!fd.name || fd.in_union) continue;
            const u32 a = child(to, Cell::Field, field_key(fd), t->sd, fd.ty);
            const u32 b = child(from, Cell::Field, field_key(fd), t->sd, fd.ty);
            if (fd.ty->is_struct()) copy_struct(a, b, depth + 1);
        }
    }

    // 128-bit integers are structs here, worked on by calls that take their address.
    // Each is known by one number, its value read as signed.
    static bool is_wide(const Type* t) {
        return t->sd && (interner().name(t->sd->name) == "__ftl_u128" || interner().name(t->sd->name) == "__ftl_i128");
    }
    static bool wide_call(const Expr* e) { return e->kind == ExprKind::Call && e->fn && interner().name(e->fn->name).starts_with("__ftl_u128_"); }
    u32 whole(u32 at) {
        const u32 c = child(at, Cell::Field, ~u64{0}, places[at].ty->sd, Types::long_type);
        return id(Known::Num, c);
    }
    u32 wide_place(const Expr* ptr) {
        switch (ptr->kind) {
            case ExprKind::Cast: return wide_place(ptr->a);
            case ExprKind::Comma: return eval(ptr->a), wide_place(ptr->b);
            case ExprKind::Var: if (ptr->var->ty->kind == TypeKind::Ref) return root(ptr->var); break;
            case ExprKind::AddrOf: return lvalue(ptr->a).at;
            default: break;
        }
        const Val v = eval(ptr);
        return v.p.known && is_const(v.p.off, 0) ? v.p.obj : 0;
    }
    Lin wide_value(const Expr* ptr) {
        const u32 at = wide_place(ptr);
        return followed(at) && is_wide(places[at].ty) ? lin_var(whole(at)) : unknown();
    }
    Val call_wide(const Expr* e) {
        const StringView name = interner().name(e->fn->name);
        const auto& args = e->args();
        Vec<u32> at;
        Vec<Lin> n;
        for (const Expr* a : args)
            if (a->ty->is_integer()) at.push_back(0), n.push_back(eval(a).n);
            else at.push_back(wide_place(a)), n.push_back(unknown());
        for (u32 q : at)
            if (q && !name.ends_with("cmp") && is_wide(places[q].ty)) kill(whole(q));
        if (name == "__ftl_u128_from" && n.size() > 1 && followed(at[0]) && n[1].ok && (proves(times(n[1], -1)) || (n.size() > 2 && is_const(n[2], 1))))
            set(whole(at[0]), n[1]);
        Val v;
        if (e->ty->is_integer()) v.n = any_value(e);
        return v;
    }
    // 'x op y' of 128-bit integers.
    void compare_wide(const Expr* e, BoundsState& no) {
        const Lin a = wide_value(e->a->args()[0]), b = wide_value(e->a->args()[1]);
        const bool uns = interner().name(e->a->fn->name).ends_with("ucmp");
        no = st;
        if (!a.ok || !b.ok) return;
        // Below a number that is not negative, an unsigned one is not negative as signed either.
        auto below_is = [&](const Lin& x, const Lin& y, i64 strict) {
            if (uns && !proves(times(y, -1))) return;
            learn(plus(minus(x, y), strict));
            if (uns) learn(times(x, -1));
        };
        auto in_no = [&](auto&& fn) { swap(st, no), fn(), swap(st, no); };
        switch (e->kind) {
            case ExprKind::Lt: below_is(a, b, 1), in_no([&] { below_is(b, a, 0); }); return;
            case ExprKind::Le: below_is(a, b, 0), in_no([&] { below_is(b, a, 1); }); return;
            case ExprKind::Gt: below_is(b, a, 1), in_no([&] { below_is(a, b, 0); }); return;
            case ExprKind::Ge: below_is(b, a, 0), in_no([&] { below_is(a, b, 1); }); return;
            default: break;
        }
        if (e->kind == ExprKind::Ne) swap(st, no);
        learn_equal(a, b);
        in_no([&] { differ(a, b); });
        if (e->kind == ExprKind::Ne) swap(st, no);
    }

    // Safe C drops what it knows of a struct's integers at a store to an element of an array in it.
    static bool in_member_array(const Lv& l) {
        if (!l.sd) return false;
        for (const Field& f : l.sd->fields)
            if (field_key(f) == l.field) return f.ty->kind == TypeKind::Array;
        return false;
    }
    void store_through(const Lv& l, const Type* t, u32 except) {
        const Var* v = var_of(l.local);
        if (l.local && !(v && reached(v))) {
            // A store by index into an array of a struct changes no field we follow, but may end a string.
            if (!l.at) {
                for (u32 q = 1; q < places.size(); ++q)
                    if (places[q].ty && places[q].ty->kind == TypeKind::Array && var_of(q) == v)
                        erase_if(st.zeros, [&](const Zero& z) { return z.base == q; });
                    else if (places[q].ty && places[q].kind == Cell::Field && places[q].ty->is_integer() && !t->is_ptr() && in_member_array(l) && var_of(q) == v)
                        kill(num(q));
            }
            if (l.at != l.local) clobber(t->is_ptr(), Mem::Any, except);
            return;
        }
        // Only the calls that work on it have the address of such a temporary.
        if (v && v->is_temp && is_wide(v->ty)) return;
        Ptr via;
        via.mem = l.from_mem, via.from = l.from;
        Writer w;
        w.through = &via, w.sd = l.sd, w.field = l.field, w.pointer = t->is_ptr(), w.except = except, w.only = l.local ? v : nullptr;
        if (t->is_struct() || in_member_array(l)) w.sd = nullptr;
        wrote(w);
    }

    bool fits_bits(const Lin& l, const Expr* field) {
        i64 low = -none, high = none;
        range(field->ty, u8(field->bit_width), low, high);
        return l.ok && low != -none && high != none && proves(plus(times(l, -1), low)) && proves(plus(l, -high));
    }
    Val assign(const Expr* e) {
        const Expr* lv = e->a;
        if (e->b->kind == ExprKind::InitList) {
            const Lv l = lvalue(lv);
            const StrictType* ann = l.type;
            store_through(l, lv->ty, 0);
            init_list(e->b, lv->ty, ann, l.at);
            return {};
        }
        begin(e);
        if (lv->kind != ExprKind::Var && !(lv->kind == ExprKind::Deref && lv->a->kind == ExprKind::Var && lv->a->var->is_temp)) unordered(lv, e->b, e->loc);
        const bool kept = exchange(keeping, true);
        const bool bits = lv->kind == ExprKind::Member && lv->bit_width;
        Val v = !bits && (lv->kind == ExprKind::Var || lv->kind == ExprKind::Member) ? eval(e->b) : at_spot(e->b);
        if (bits && !fits_bits(v.n, lv)) v.n = unknown();
        keeping = kept;
        if (impure(lv)) hold(v, e);
        const Lv l = lvalue(lv);
        store(e, lv, l, v);
        end(e);
        if (lv->ty->is_integer() && followed(l.at)) v.n = lin_var(num(l.at));
        return v;
    }
    void store(const Expr* e, const Expr* lv, const Lv& l, Val& v) {
        const Type* t = lv->ty;
        if (t->is_ptr()) {
            const Var* var = lv->kind == ExprKind::Var ? lv->var : nullptr;
            if (var && var->is_temp) var_kinds[var] = v.p.kind == Ptr::Terminated || v.p.kind == Ptr::Unsafe ? v.p.kind : Ptr::Wide;
            const Said s = l.at ? said_place(l.at) : said(l.type, l.level, t);
            Site site;
            if (s.count) site.bytes = times(length(s.count, Scope{l.at ? places[l.at].up : 0}), s.unit);
            const SrcLoc loc = e->loc;
            callback(v.p, l.type, t, loc);
            if (!(var && var->is_temp)) {
                if (s.count && grouped(e)) postpone(e, l, s, v);
                else give(v, s, t, e->b ? e->b : lv, loc, Store, site);
            }
            if (!l.at) return store_through(l, t, 0);
            const u32 at = l.at;
            hold(v, e);
            store_through(l, t, at);
            set_pointer(at, v.p);
            return;
        }
        if (t->is_struct()) {
            store_through(l, t, l.at);
            if (!l.at) return;
            const u32 at = l.at;
            forget_inside(at);
            if (v.place && v.place != at && followed(v.place)) copy_struct(at, v.place);
            return;
        }
        if (!t->is_integer()) return store_through(l, t, 0);
        if (const u32 up = l.at ? places[l.at].up : 0; up && is_wide(places[up].ty)) kill(whole(up));
        if (proven && l.type && l.level > 0 && is_text_store(l, lv))
            unproven(e->loc, SafeC::NotProven,
                     "'{}' is part of a string, and this may overwrite its terminator; write through a pointer with a length", text(lv));
        if (!followed(l.at) || places[l.at].kind == Cell::Deref) return store_through(l, t, 0);
        const bool plain = places[l.at].kind == Cell::Root && !escapes.contains(places[l.at].var);
        if (!plain) v.n = held(v.n, e, 4), store_through(l, t, l.at);
        if (wide_int(t)) return;
        set_number(l.at, v.n);
    }
    bool is_text_store(const Lv& l, const Expr* lv) const {
        if (lv->kind != ExprKind::Deref) return false;
        const Type* ptr = lv->a->ty;
        return said(l.type, l.level - 1, ptr).kind == Ptr::Terminated && l.type && usize(l.level - 1) < l.type->levels.size();
    }

    Val step(const Expr* e) {
        begin(e);
        const Lv l = lvalue(e->a);
        Val v, out;
        const Type* t = e->a->ty;
        // Counting a variable does not say again what its type can hold.
        if (t->is_integer() && !wide_int(t) && followed(l.at) && places[l.at].kind == Cell::Root) v.n = lin_var(num(l.at));
        else v = load(e->a, l);
        const bool post = e->kind == ExprKind::PostInc;
        if (t->is_ptr()) {
            Val old = v;
            move(v, e->a, lin(e->ival), unit_of(t), e->loc, false);
            v.p.obj = 0;
            store(e, e->a, l, v);
            // Safe C does not say where 'p++' was: write '*p' and count it up after.
            out = old;
            out.p.known &= old.p.kind != Ptr::Wide;
            out.p.obj = 0, out.p.base = old.p.kind == Ptr::Terminated ? 0 : old.p.base;
            end(e);
            return post ? out : load(e->a, l);
        }
        if (!t->is_integer()) return store_through(l, t, 0), end(e), out;
        if (e->a->kind == ExprKind::Deref && is_text_store(l, e->a))
            made_up(e->loc, SafeC::Terminator,
                    "'{}' is part of a string, and counting it up or down may end the string early or remove its end; assign a character", text(e->a));
        const Lin next = plus(v.n, e->ival);
        const bool exact = fits(next, t);
        v.n = exact ? next : unknown();
        if (exact && followed(l.at) && places[l.at].kind == Cell::Root) shift(num(l.at), e->ival);
        else store(e, e->a, l, v);
        const Lin now = followed(l.at) ? lin_var(num(l.at)) : any_value(e);
        if (!post) out.n = now;
        else out.n = exact && followed(l.at) ? plus(now, -e->ival) : any_value(e); // 'c--' that may wrap says nothing of c
        end(e);
        return out;
    }

    // _Take(lv) reads the pointer and leaves null there, with a count of 0.
    Val take(const Expr* e) {
        const Expr* lv = nullptr;
        auto look = [&](auto& self, const Stmt* s) -> void {
            if (!s || lv) return;
            if (s->kind == StmtKind::Decl && s->expr && s->expr->kind == ExprKind::Assign && s->expr->b->ty->is_ptr()) {
                const Expr* x = s->expr->b;
                if (x->kind == ExprKind::AddrOf) return void(lv = x->a);
                Expr* d = p.mk(ExprKind::Deref, x->ty->base, x->loc);
                d->a = const_cast<Expr*>(x);
                lv = d;
                return;
            }
            for (const Stmt* x : s->list()) self(self, x);
        };
        const Expr* body = bare(e);
        if (auto it = taken.find(e); it != taken.end()) lv = it->second;
        else if (body->kind == ExprKind::StmtExpr) look(look, body->body_stmt()), taken[e] = lv;
        if (!lv || !lv->ty->is_ptr()) return eval(e->a);
        const Lv l = lvalue(lv);
        Val v = load(lv, l);
        const Said s = l.at ? said_place(l.at) : said(l.type, l.level, lv->ty);
        if (s.count && lv->kind == ExprKind::Member) {
            const Expr* n = bare(s.count);
            if (n->kind != ExprKind::Int && !(n->kind == ExprKind::Var && p.strict_field_of(n->var).first))
                flat(e->loc, SafeC::CountChanged, "'_Take' of '{}' would lose its bounds: its length is not one field or a constant; "
                             "read the length into a local first", text(lv));
        }
        if (const StrictNote* n = p.strict_forge(e); n && n->by_address && s.count)
            flat(e->loc, SafeC::CountChanged,
                 "'_Take' of '{}' would lose its bounds: its length is read through the field's name; take the field itself", text(lv));
        hold(v, e);
        store_through(l, lv->ty, l.at);
        if (l.at) {
            forget_pointer(l.at);
            if (s.count && bare(s.count)->kind == ExprKind::Var)
                if (auto [sd, sym] = p.strict_field_of(bare(s.count)->var); sd)
                    if (const u32 n = field_named(places[l.at].up, sym); followed(n)) set(num(n), lin(0));
        }
        v.p.base = 0, v.p.obj = 0;
        // Safe C's prover does not carry the bounds of a pointer that keeps them next to it through '_Take'.
        if (v.p.kind == Ptr::Wide) v.p.known = false;
        return v;
    }
    UnorderedMap<const Expr*, const Expr*> taken;

    void init_list(const Expr* list, const Type* t, const StrictType* ann, u32 at) {
        const auto& xs = list->args();
        if (t->kind == TypeKind::Array) {
            const Type* el = t->base;
            for (const Expr* x : xs) {
                if (left_out(x)) continue;
                if (x->kind == ExprKind::InitList) {
                    init_list(x, el, ann, 0);
                    continue;
                }
                Val v = eval(x);
                if (!el->is_ptr()) continue;
                const Said s = said(ann, 0, el);
                Site site;
                if (s.count) site.bytes = times(length(s.count, {}), s.unit);
                give(v, s, el, x, x->loc.line ? x->loc : list->loc, Initial, site);
            }
            return;
        }
        if (!t->is_struct() || !t->sd) {
            for (const Expr* x : xs) eval(x);
            return;
        }
        const StructDef* sd = t->sd;
        Vec<Val> vals(sd->fields.size());
        Vec<u32> field_at(sd->fields.size());
        for (usize i = 0; i < sd->fields.size(); ++i) {
            const Field& fd = sd->fields[i];
            const Expr* x = i < xs.size() && !left_out(xs[i]) ? xs[i] : nullptr;
            const StrictDecl* d = p.strict_ann(sd, fd);
            field_at[i] = at ? child(at, Cell::Field, field_key(fd), sd, fd.ty) : 0;
            if (!x) {
                if (fd.ty->is_integer()) vals[i].n = lin(0), vals[i].n.written = true;
                if (fd.ty->is_ptr()) vals[i].p.kind = Ptr::Null;
                continue;
            }
            if (x->kind == ExprKind::InitList) {
                init_list(x, fd.ty, d ? &d->type : nullptr, field_at[i]);
                if (fd.ty->kind == TypeKind::Array && fd.ty->count < 0) vals[i].n = lin(i64(x->args().size()));
                continue;
            }
            vals[i] = eval(x);
            hold(vals[i], x);
        }
        const Scope in{0, nullptr, sd, &vals};
        if (!sd->fields.empty())
            if (const Field& fd = sd->fields.back(); fd.name && fd.ty->kind == TypeKind::Array && fd.ty->count < 0) {
                const usize i = sd->fields.size() - 1;
                const Expr* x = i < xs.size() && !left_out(xs[i]) ? xs[i] : nullptr;
                const i64 have = !x ? 0 : x->kind == ExprKind::InitList ? i64(x->args().size()) : max<i64>(x->ty->count, 0);
                const StrictDecl* d = p.strict_ann(sd, fd);
                const StrictNote* n = nullptr;
                if (d)
                    for (const StrictNote* q : d->type.array.notes)
                        if (q->kind == Ann::CountedBy || q->kind == Ann::SizedBy) n = q;
                const SrcLoc loc = x && x->loc.line ? x->loc : list->loc;
                if (!n && have)
                    flat(loc, SafeC::LengthUnknown,
                         "'{}' is given elements but has no length, so none could be read; declare one with '__counted_by(n)'", of_name(fd.name));
                if (n && !n->exprs.empty())
                    if (const Lin c = length(n->exprs[0], in); constant(c) && c.c != have * (n->kind == Ann::SizedBy ? fd.ty->base->size : 1))
                        flat(loc, SafeC::OutOfBounds, "'{}' is given {} elements here, and its count says {}", of_name(fd.name), have, c.c);
            }
        for (usize i = 0; i < sd->fields.size(); ++i) {
            const Field& fd = sd->fields[i];
            const Expr* x = i < xs.size() && !left_out(xs[i]) ? xs[i] : nullptr;
            if (!fd.ty->is_ptr() || !x) continue;
            const StrictDecl* d = p.strict_ann(sd, fd);
            const Said s = said(d ? &d->type : nullptr, 0, fd.ty);
            callback(vals[i].p, d ? &d->type : nullptr, fd.ty, x->loc.line ? x->loc : list->loc);
            Vec<const Var*> named;
            vars_in(s.count, named);
            for (const Var* v : named)
                for (usize j = 0; j < sd->fields.size() && j < xs.size(); ++j)
                    if (sd->fields[j].name == p.strict_field_of(v).second && !left_out(xs[j]) && impure(xs[j]))
                        flat(xs[j]->loc.line ? xs[j]->loc : list->loc, SafeC::CountChanged,
                             "the count '{}' is worked out by a call or a write here; put it in a local first", of_name(sd->fields[j].name));
            Site site;
            if (s.count) site.bytes = times(length(s.count, in), s.unit);
            give(vals[i], s, fd.ty, x, x->loc.line ? x->loc : list->loc, Initial, site);
        }
        if (at)
            for (usize i = 0; i < sd->fields.size(); ++i) {
                const Field& fd = sd->fields[i];
                if (!fd.name || !field_at[i]) continue;
                if (fd.ty->is_ptr()) set_pointer(field_at[i], vals[i].p);
                else if (fd.ty->is_struct() && vals[i].place && followed(vals[i].place)) copy_struct(field_at[i], vals[i].place);
            }
    }

    // ---- A pointer and its count

    // Assignments with nothing between them, which may replace a pointer and its count together.
    struct Run {
        Vec<const Expr*> parts;
    };
    Vec<Run> runs;
    UnorderedMap<const Expr*, Pair<u32, u32>> run_of; // the run, and the end of the group within it
    struct Pending {
        const Expr* until;
        Said s;
        Val v;
        u32 parent;
        SrcLoc loc;
        const Expr* src;
    };
    Vec<Pending> pending;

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
    static const StrictNote* count_note(const StrictType* t) {
        if (!t || t->levels.empty()) return nullptr;
        for (const StrictNote* n : t->levels[0].notes)
            if (n->kind == Ann::CountedBy || n->kind == Ann::CountedByOrNull || n->kind == Ann::SizedBy || n->kind == Ann::SizedByOrNull || n->kind == Ann::EndedBy)
                return n;
        return nullptr;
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
                const StrictDecl* d = p.strict_ann(w);
                const StrictNote* c = d ? count_note(&d->type) : nullptr;
                if (!c) return;
                Vec<const Var*> all;
                for (const Expr* e : c->exprs)
                    if (bare(e)->kind != ExprKind::Deref) vars_in(e, all);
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
    void begin(const Expr* e) {
        auto it = run_of.find(e);
        if (it == run_of.end()) return;
        const Named n = name_of(e->a);
        const Run& r = runs[it->second.first];
        // The first of its group: lengths read from here on are the old ones.
        for (const Expr* x : r.parts) {
            if (x == e) break;
            if (auto o = run_of.find(x); o != run_of.end() && o->second.second == it->second.second && same_object(name_of(x->a), n)) return;
        }
        const Group g = group(n);
        auto freeze = [&](u32 at, u32 which) {
            if (!at || !places[at].ty->is_ptr()) return;
            const Said s = said_place(at);
            if (!s.count) return;
            const Lin c = times(length(s.count, Scope{places[at].up}), s.unit);
            frozen.push_back({at, held(c, e, which % 8)});
        };
        if (n.sd) {
            const bool was = exchange(settled, false);
            const BoundsState keep = st;
            const Lv l = lvalue(n.base);
            st = keep, settled = was;
            for (u32 i = 0; i < g.syms.size(); ++i) freeze(field_named(l.at, g.syms[i]), i);
        } else {
            for (u32 i = 0; i < g.vars.size(); ++i) freeze(root(g.vars[i]), i);
        }
    }
    void postpone(const Expr* e, const Lv& l, const Said& s, Val& v) {
        if (v.p.kind == Ptr::Terminated || v.p.kind == Ptr::Unsafe) give(v, s, e->a->ty, e->b ? e->b : e->a, e->loc, Store, {});
        hold(v, e);
        auto [r, last] = run_of.find(e)->second;
        pending.push_back({runs[r].parts[last], s, v, l.at ? places[l.at].up : 0, e->loc, e->b ? e->b : e->a});
    }
    void end(const Expr* e) {
        auto it = run_of.find(e);
        if (it == run_of.end() || runs[it->second.first].parts[it->second.second] != e) return;
        frozen.clear();
        for (const Pending& x : pending) {
            if (x.until != e || x.v.p.kind == Ptr::Null || x.v.p.kind == Ptr::None) continue;
            holds(x.v.p, times(length(x.s.count, Scope{x.parent}), x.s.unit), x.src, x.loc, {});
        }
        erase_if(pending, [&](const Pending& x) { return x.until == e; });
    }

    // ---- Calls

    Pair<u32, u32> sink; // what snprintf is writing through, and the buffer it ends
    struct Callee {
        const Func* fn;
        const StrictFn* type = nullptr;
        bool pointer = false, system = false;
        StringView name;
    };
    Lin times_known(const Lin& a, const Lin& b) const { return constant(b) ? times(a, b.c) : constant(a) ? times(b, a.c) : unknown(); }

    Val call(const Expr* e) {
        return on_the_spot(std::ranges::none_of(e->args(), [&](const Expr* a) { return impure(a); }), [&] { return called(e); });
    }
    Val called(const Expr* e) {
        const Func* fn = e->fn;
        Val out;
        if (!fn) {
            eval(e->a);
            for (const Expr* a : e->args()) eval(a);
            wrote({});
            if (e->ty->is_integer()) out.n = any_value(e);
            return out;
        }
        if (wide_call(e)) return call_wide(e);
        Callee c{fn};
        c.name = interner().name(fn->name);
        const auto& args = e->args();
        if (Builtin::first(c.name) && !args.empty()) {
            Val v = eval(args[0]);
            for (usize i = 1; i < args.size(); ++i) eval(args[i]);
            wrote({});
            return v;
        }
        c.pointer = fn->dispatcher;
        c.system = !c.pointer && (fn->runtime || !fn->loc.line || p.strict_declared_outside(fn->loc.line));
        Vec<Val> vals;
        for (usize i = 0; i < args.size(); ++i) {
            vals.push_back(eval(args[i]));
            for (usize k = i + 1; k < args.size(); ++k)
                if (impure(args[k])) {
                    hold(vals.back(), args[i]);
                    break;
                }
        }
        // Another argument may run first and change what this one reads.
        for (usize i = 0; i < args.size(); ++i)
            for (usize k = 0; k < args.size(); ++k)
                if (i != k && impure(args[k]) && collide(args[i], args[k])) {
                    if (args[i]->ty->is_integer()) vals[i].n = lin_var(slot(Known::Hold, args[i], 7, args[i]->ty)), kill(vals[i].n.t[0].v);
                    vals[i].p.known = false;
                    break;
                }
        if (c.pointer) {
            if (const Ptr& fp = vals[fn->fp_id].p; fp.type) c.type = fp.type->fn;
        } else if (const StrictDecl* d = p.strict_ann(fn)) {
            c.type = d->type.fn;
        }
        // The arguments as the annotations number them.
        Vec<Lin> numbers;
        Vec<u32> where;
        for (usize k = fn->hidden; k < args.size(); ++k)
            if (!(c.pointer && k == fn->fp_id)) numbers.push_back(vals[k].n), where.push_back(u32(k));
        const Scope in{0, &numbers};
        const String callee = c.pointer ? String("this function") : String(c.name);

        for (usize i = 0; i < where.size(); ++i) {
            const Expr* a = args[where[i]];
            const Type* t = where[i] < fn->ty->params.size() ? fn->ty->params[where[i]] : nullptr;
            const SrcLoc loc = a->loc.line ? a->loc : e->loc;
            if (!t || !t->is_ptr()) continue;
            const StrictType* pt = c.type && i < c.type->params.size() ? &c.type->params[i] : nullptr;
            if (t->base->kind == TypeKind::Func) {
                callback(vals[where[i]].p, pt, t, loc);
                continue;
            }
            Said s = param_said(c, pt, i, t);
            Site site;
            site.callee = callee, site.library = c.system;
            if (s.count) site.bytes = times(length(s.count, in), s.unit);
            if (const Libc::Fn* lib = c.system ? Libc::find(c.name) : nullptr; lib && !(pt && !pt->levels.empty() && read(pt->levels[0], t).kind != Ptr::None))
                for (const Libc::Size& z : lib->sizes)
                    if (z.ptr >= 0 && usize(z.ptr) == i && usize(z.size) < numbers.size()) {
                        s.kind = Ptr::Wide, s.count = a;
                        site.bytes = z.times >= 0 && usize(z.times) < numbers.size() ? times_known(numbers[usize(z.size)], numbers[usize(z.times)]) : numbers[usize(z.size)];
                    }
            if (s.kind == Ptr::Unsafe && (c.name == "free" || (vals[where[i]].p.kind == Ptr::Terminated && Libc::has(c.name, Libc::TakesStrings)))) continue;
            if (s.kind == Ptr::Unsafe && vals[where[i]].p.kind == Ptr::Terminated && !vals[where[i]].p.literal) {
                flat(loc, SafeC::Terminator,
                     "'{}' is a string, and '{}' would read it with no limit; use a function that takes a string", text(a), callee);
                continue;
            }
            if (c.system && c.name == "free") continue;
            if (nested_mismatch(bare(a), said(pt, 1, t->base), t)) {
                flat(loc, SafeC::LengthUnknown, "'{}' keeps bounds next to its pointer, and '{}' would store a pointer without them; "
                          "declare it with the annotation the parameter has", text(bare(a)->a), callee);
                continue;
            }
            if (c.system && Libc::has(c.name, Libc::WantsEnd) && vals[where[i]].p.kind == Ptr::Wide && !vals[where[i]].p.literal) {
                flat(loc, SafeC::UncheckedCall,
                     "'{}' reads until a terminator, and '{}' is a buffer that need not have one: use 'memcmp' to compare the start of a buffer", callee, text(a));
                continue;
            }
            if (c.system && Libc::has(c.name, Libc::StopsAtEnd) && !other_end(vals[where[i]].p)
                && (vals[where[i]].p.kind == Ptr::Terminated || vals[where[i]].p.ended)) continue;
            if (s.kind == Ptr::Terminated && vals[where[i]].p.kind == Ptr::Wide && !vals[where[i]].p.literal) as_string(e, c, where, i, vals[where[i]].p, loc);
            give(vals[where[i]], s, t, a, loc, Argument, site);
        }
        if (Libc::has(c.name, Libc::TakesCharacter) && !numbers.empty() && proven
            && !(proves(plus(lin(-1), numbers[0], -1)) && proves(plus(numbers[0], -255))))
            unproven(args[where[0]]->loc.line ? args[where[0]]->loc : e->loc, SafeC::NotProven,
                     "cannot prove that the argument of '{}' is EOF or the value of an unsigned char (-1 to 255); "
                     "pass '(unsigned char)' of it", callee);
        if (!c.pointer) precondition(e, fn, in);
        if (c.name == "__ftl_sink_open" && vals.size() > 2) {
            const Ptr& b = vals[1].p;
            holds(b, numbers[2], args[1], args[1]->loc, {unknown(), "snprintf"});
            written_by_call(b);
            sink = {vals[0].p.local, b.known && b.base && is_const(b.off, 0) && proves(plus(lin(1), numbers[2], -1)) ? b.base : 0};
        }

        if (c.name.ends_with("scanf"))
            for (const Expr* a : args)
                if (const Expr* s = bare(a); s->kind == ExprKind::AddrOf && s->a->kind == ExprKind::Str) {
                    if (reads_without_end(p.lx_.strings[usize(s->a->ival)]))
                        flat(e->loc, SafeC::FormatString,
                             "{} with no width can write past the end of the buffer; write the width, as in {} for 16 bytes", "'%s' or '%['", "'%15s'");
                    break;
                }

        called_out(c, args, vals, where);
        if (stops_here(fn)) st.live = false;
        return result(e, c, vals, where, numbers, in);
    }
    // What a call may have changed. This is Safe C's rule: the C library functions strict_libc.h names write nothing, or
    // only what their arguments point to; any other call, whatever it promises, and any call in '__unsafe' code writes anything.
    void called_out(const Callee& c, const Vec<Expr*>& args, const Vec<Val>& vals, const Vec<u32>& where) {
        const bool nothing = c.system && Libc::has(c.name, Libc::WritesNothing);
        for (u32 q = 1; q < places.size(); ++q) {
            if (u32 v = nothing ? 0 : made(Known::Len, q, 0)) kill(v);
            // 'errno' may be what a pointer points to, and every call may write it.
            if (u32 v = places[q].kind == Cell::Deref ? made(Known::Num, q, 0) : 0) kill(v);
        }
        if (quiet || !(nothing || (c.system && Libc::has(c.name, Libc::WritesArguments)))) return wrote({});
        for (usize i = 0; !nothing && i < where.size(); ++i) {
            const Type* t = args[where[i]]->ty;
            if (!t->is_ptr() || to_const(t)) continue;
            written_by_call(vals[where[i]].p, holds_pointer(t->base) || opaque_file(t)); // a FILE holds no text of the program
        }
    }
    static bool reads_without_end(StringView s) {
        for (usize i = 0; i + 1 < s.size(); ++i) {
            if (s[i] != '%') continue;
            if (s[++i] == '%' || s[i] == '*' || (s[i] >= '0' && s[i] <= '9')) continue;
            while (i < s.size() && contains(StringView("hlLjztqm"), s[i])) ++i;
            if (i < s.size() && (s[i] == 's' || s[i] == '[' || s[i] == 'S')) return true;
        }
        return false;
    }
    static bool opaque_file(const Type* t) {
        static constexpr StringView names[] = {"FILE", "_IO_FILE", "__sFILE", "__ftl_FILE"};
        return t->base->sd && contains(names, interner().name(t->base->sd->name));
    }
    static bool holds_pointer(const Type* t) {
        while (t->kind == TypeKind::Array) t = t->base;
        return t->sd && !t->sd->is_union && any_of(t->sd->fields, [](const Field& x) { return x.ty->is_ptr() || holds_pointer(x.ty); });
    }
    void written_by_call(const Ptr& v, bool no_text = false) {
        const Var* var = var_of(v.local);
        for (u32 q = 1; q < places.size(); ++q)
            if (v.base == q || (v.local && under(q, v.local))) {
                if (places[q].ty && places[q].ty->is_integer())
                    if (u32 k = made(Known::Num, q, 0)) kill(k);
                erase_if(st.zeros, [&](const Zero& z) { return z.base == q; });
                if (u32 k = made(Known::Len, q, 0)) kill(k);
            }
        if (v.local && var && !var->global) return;
        Writer w;
        w.through = &v, w.no_text = no_text;
        wrote(w);
    }
    Said param_said(const Callee& c, const StrictType* pt, usize i, const Type* t) const {
        Said s = said(pt, 0, t);
        if (!pt && c.system && t->base->kind == TypeKind::Char && c.name == "free") s.kind = Ptr::None;
        const StrictFn* fn = c.type;
        const Var* v = fn && i < fn->vars.size() ? fn->vars[i] : !c.pointer && i + c.fn->hidden < c.fn->params.size() ? c.fn->params[i + c.fn->hidden] : nullptr;
        if (v && s.kind == Ptr::Single && !s.single_written)
            if (auto it = p.strict_.array_params.find(v); it != p.strict_.array_params.end())
                s.kind = Ptr::Wide, s.count = it->second, s.unit = unit_of(t);
        return s;
    }
    // ---- A buffer passed as a string: its terminator is looked for before the call,
    // so nothing may keep the pointer, or change the buffer, after that.

    // i counts from the first parameter in the source.
    bool only_for_call(const Func* fn, u32 i, Vec<Pair<const Func*, u32>>& seen) const {
        if (const StrictType* t = p.strict_param(fn, i); t && any_of(t->levels, [](const StrictLevel& l) { return l.has(Ann::Noescape); })) return true;
        const StringView n = interner().name(fn->name);
        if (Libc::has(n, Libc::KeepsString)) return false;
        if (Libc::has(n, Libc::ReadsString) || fn->runtime || p.strict_declared_outside(fn->loc.line)) return true;
        auto it = p.strict_.string_uses.find(fn);
        if (it == p.strict_.string_uses.end() || i >= it->second.size() || it->second[i].kept) return false;
        // Functions that only pass it around in a circle never store it.
        if (contains(seen, Pair<const Func*, u32>{fn, i})) return true;
        seen.push_back({fn, i});
        return none_of(it->second[i].passed, [&](const auto& x) { return !only_for_call(x.first, x.second, seen); });
    }

    // How this body uses one of its string parameters.
    struct UseOf {
        const StrictBounds& b;
        const Var* v;
        StrictTables::StringUse out{};
        UnorderedSet<const Var*> printed{}; // temporaries printf reads a string from

        bool is_it(const Expr* e) const {
            while (e->kind == ExprKind::Cast && e->ty->is_ptr() && e->a->ty->is_ptr() && e->ty->base->size == 1) e = e->a;
            return e->kind == ExprKind::Var && e->var == v;
        }
        void find_printed(const Expr* e) {
            if (!e) return;
            if (e->kind == ExprKind::Call && e->fn && interner().name(e->fn->name).starts_with("__ftl_put_"))
                for (const Expr* a : e->args())
                    if (a->kind == ExprKind::Var && a->var->is_temp) printed.insert(a->var);
            find_printed(e->a), find_printed(e->b), find_printed(e->third());
            for (const Expr* a : e->args()) find_printed(a);
        }
        void tested(const Expr* e) { if (e && !(bare(e)->kind == ExprKind::Var && bare(e)->var == v)) walk(e); }
        void walk(const Expr* e, bool read = true) {
            if (!e || out.kept) return;
            switch (e->kind) {
                case ExprKind::Var: if (e->var == v) out.kept = true; return;
                case ExprKind::Deref: {
                    const Expr* add = index_of(e);
                    const bool index = add && add->loc.line == e->loc.line && add->loc.col == e->loc.col;
                    const Expr* base = index ? add->a : e->a;
                    if (index) walk(add->b);
                    if (!read || !is_it(base)) walk(base);
                    return;
                }
                case ExprKind::AddrOf:
                case ExprKind::PreInc:
                case ExprKind::PostInc: return walk(e->a, false);
                case ExprKind::Member: return walk(e->a, read);
                case ExprKind::Assign:
                    if (!(e->a->kind == ExprKind::Var && printed.contains(e->a->var) && is_it(e->b))) walk(e->b);
                    return walk(e->a, false);
                case ExprKind::Eq:
                case ExprKind::Ne:
                case ExprKind::Lt:
                case ExprKind::Le:
                case ExprKind::Gt:
                case ExprKind::Ge:
                case ExprKind::LogAnd:
                case ExprKind::LogOr: return tested(e->a), tested(e->b);
                case ExprKind::LogNot: return tested(e->a);
                case ExprKind::Cond: return tested(e->a), walk(e->b), walk(e->c);
                case ExprKind::Call: {
                    walk(e->a);
                    const auto& args = e->args();
                    for (u32 i = 0; i < args.size(); ++i) {
                        if (!is_it(args[i])) { walk(args[i]); continue; }
                        if (!e->fn || e->fn->dispatcher) out.kept = true;
                        else if (i < e->fn->ty->params.size()) out.passed.push_back({e->fn, i - e->fn->hidden});
                        else out.kept |= !Libc::has(interner().name(e->fn->name), Libc::Prints);
                    }
                    return;
                }
                default: break;
            }
            walk(e->a), walk(e->b), walk(e->third());
            for (const Expr* a : e->args()) walk(a);
            walk(e->body_stmt());
        }
        void walk(const Stmt* s) {
            if (!s || out.kept) return;
            find_printed(s->expr), find_printed(s->step_expr());
            const bool tests = s->kind == StmtKind::If || s->kind == StmtKind::While || s->kind == StmtKind::DoWhile || s->kind == StmtKind::For;
            tests ? tested(s->expr) : walk(s->expr);
            walk(s->init), walk(s->body), walk(s->else_stmt()), walk(s->step_expr());
            for (const Stmt* x : s->list()) walk(x);
        }
    };
    void note_string_uses(const Stmt* body) {
        Vec<StrictTables::StringUse> uses;
        for (usize i = f->hidden; i < f->params.size(); ++i) {
            const Var* v = f->params[i];
            UseOf u{*this, v};
            if (v->ty->is_ptr() && v->ty->base->size == 1) u.walk(body);
            else u.out.kept = true;
            uses.push_back(std::move(u.out));
        }
        p.strict_.string_uses[f] = std::move(uses);
    }

    // The variable a pointer expression starts from.
    static const Var* starts_from(const Expr* e, bool through = false) {
        for (;;) {
            e = bare(e);
            if (e->kind == ExprKind::Var) return e->var;
            if ((e->kind == ExprKind::Add || e->kind == ExprKind::Sub) && e->ty->is_ptr()) e = e->a->ty->is_ptr() ? e->a : e->b;
            else if (e->kind == ExprKind::AddrOf || (through && (e->kind == ExprKind::Member || e->kind == ExprKind::Deref))) e = e->a;
            else return nullptr;
        }
    }
    static bool holds_writable(const Type* t, int depth = 0) {
        while (t->kind == TypeKind::Array) t = t->base;
        return t->sd && depth < 8 && any_of(t->sd->fields, [&](const Field& x) {
            const Type* q = x.ty;
            while (q->kind == TypeKind::Array) q = q->base;
            return q->is_ptr() ? !to_const(q) && q->base->kind != TypeKind::Func : holds_writable(q, depth + 1);
        });
    }
    static bool calls_ours(const StrictBounds& b, const Expr* e) {
        if (!e) return false;
        if (e->kind == ExprKind::Call && (!e->fn || e->fn->dispatcher || !(e->fn->runtime || b.p.strict_declared_outside(e->fn->loc.line)))) return true;
        return calls_ours(b, e->a) || calls_ours(b, e->b) || calls_ours(b, e->third())
            || any_of(e->args(), [&](const Expr* x) { return calls_ours(b, x); });
    }
    bool owned(const StrictType* t) const { return t && !t->levels.empty() && t->levels[0].has(Ann::Owned); }
    bool owner(const Var* v) const {
        const StrictDecl* d = v->global ? nullptr : p.strict_ann(v);
        return d && owned(&d->type);
    }
    void as_string(const Expr* e, const Callee& c, const Vec<u32>& where, usize i, const Ptr& x, SrcLoc loc) {
        const auto& args = e->args();
        const Expr* src = args[where[i]];
        Vec<Pair<const Func*, u32>> seen;
        if (!c.pointer && !only_for_call(c.fn, u32(i), seen)) {
            const Var* param = where[i] < c.fn->params.size() ? c.fn->params[where[i]] : c.type && i < c.type->vars.size() ? c.type->vars[i] : nullptr;
            const String name = param && param->name ? of_name(param->name) : "parameter " + std::to_string(i + 1);
            made_up(loc, SafeC::Terminator, "'{}' may keep the pointer to '{}', and a later write to the buffer could erase its terminator; "
                      "annotate '{}' '_Noescape', or pass a string", name, text(src), name);
        }
        const Var* buf = starts_from(src);
        const bool local = buf && !buf->global && !is_param(buf) && buf->ty->kind == TypeKind::Array;
        const Var* in = var_of(x.local);
        // No global leads to it, so only the arguments do.
        const bool ours = local || (in && !in->global) || x.mem == Mem::Alloc || (buf && owner(buf));
        const StrictType* ret = c.type ? &c.type->ret : nullptr;
        const bool lasting = ret && !ret->levels.empty()
            && (ret->levels[0].has(Ann::Owned) || ret->levels[0].has(Ann::Static) || ret->levels[0].has(Ann::Unchecked));
        if (c.system) {
            if (e->ty->is_ptr() && e->ty->base->kind == TypeKind::Char && !Libc::has(c.name, Libc::OtherResult))
                made_up(loc, SafeC::Terminator,
                        "what '{}' returns points into '{}', which can still be changed, so it is not a string; search a string instead",
                     c.name, text(src));
        } else if (!lasting && (e->ty->is_struct() || (e->ty->is_ptr() && said(ret, 0, e->ty).kind == Ptr::Terminated))) {
            bool first = true;
            for (usize k = 0; k < i; ++k) {
                const Type* t = args[where[k]]->ty;
                const StrictType* pt = c.type && k < c.type->params.size() ? &c.type->params[k] : nullptr;
                const bool apart = pt && !pt->levels.empty()
                    && (pt->levels[0].has(Ann::Owned) || pt->levels[0].has(Ann::Static) || pt->levels[0].has(Ann::Unchecked));
                first &= !(t->is_struct() || (t->is_ptr() && !apart));
            }
            if (first)
                made_up(loc, SafeC::Terminator,
                        "the result may be a string inside '{}', which can still be changed; pass a string, or copy it first", text(src));
        }
        for (usize k = 0; k < where.size(); ++k) {
            if (k == i) continue;
            const Expr* o = args[where[k]];
            const SrcLoc at = o->loc.line ? o->loc : e->loc;
            Effects fx;
            effects(o, fx);
            const bool sets = fx.mem_write || !fx.field_writes.empty() || any_of(fx.writes, [](const Var* v) { return !v->is_temp; });
            if (sets || (!ours && calls_ours(*this, o))) made_up(at, SafeC::Terminator,
                                                                 "'{}' could change '{}' after its terminator was found; do it before the call", text(o), text(src));
            const Type* ot = o->ty;
            const Type* rt = ot->is_ptr() ? ot->base : ot;
            if (!opaque_struct(rt) && holds_writable(rt)) {
                const StrictLevel* rec = rt->sd ? p.strict_ann(rt->sd) : nullptr;
                const Var* root = starts_from(o, true);
                if ((rec && rec->has(Ann::View)) || (root && root == starts_from(src, true))) {
                    made_up(at, SafeC::Terminator,
                            "'{}' holds a pointer that could change '{}' after its terminator was found; pass a string, or drop the writable pointer",
                         text(o), text(src));
                    continue;
                }
            }
            const Type* to = where[k] < c.fn->ty->params.size() && c.fn->ty->params[where[k]]->is_ptr() ? c.fn->ty->params[where[k]] : ot->is_ptr() ? ot : nullptr;
            if (!to || to_const(to) || to->base->kind == TypeKind::Func) continue;
            const bool bytes = to->base->kind == TypeKind::Char || (c.system && to->base->kind == TypeKind::Void);
            const Var* other = starts_from(o);
            const bool arrays = other && buf && other->ty->kind == TypeKind::Array && buf->ty->kind == TypeKind::Array;
            const bool apart = other && buf && other != buf
                && (arrays || (local && is_param(other)) || (other->ty->kind == TypeKind::Array && !other->global && is_param(buf)) || owner(buf) || owner(other));
            if (bytes && !apart) made_up(at, SafeC::Terminator,
                                         "'{}' could change '{}' after its terminator was found; pass a string, or a local array no other argument reaches", text(o), text(src));
        }
        if (!c.system && !ours)
            made_up(loc, SafeC::Terminator,
                    "'{}' could change '{}' after its terminator was found, as it is not a local array; pass a string", c.pointer ? String("this function") : String(c.name), text(src));
    }
    bool opaque_struct(const Type* t) const { return !t->sd || !t->sd->def_pos || p.strict_declared_outside(p.toks_[t->sd->def_pos].line); }
    // '&local' where the callee stores a pointer: a local pointer keeps its bounds beside it.
    // inner: what the destination says of the pointer it points to.
    bool nested_mismatch(const Expr* a, const Said& inner, const Type* t) const {
        if (a->kind != ExprKind::AddrOf || a->a->kind != ExprKind::Var || !a->a->ty->is_ptr() || !t->base->is_ptr()) return false;
        const Var* var = a->a->var;
        if (var->global || is_param(var) || a->a->ty->base->kind == TypeKind::Func || opaque(a->a->ty->base)) return false;
        const StrictDecl* d = p.strict_ann(var);
        if (d && !d->type.levels.empty() && read(d->type.levels[0], a->a->ty).kind != Ptr::None) return false;
        if (auto it = var_kinds.find(var); it != var_kinds.end() && it->second == Ptr::Terminated) return false;
        return inner.kind == Ptr::Terminated || inner.kind == Ptr::Unsafe || inner.kind == Ptr::Single;
    }

    Val result(const Expr* e, const Callee& c, const Vec<Val>& vals, const Vec<u32>& where, const Vec<Lin>& numbers, const Scope& in) {
        Val v;
        const Type* t = e->ty;
        if (t->is_integer()) {
            if (c.system && Libc::has(c.name, Libc::ReturnsLength) && !where.empty()) {
                const Ptr& s = vals[where[0]].p;
                if (s.kind == Ptr::Terminated && s.base && is_const(s.off, 0)) return v.n = lin_var(ranged(id(Known::Len, s.base))), v;
            }
            v.n = any_value(e);
            if (!c.system) return v;
            if (c.name == "__ftl_sink_close" && sink.second && sink.first == vals[0].p.local) st.zeros.push_back({sink.second, 0, v.n.t[0].v});
            if (Libc::has(c.name, Libc::ReturnsCharacter)) learn(plus(v.n, -255)), learn(plus(lin(-1), v.n, -1));
            if (const Libc::Fn* lib = Libc::find(c.name); lib && lib->most >= 0 && numbers.size() > usize(lib->most))
                learn(minus(v.n, numbers[usize(lib->most)])), learn(plus(lin(-1), v.n, -1));
            if (Libc::has(c.name, Libc::Terminates) && !where.empty() && numbers.size() > 1) {
                const Ptr& s = vals[where[0]].p;
                if (s.known && s.base && is_const(s.off, 0) && proves(plus(lin(1), numbers[1], -1))) st.zeros.push_back({s.base, 0, v.n.t[0].v});
            }
            return v;
        }
        if (!t->is_ptr() || t->base->kind == TypeKind::Func) return v;
        const StrictType* rt = c.type ? &c.type->ret : nullptr;
        Said s = said(rt, 0, t);
        // The C library's own headers don't say it, the standard does: these return a string or null.
        if (c.system && s.kind == Ptr::Single && t->base->kind == TypeKind::Char && Libc::has(c.name, Libc::ReturnsString)) s.kind = Ptr::Terminated;
        // From inside the string they were given to the same terminator.
        if (c.system && s.kind == Ptr::Single && !where.empty() && Libc::has(c.name, Libc::ReturnsInside) && vals[where[0]].p.kind == Ptr::Terminated) s.kind = Ptr::Terminated;
        v.p = declared(s, t, in, 0);
        v.p.type = rt, v.p.level = 0;
        if (c.pointer) return v;
        Lin size = unknown();
        const Libc::Fn* lib = c.system ? Libc::find(c.name) : nullptr;
        const auto sized = [&](int bytes, int times) {
            const auto arg = [&](int k) { return usize(k) < numbers.size() ? numbers[usize(k)] : unknown(); };
            size = times < 0 ? arg(bytes) : times_known(arg(bytes), arg(times));
        };
        if (const auto [a, b] = c.fn ? p.strict_alloc_size(c.fn) : Pair<int, int>{}; a > 0 && s.kind == Ptr::Single) sized(a - 1, b - 1);
        else if (lib && lib->made.size >= 0) sized(lib->made.size, lib->made.times);
        else if (c.system && c.name == "__ftl_alloc") size = vla_size(e, numbers);
        else return v;
        v.p.kind = Ptr::Wide, v.p.counted = true, v.p.off = lin(0), v.p.cnt = size, v.p.known = size.ok;
        v.p.mem = lib && !Libc::new_memory(c.name) ? Mem::Any : Mem::Alloc;
        v.p.from = expr_ids.try_emplace(e, u32(expr_ids.size())).first->second + 1;
        return v;
    }
    // A variable-length array: its size is what the program asked for, or the allocation fails.
    Lin vla_size(const Expr* e, const Vec<Lin>& numbers) {
        const Expr* a = e->args().empty() ? nullptr : bare64(e->args()[0]);
        if (a && a->kind == ExprKind::Mul && a->b->kind == ExprKind::Int) {
            const bool was = exchange(settled, false);
            const Lin n = eval(a->a).n;
            settled = was;
            return times(n, a->b->ival);
        }
        return numbers.empty() ? unknown() : numbers[0];
    }

    // ---- _Pre

    // Calls fn(l) for each 'l <= 0' the condition is made of.
    template <class F>
    void atoms(const Expr* e, const Scope& in, F&& fn) {
        e = bare(e);
        if (e->kind == ExprKind::LogAnd) return atoms(e->a, in, fn), atoms(e->b, in, fn);
        Scope whole = in;
        whole.plain = true;
        const Lin a = e->a ? length(e->a, whole) : unknown(), b = e->b ? length(e->b, whole) : unknown();
        switch (e->kind) {
            case ExprKind::Lt: return fn(plus(minus(a, b), 1), e);
            case ExprKind::Le: return fn(minus(a, b), e);
            case ExprKind::Gt: return fn(plus(minus(b, a), 1), e);
            case ExprKind::Ge: return fn(minus(b, a), e);
            case ExprKind::Eq: return fn(minus(a, b), e), fn(minus(b, a), e);
            default: return;
        }
    }
    void precondition(const Expr* e, const Func* fn, const Scope& in) {
        const StrictDecl* d = p.strict_ann(fn);
        if (!d || !d->own.has(Ann::Pre)) return;
        for (const StrictNote* n : d->own.notes) {
            if (n->kind != Ann::Pre || n->exprs.empty()) continue;
            bool failed = false;
            atoms(n->exprs[0], in, [&](const Lin& l, const Expr* what) {
                if (failed || proves(l)) return;
                failed = true;
                unproven(e->loc, SafeC::NotProven,
                         "cannot prove '{}', which '{}' requires of every caller; test it before the call", text(what), of_name(fn->name));
            });
        }
    }

    // ---- Statements

    void stmt(const Stmt* s) {
        if (!s) return;
        const bool covered = p.strict_in_unsafe(s);
        quiet += covered;
        run(s);
        quiet -= covered;
        if (!nested) sweep();
    }
    // The values of expressions that are over: nothing asks for them again.
    void sweep() {
        auto over = [&](u32 v) {
            const Known::Kind k = known[v].kind;
            if (k != Known::Tmp && k != Known::Hold && k != Known::Spare) return false;
            for (const Zero& z : st.zeros)
                if (z.pos == v || z.cond == v) return false;
            for (const Choice& c : switches)
                if (contains_term(c.on, v)) return false;
            for (const Frozen& x : frozen)
                if (contains_term(x.cnt, v)) return false;
            for (const Pending& x : pending)
                if (contains_term(x.v.p.off, v) || contains_term(x.v.p.cnt, v)) return false;
            return true;
        };
        // Only what was made since the last time, or is still said something of, can be left.
        for (u32 v = 1; v < known.size(); ++v)
            if (!known[v].uses.empty() && over(v)) drop_all(v);
        erase_if(st.limits, [&](const Limit& x) { return over(x.v); });
        erase_if(st.facts, [&](const Fact& x) { return over(x.x) || over(x.y); });
        erase_if(st.nonzero, over);
    }

    // What was known at the head of a loop so far, also from earlier rounds of the loops around it.
    UnorderedMap<const Stmt*, BoundsState> heads;
    void loop(const Stmt* of, const Expr* cond, const Stmt* body, const Expr* step, bool test_first) {
        BoundsState head = joined(heads.try_emplace(of, dead()).first->second, st);
        const bool report = exchange(settled, false);
        BoundsState out;
        auto round = [&] {
            out = dead();
            BoundsState again = dead(), no = dead();
            if (test_first && cond) test(cond, no), join(out, no);
            breaks.push_back(&out), continues.push_back(&again);
            stmt(body);
            breaks.pop_back(), continues.pop_back();
            join(st, again);
            if (!test_first && cond) test(cond, no), join(out, no);
            at_spot(step);
            if (!nested) sweep();
        };
        const UnorderedMap<const Expr*, u32> at_entry = visits;
        for (int i = 0;; ++i) {
            st = head;
            visits = at_entry;
            round();
            BoundsState next = widened(head, st);
            if (same_state(next, head)) break;
            head = std::move(next);
            if (i > 60) {
                // Give up on what still changes: a state with no facts is always right.
                head.limits.clear(), head.facts.clear(), head.nonzero.clear(), head.zeros.clear(), head.ptrs.clear();
            }
            if (i > 62) break;
        }
        settled = report;
        heads[of] = head;
        if (report) {
            st = head;
            visits = at_entry;
            round();
        }
        st = std::move(out);
    }

    Vec<i64> passed; // labels before here: going to one is a loop
    void arrive(i64 label) {
        BoundsState& at = labels.try_emplace(label, dead()).first->second;
        BoundsState next = pass > 3 || contains(passed, label) ? widened(at, st) : joined(at, st);
        // What still changes is given up on: a state with no facts is always right.
        if (pass > 12 && !same_state(next, at)) next = {};
        if (!same_state(next, at)) at = std::move(next), changed = true;
    }

    void run(const Stmt* s) {
        switch (s->kind) {
            case StmtKind::Block: {
                // The parser wraps the variables of one declaration in a block of their own.
                const bool group = !s->list().empty() && none_of(s->list(), [](const Stmt* x) { return x->kind != StmtKind::Decl; });
                if (!group) scopes.push_back({});
                for (const Stmt* x : s->list()) stmt(x);
                if (!group) scopes.pop_back();
                return;
            }
            case StmtKind::Expr:
                return void(at_spot(s->expr));
            case StmtKind::Decl: return declare(s);
            case StmtKind::If: {
                stmt(s->init);
                BoundsState no;
                test(s->expr, no);
                stmt(s->body);
                BoundsState yes = exchange(st, std::move(no));
                stmt(s->else_stmt());
                join(st, yes);
                return;
            }
            case StmtKind::While: return stmt(s->init), loop(s, s->expr, s->body, nullptr, true);
            case StmtKind::DoWhile: return loop(s, s->expr, s->body, nullptr, false);
            case StmtKind::For: return stmt(s->init), loop(s, s->expr, s->body, s->step_expr(), true);
            case StmtKind::Return: {
                Val v = eval(s->expr);
                const Type* t = f->ty->base;
                if (s->expr && t && t->is_ptr() && s->expr->ty->is_ptr()) {
                    const StrictType* want = p.strict_return(f);
                    const Said said_so = said(want, 0, t);
                    Site site;
                    if (said_so.count) site.bytes = times(length(said_so.count, {}), said_so.unit);
                    give(v, said_so, t, s->expr, s->expr->loc.line ? s->expr->loc : s->loc, Result, site);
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
                keeping = true;
                Val on = eval(s->expr);
                keeping = false;
                // Not copied: 'in' is about the value as it is here, and a copy would say more of it than Safe C knows.
                const BoundsState in = st;
                BoundsState out = dead();
                st.live = false;
                breaks.push_back(&out), switches.push_back({&in, on.n});
                stmt(s->body);
                breaks.pop_back(), switches.pop_back();
                join(st, out);
                if (none_of(s->list(), [](const Stmt* x) { return x->is_default; })) join(st, in);
                return;
            }
            case StmtKind::Case: {
                if (switches.empty()) return;
                BoundsState before = exchange(st, *switches.back().in);
                if (!s->is_default && switches.back().on.ok && s->case_hi() == s->case_value) { // not of a range of cases
                    learn(plus(switches.back().on, -s->case_hi()));
                    learn(plus(lin(s->case_value), switches.back().on, -1));
                }
                join(st, before);
                return;
            }
            case StmtKind::Goto:
                if (s->expr) {
                    eval(s->expr);
                    for (i64 l : all_labels) arrive(l);
                } else {
                    arrive(s->label);
                }
                st.live = false;
                return;
            case StmtKind::Label:
                arrive(s->label);
                passed.push_back(s->label);
                st = labels.find(s->label)->second;
                return;
            case StmtKind::Try:
                for (const Stmt* x : s->list()) stmt(x);
                return stmt(s->body);
            case StmtKind::Empty: return;
        }
    }

    void declare(const Stmt* s) {
        const Var* v = s->var;
        if (!v) return void(eval(s->expr));
        const u32 at = root(v);
        forget_inside(at);
        same_scope(v);
        if (!s->expr) return;
        if (s->expr->kind == ExprKind::InitList) return init_list(s->expr, v->ty, places[at].type, at);
        const Expr* e = s->expr;
        if (v->ty->is_ptr() && e->kind == ExprKind::Assign && e->a->kind == ExprKind::Var && e->a->var == v) return declare_pointer(e, v, at);
        eval(e);
    }
    Vec<Vec<const Var*>> scopes;
    // A count is assigned with its pointer, so both live in one block.
    void same_scope(const Var* v) {
        const StrictDecl* d = p.strict_ann(v);
        Vec<const Var*> in;
        if (const StrictNote* n = d ? count_note(&d->type) : nullptr)
            for (const Expr* e : n->exprs) vars_in(e, in);
        for (const Var* w : in)
            if (!w->global && !p.strict_field_of(w).first && (scopes.empty() || !contains(scopes.back(), w)))
                flat(d->loc, SafeC::LengthUnknown,
                     "the length of '{}' is '{}', which is not declared in the same block; copy it into a local next to '{}'",
                     of_name(v->name), of_name(w->name), of_name(v->name));
        if (!scopes.empty()) scopes.back().push_back(v);
    }
    // A local that says nothing of its own takes the kind of what it starts with.
    void declare_pointer(const Expr* e, const Var* v, u32 at) {
        ++visits[e];
        const bool kept = exchange(keeping, true);
        Val x = eval(e->b);
        keeping = kept;
        const StrictDecl* d = p.strict_ann(v);
        const bool says = d && !d->type.levels.empty() && read(d->type.levels[0], v->ty).kind != Ptr::None;
        if (!says && x.p.kind == Ptr::Terminated && v->ty->base->size == 1) var_kinds[v] = Ptr::Terminated;
        if (!says && x.p.unchecked && !points_to_nothing(e->b)) var_kinds[v] = Ptr::Unsafe;
        if (!says && x.p.ended)
            flat(e->b->loc.line ? e->b->loc : e->loc, SafeC::Terminator, "'{}' is a string, and finding its length means reading to the terminator; "
                 "say so with '__null_terminated_to_indexable'", text(e->b));
        if (!says && x.p.kind == Ptr::Single && !assigned.contains(v) && sized(v->ty) && !x.p.counted) one_element.insert(v);
        const Said s = said_place(at);
        Site site;
        if (s.count) {
            site.bytes = times(length(s.count, {}), s.unit);
            // Count and pointer declared side by side: both are what the source says.
            const Lin& n = site.bytes;
            if (n.ok && n.n == 1 && lo(n.t[0].v) != -none && lo(n.t[0].v) == hi(n.t[0].v)) site.bytes = plus(lin(lo(n.t[0].v) * n.t[0].k), n.c);
            site.bytes.written = constant(site.bytes);
        }
        callback(x.p, places[at].type, v->ty, e->loc);
        give(x, s, v->ty, e->b, e->b->loc.line ? e->b->loc : e->loc, Initial, site);
        hold(x, e);
        set_pointer(at, x.p);
    }

    // ---- The body as a whole

    Vec<i64> all_labels;
    void look_over(const Stmt* s) {
        if (!s) return;
        if (s->kind == StmtKind::Label) all_labels.push_back(s->label);
        if (s->kind == StmtKind::Decl && s->expr && s->expr->kind == ExprKind::Assign) note_write(s->expr), look_over(s->expr->b);
        else look_over(s->expr);
        look_over(s->init), look_over(s->body), look_over(s->else_stmt()), look_over(s->step_expr());
        for (const Stmt* x : s->list()) look_over(x);
    }
    void note_write(const Expr* e) {
        if (e->a->kind != ExprKind::Var) return;
        written.insert(e->a->var);
        const Expr* from = e->kind == ExprKind::Assign ? bare(e->b) : nullptr;
        const bool none_yet = from && from->kind == ExprKind::Int && !from->ival;
        const bool news = from && from->kind == ExprKind::Call && from->fn && Libc::new_memory(interner().name(from->fn->name));
        (none_yet || news ? newly : stale).insert(e->a->var);
    }
    // A variable whose address goes anywhere but straight into an access can be reached by others.
    // The address of the place r is taken.
    void reaches(const Expr* r) {
        auto& in = r->ty->kind == TypeKind::Array ? decays : escapes;
        while (r->kind == ExprKind::Member || (r->kind == ExprKind::Deref && index_of(r) && index_of(r)->a->kind == ExprKind::AddrOf)) r = r->kind == ExprKind::Member ? r->a : index_of(r)->a->a;
        if (r->kind == ExprKind::Deref && r->a->kind == ExprKind::Var && r->a->var->ty->kind == TypeKind::Ref) r = r->a;
        if (r->kind == ExprKind::Var) in.insert(r->var);
    }
    void look_over(const Expr* e) {
        if (!e) return;
        if (e->kind == ExprKind::Assign || e->kind == ExprKind::PreInc || e->kind == ExprKind::PostInc) note_write(e);
        // The parser's own name for a place it reads and writes again: 's.n += 1'.
        if (e->kind == ExprKind::Assign && e->a->kind == ExprKind::Var && e->a->var->is_temp && e->b->kind == ExprKind::AddrOf) return look_over(e->b->a);
        // 'q += 1' is q = q + 1: q still points into what it started with.
        if (e->kind == ExprKind::Assign && e->a->kind == ExprKind::Var && !(e->b->a && bare(e->b)->a && bare(bare(e->b)->a)->kind == ExprKind::Var && bare(bare(e->b)->a)->var == e->a->var))
            assigned.insert(e->a->var);
        // '&v.a[i]' arrives as v.a + i, but it is the address of a part of v.
        if (auto it = p.strict_.address_of.find(e); it != p.strict_.address_of.end() && e->kind != ExprKind::AddrOf) reaches(it->second);
        if (e->kind == ExprKind::Deref) {
            const Expr* a = e->a;
            if ((a->kind == ExprKind::Add || a->kind == ExprKind::Sub) && a->ty->is_ptr()) {
                look_over(a->b);
                a = a->a;
            }
            if (a->kind == ExprKind::AddrOf) return look_over(a->a);
            return look_over(a);
        }
        if (e->kind == ExprKind::AddrOf) reaches(e->a);
        look_over(e->a), look_over(e->b), look_over(e->third());
        for (const Expr* a : e->args()) look_over(a);
        look_over(e->body_stmt());
    }

    void enter() {
        st = {};
        visits.clear();
        frozen.clear(), pending.clear(), passed.clear();
        for (const Var* v : f->params) {
            const u32 at = root(v);
            if (v->ty->is_integer() && !wide_int(v->ty) && followed(at)) ranged(num(at));
            if (!v->ty->is_ptr()) continue;
            const Said s = said_place(at);
            if (s.kind == Ptr::Wide && s.count && bare(s.count)->kind == ExprKind::Var) declared(s, v->ty, {}, at);
            info(at).mem = Mem::Param;
        }
        if (const StrictDecl* d = p.strict_ann(f))
            for (const StrictNote* n : d->own.notes)
                if (n->kind == Ann::Pre && !n->exprs.empty())
                    atoms(n->exprs[0], {}, [&](const Lin& l, const Expr*) { learn(l); });
    }

    // Shapes of parameters no length can be read from.
    void parameters() {
        for (const Var* v : f->params) {
            const SrcLoc loc = v->loc.line ? v->loc : f->loc;
            for (const Type* t = v->ty; t->is_ptr() || t->kind == TypeKind::Array; t = t->base)
                if (t != v->ty && t->kind == TypeKind::Array && t->vla()) {
                    flat(loc, SafeC::LengthUnknown,
                         "the row length of '{}' is another parameter, which nothing checks; pass one row at a time, or a flat array with "
                         "'__counted_by(rows * cols)'", of_name(v->name));
                    break;
                }
            const StrictDecl* d = p.strict_ann(v);
            if (const StrictNote* n = d ? count_note(&d->type) : nullptr)
                if (any_of(n->exprs, [](const Expr* x) { return bare(x)->kind == ExprKind::Deref; }))
                    flat(loc, SafeC::CountChanged,
                         "the count of '{}' is behind a pointer, where it can be changed through another name; pass it by value and "
                         "return the new one", of_name(v->name));
        }
    }

    void function(const Stmt* body) {
        note_string_uses(body);
        look_over(body);
        find_runs(body);
        bool stable = false;
        for (pass = 0; pass < 40 && !stable; ++pass) {
            changed = false;
            enter(), stmt(body);
            stable = !changed;
        }
        if (!stable) return strict_error(f->loc, SafeC::NoOwnershipRule, "this function is too complicated to prove its bounds; split it up");
        settled = true;
        parameters();
        for (const Later& x : deferred) flat(x.loc, x.code, "{}", x.msg);
        enter(), stmt(body);
    }
};

void Parser::strict_array_param(const Var* v, const Type* t, SrcLoc loc) {
    if (t->vla()) strict_.array_params[v] = t->vla();
    else if (t->count >= 0) strict_.array_params[v] = int_lit(t->count, Types::ulong_type, loc);
}

// Whether a line comes from a header, not from the file being compiled.
bool Parser::strict_declared_outside(u32 line) const {
    if (diag_line_in_system_header(line)) return true;
    const char *file = nullptr, *own = nullptr;
    u32 at = 0;
    if (!diag_line_file(line, &file, &at) || !file) return false;
    return !(diag_line_file(strict_.last_line, &own, &at) && own && StringView(own) == file);
}

void Parser::strict_bounds_function(Func* f, Stmt* body) {
    if (diag_line_in_system_header(f->loc.line)) return;
    StrictBounds b{*this, f};
    b.quiet = strict_unsafe(f);
    b.proven = !strict_flag(f, Ann::BoundsUnproven) && !strict_flag(f, Ann::NoBoundsChecks)
        && (!strict_bounds_runtime || strict_flag(f, Ann::BoundsProven)) && !f->body_errors; // what a refused line set is not known
    b.function(body);
}

void Parser::strict_bounds_static(const Var* v, const Type* t, const Expr* init, const StrictType* ann, SrcLoc loc) {
    if (!init) return;
    Func none{};
    StrictBounds b{*this, &none};
    b.settled = true, b.proven = !strict_bounds_runtime;
    if (init->kind == ExprKind::InitList) return b.init_list(init, t, ann, 0);
    if (!t->is_ptr()) return void(b.eval(init));
    Val x = b.eval(init);
    const SrcLoc at = init->loc.line ? init->loc : loc;
    b.callback(x.p, ann, t, at);
    const Said s = b.said(ann, 0, t);
    StrictBounds::Site site;
    if (s.count) {
        site.bytes = times(b.length(s.count, {}), s.unit);
        site.bytes.written = constant(site.bytes);
    }
    b.give(x, s, t, init, at, StrictBounds::Initial, site);
}

namespace {

// 'x - y <= c' of two parameters, by number; none where there is only one.
struct PreAtom {
    i32 x = -1, y = -1;
    i64 c = 0;
    auto operator<=>(const PreAtom&) const = default;
};

}

void Parser::strict_bounds_declared(const Func* f, const StrictDecl& d, const StrictDecl* before) {
    if (soft_depth > 0 || in_runtime()) return;
    const StrictNote* pre = d.own.get(Ann::Pre);
    if (!f) {
        if (pre) strict_error(pre->loc, SafeC::TrustedPromise, "'_Pre' only applies to functions: it is what their callers prove");
        return;
    }
    const String name(interner().name(f->name));
    Vec<Ann> kinds;
    for (Ann a : {Ann::BoundsProven, Ann::BoundsUnproven, Ann::NoBoundsChecks})
        if (d.own.has(a) || (before && before->own.has(a))) kinds.push_back(a);
    if (kinds.size() > 1 && (!before || any_of(kinds, [&](Ann a) { return !before->own.has(a); })))
        strict_error(d.loc, SafeC::TrustedPromise,
                     "'{}' has two bounds annotations, '{}' and '{}', which say different things; keep one", name, ann_info(kinds[0]).text,
                     ann_info(kinds[1]).text);
    if (!pre) return;
    if (name == "main") return strict_error(pre->loc, SafeC::NotProven, "'main' has no caller to prove its '_Pre'; test the condition in its body");

    auto atoms = [&](const StrictDecl& of, const StrictNote& n, bool report) {
        Vec<PreAtom> out;
        const char* why = nullptr;
        // Adds k * e to 'sum': the parameters by number, and a constant at 0.
        Vec<i64> sum(1 + (of.type.fn ? of.type.fn->vars.size() : 0));
        auto add = [&](auto& self, const Expr* e, i64 k) -> void {
            e = bare(e);
            switch (e->kind) {
                case ExprKind::Int: sum[0] += k * e->ival; return;
                case ExprKind::Add: return self(self, e->a, k), self(self, e->b, k);
                case ExprKind::Sub: return self(self, e->a, k), self(self, e->b, -k);
                case ExprKind::Neg: return self(self, e->a, -k);
                case ExprKind::Var:
                    if (of.type.fn && e->var->ty->is_integer())
                        for (usize i = 0; i < of.type.fn->vars.size(); ++i)
                            if (of.type.fn->vars[i] == e->var) return void(sum[i + 1] += k);
                    why = "it may name only parameters that are integers";
                    return;
                default: why = "only sums and differences of parameters and constants can be compared"; return;
            }
        };
        auto side = [&](const Expr* a, const Expr* b, i64 strict) { // a - b + strict <= 0
            sum.assign(sum.size(), 0);
            add(add, a, 1), add(add, b, -1);
            PreAtom at;
            for (usize i = 1; i < sum.size() && !why; ++i) {
                i32& to = sum[i] > 0 ? at.x : at.y;
                if (sum[i] && (to >= 0 || sum[i] > 1 || sum[i] < -1)) why = "each comparison may relate at most two parameters, as in 'a - b < 4'";
                if (sum[i]) to = i32(i);
            }
            if (at.x < 0 && at.y < 0 && !why) why = "each comparison must name a parameter";
            at.c = -sum[0] - strict;
            out.push_back(at);
        };
        auto walk = [&](auto& self, const Expr* e) -> void {
            e = bare(e);
            switch (e->kind) {
                case ExprKind::LogAnd: return self(self, e->a), self(self, e->b);
                case ExprKind::Lt: return side(e->a, e->b, 1);
                case ExprKind::Le: return side(e->a, e->b, 0);
                case ExprKind::Gt: return side(e->b, e->a, 1);
                case ExprKind::Ge: return side(e->b, e->a, 0);
                case ExprKind::Eq: return side(e->a, e->b, 0), side(e->b, e->a, 0);
                default: why = "it must be comparisons joined by '&&'"; return;
            }
        };
        if (n.exprs.empty()) why = "it must be a comparison";
        else walk(walk, n.exprs[0]);
        if (why && report) strict_error(n.loc, SafeC::NotProven, "'{}' cannot be in a '_Pre': {}", n.text, why);
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
        return why ? Vec<PreAtom>() : out;
    };
    const Vec<PreAtom> now = atoms(d, *pre, true);
    if (now.empty() || (!before && !strict_.plain_funcs.contains(f))) return;
    const StrictNote* first = before ? before->own.get(Ann::Pre) : nullptr;
    if (!first || atoms(*before, *first, false) != now)
        strict_error(pre->loc, SafeC::NotProven,
                     "this '_Pre' differs from the first declaration of '{}', which callers above it went by; write the same one there", name);
}

}
