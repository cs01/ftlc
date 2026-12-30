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
    bool operator==(const PtrInfo&) const = default;
};

// A terminator is known to lie in the buffer 'base': at byte 'pos', or (without
// one) somewhere at or after its start provided 'cond' is not negative.
struct Zero {
    u32 base, pos, cond;
    bool operator==(const Zero&) const = default;
};

struct BoundsState {
    bool live = true;
    Vec<i64> lo, hi;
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

template <usize N>
bool among(StringView n, const StringView (&names)[N]) { return contains(names, n); }

bool writes_nothing(StringView n) {
    static constexpr StringView names[] = {
        "strlen", "strnlen", "strcmp", "strncmp", "strcasecmp", "strncasecmp", "memcmp", "memchr", "strchr", "strrchr",
        "strstr", "strspn", "strcspn", "strpbrk", "malloc", "calloc", "aligned_alloc", "free", "abs", "labs", "llabs",
        "fopen", "rename", "remove", "isalnum", "isalpha", "isblank", "iscntrl", "isdigit", "isgraph", "islower",
        "isprint", "ispunct", "isspace", "isupper", "isxdigit", "tolower", "toupper", "__error", "__errno_location",
        "__ftl_alloc", "__ftl_free"};
    // What printf and its kin are lowered to writes only to the buffer __ftl_sink_open is given.
    return among(n, names) || n.starts_with("__builtin_") || n.starts_with("__ftl_put_") || n.starts_with("__ftl_sink_");
}
bool writes_arguments(StringView n) {
    static constexpr StringView names[] = {"fwrite", "fread", "fclose", "fflush", "fputs", "fputc", "putc", "getc", "fgetc",
        "memcpy", "memmove", "memset", "snprintf", "strtol", "strtoul", "strtoll", "strtoull", "strtod", "strtof",
        "printf", "fprintf", "puts", "putchar"};
    return among(n, names);
}
bool takes_character(StringView n) {
    static constexpr StringView names[] = {"isalnum", "isalpha", "isblank", "iscntrl", "isdigit", "isgraph", "islower",
        "isprint", "ispunct", "isspace", "isupper", "isxdigit", "tolower", "toupper"};
    return among(n, names);
}
bool compares_strings(StringView n) {
    static constexpr StringView names[] = {"strcmp", "strncmp", "strcasecmp", "strncasecmp", "strlen", "strnlen", "strchr",
        "strrchr", "strstr", "strspn", "strcspn", "strpbrk", "strtol", "strtoul", "strtoll", "strtoull", "strtod",
        "strtof", "atoi", "atol", "atof", "fopen", "remove", "rename", "puts", "fputs", "printf", "fprintf"};
    return among(n, names);
}
bool stops_here(const Func* f) {
    if (f->attrs & FnAttr::NoReturn) return true;
    static constexpr StringView names[] = {"__builtin_trap", "__builtin_unreachable", "exit", "abort", "_Exit", "_exit"};
    return among(interner().name(f->name), names);
}

// Buffer sizes of C library functions whose headers don't say them: the
// parameter, the one holding its size, and one that multiplies it.
struct LibSize {
    StringView name;
    i8 ptr, size, times;
};
constexpr LibSize lib_sizes[] = {
    {"memcpy", 0, 2, -1},   {"memcpy", 1, 2, -1},  {"memmove", 0, 2, -1}, {"memmove", 1, 2, -1}, {"memset", 0, 2, -1},
    {"memcmp", 0, 2, -1},   {"memcmp", 1, 2, -1},  {"memchr", 0, 2, -1},  {"fread", 0, 1, 2},    {"fwrite", 0, 1, 2},
    {"read", 1, 2, -1},     {"write", 1, 2, -1},   {"pread", 1, 2, -1},   {"pwrite", 1, 2, -1},  {"recv", 1, 2, -1},
    {"send", 1, 2, -1},     {"recvfrom", 1, 2, -1}, {"sendto", 1, 2, -1}, {"snprintf", 0, 1, -1}, {"vsnprintf", 0, 1, -1},
    {"fgets", 0, 1, -1},    {"strnlen", 0, 1, -1}, {"strftime", 0, 1, -1}, {"getcwd", 0, 1, -1},
};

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
    UnorderedSet<const Var*> escapes, assigned;
    UnorderedMap<const Expr*, bool> impure_memo;

    // ---- Errors

    bool fresh(SrcLoc loc) { return settled && !quiet && told.insert(u64{loc.line} << 32 | loc.col).second; }
    // A rule about how pointers are declared holds on every line, reached or not.
    void flat(SrcLoc loc, const char* msg) {
        if (fresh(loc)) error(loc, msg);
    }
    template <class T, class... Ts>
    void flat(SrcLoc loc, FmtFor<T, Ts...> fmt, const T& a, const Ts&... as) {
        if (fresh(loc)) error(loc, fmt, a, as...);
    }
    template <class T, class... Ts>
    void unproven(SrcLoc loc, FmtFor<T, Ts...> fmt, const T& a, const Ts&... as) {
        if (st.live && fresh(loc)) error(loc, fmt, a, as...);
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
        if (kind == Known::Len) k.lo = 0;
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
        return id(Known::Num, place, 0, x.ty, x.kind == Cell::Field && (x.off & 0xff) ? bits_of(x) : u8(0));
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

    i64 lo(u32 v) const { return lo(st, v); }
    i64 hi(u32 v) const { return hi(st, v); }
    i64 lo(const BoundsState& s, u32 v) const { return !v ? 0 : v < s.lo.size() ? max(s.lo[v], known[v].lo) : known[v].lo; }
    i64 hi(const BoundsState& s, u32 v) const { return !v ? 0 : v < s.hi.size() ? min(s.hi[v], known[v].hi) : known[v].hi; }

    // ---- Facts

    static Vec<Fact>::const_iterator find_fact(const BoundsState& s, u32 x, u32 y) {
        return std::lower_bound(s.facts.begin(), s.facts.end(), Fact{x, y, 0},
                                [](const Fact& a, const Fact& b) { return a.x != b.x ? a.x < b.x : a.y < b.y; });
    }
    i64 stored(const BoundsState& s, u32 x, u32 y) const {
        auto it = find_fact(s, x, y);
        return it != s.facts.end() && it->x == x && it->y == y ? it->c : none;
    }
    // The least c for which x - y <= c is known, or none.
    i64 apart(const BoundsState& s, u32 x, u32 y) const {
        if (x == y) return 0;
        i64 c = stored(s, x, y);
        const i64 h = hi(s, x), l = lo(s, y);
        return h != none && l != -none ? min(c, h - l) : c;
    }
    void put(u32 x, u32 y, i64 c) {
        if (c >= big || c <= -big) return;
        auto it = st.facts.begin() + (find_fact(st, x, y) - st.facts.cbegin());
        if (it != st.facts.end() && it->x == x && it->y == y) it->c = min(it->c, c);
        else st.facts.insert(it, {x, y, c});
    }
    void upper(u32 v, i64 h) {
        if (!v) { if (h < 0) st.live = false; return; }
        if (h >= hi(v) || h <= -big) return;
        if (h < lo(v)) return void(st.live = false);
        if (v >= st.hi.size()) st.hi.resize(v + 1, none);
        st.hi[v] = h;
        for (usize i = 0; i < st.facts.size(); ++i)
            if (const Fact x = st.facts[i]; x.y == v && h + x.c < hi(x.x)) {
                if (x.x >= st.hi.size()) st.hi.resize(x.x + 1, none);
                st.hi[x.x] = h + x.c;
            }
    }
    void lower(u32 v, i64 l) {
        if (!v) { if (l > 0) st.live = false; return; }
        if (l <= lo(v) || l >= big) return;
        if (l > hi(v)) return void(st.live = false);
        if (v >= st.lo.size()) st.lo.resize(v + 1, -none);
        st.lo[v] = l;
        for (usize i = 0; i < st.facts.size(); ++i)
            if (const Fact x = st.facts[i]; x.x == v && l - x.c > lo(x.y)) {
                if (x.y >= st.lo.size()) st.lo.resize(x.y + 1, -none);
                st.lo[x.y] = l - x.c;
            }
    }
    // x - y <= c, and all that follows from it.
    void pair(u32 x, u32 y, i64 c) {
        if (!st.live || c >= big || c <= -big) return;
        if (x == y) return void(st.live = c >= 0);
        if (!x) return lower(y, -c);
        if (!y) return upper(x, c);
        if (stored(st, x, y) <= c) return;
        if (const i64 back = apart(st, y, x); back != none && back + c < 0) return void(st.live = false);
        Vec<Pair<u32, i64>> before{{x, 0}}, after{{y, 0}};
        for (const Fact& z : st.facts) {
            if (z.y == x) before.push_back({z.x, z.c});
            if (z.x == y) after.push_back({z.y, z.c});
        }
        for (auto [a, ka] : before)
            for (auto [b, kb] : after)
                if (a != b) put(a, b, ka + c + kb);
        if (const i64 h = hi(y); h != none) upper(x, h + c);
        if (const i64 l = lo(x); l != -none) lower(y, l - c);
    }

    void drop_var(u32 v) {
        if (v < st.lo.size()) st.lo[v] = -none;
        if (v < st.hi.size()) st.hi[v] = none;
        erase_if(st.facts, [&](const Fact& x) { return x.x == v || x.y == v; });
        erase_if(st.nonzero, [&](u32 x) { return x == v; });
        erase_if(st.zeros, [&](const Zero& z) { return z.pos == v || z.cond == v; });
    }
    bool mentioned(u32 v) const {
        return (v < st.lo.size() && st.lo[v] != -none) || (v < st.hi.size() && st.hi[v] != none)
            || any_of(st.facts, [&](const Fact& x) { return x.x == v || x.y == v; });
    }
    // Everything said of v is now said of w = v + c.
    void hand_over(u32 v, u32 w, i64 c) {
        if (v == w) return;
        const Vec<Fact> old = st.facts;
        const i64 l = lo(v), h = hi(v);
        if (l != -none) lower(w, l + c);
        if (h != none) upper(w, h + c);
        for (const Fact& x : old) {
            if (x.x == v && x.y != w) pair(w, x.y, x.c + c);
            if (x.y == v && x.x != w) pair(x.x, w, x.c - c);
        }
    }
    // v gets a value nothing is known of.
    void kill(u32 v) {
        const Vec<u32> uses = known[v].uses;
        if (!uses.empty()) {
            // A sum holds on for a variable that equals v.
            u32 e = 0;
            i64 by = 0; // e = v + by
            bool equal = false;
            for (const Fact& x : st.facts)
                if (x.x == v && known[x.y].kind < Known::Sum && stored(st, x.y, v) == -x.c) {
                    e = x.y, by = -x.c, equal = true;
                    break;
                }
            const bool fixed = lo(v) != -none && lo(v) == hi(v);
            for (u32 d : uses) {
                if (!mentioned(d)) continue;
                const Known k = known[d];
                const u32 o = k.a == v ? k.b : k.a;
                if (fixed && o != v && (k.kind == Known::Sum || k.a == o))
                    hand_over(d, o, k.kind == Known::Sum ? -lo(v) : lo(v));
                if (equal && o != v && o != e) {
                    if (k.kind == Known::Sum) hand_over(d, id(Known::Sum, min(e, o), max(e, o)), by);
                    else if (k.a == v) hand_over(d, id(Known::Diff, e, o), by);
                    else hand_over(d, id(Known::Diff, o, e), -by);
                }
                drop_var(d);
            }
        }
        drop_var(v);
    }
    // v += c
    void shift(u32 v, i64 c) {
        if (!c) return;
        auto move = [&](u32 x, i64 by) {
            if (x < st.lo.size() && st.lo[x] != -none) st.lo[x] += by;
            if (x < st.hi.size() && st.hi[x] != none) st.hi[x] += by;
            for (Fact& z : st.facts) {
                if (z.x == x) z.c += by;
                if (z.y == x) z.c -= by;
            }
        };
        // The type's own limits held for the old value.
        const i64 l = lo(v), h = hi(v);
        move(v, c);
        for (u32 d : known[v].uses) {
            const Known& k = known[d];
            if (k.a == k.b) drop_var(d);
            else move(d, k.kind == Known::Diff && k.b == v ? -c : c);
        }
        if (l != -none) lower(v, l + c);
        if (h != none) upper(v, h + c);
        erase_if(st.nonzero, [&](u32 x) { return x == v; });
        erase_if(st.zeros, [&](const Zero& z) { return z.pos == v || z.cond == v; });
    }

    Lin expand(Lin l) const {
        for (bool again = true; again && l.ok;) {
            again = false;
            for (u32 i = 0; i < l.n && l.ok; ++i)
                if (const Known& k = known[l.t[i].v]; k.kind >= Known::Sum) {
                    const LinTerm t = l.t[i];
                    Lin parts = plus(lin_var(k.a), lin_var(k.b), k.kind == Known::Sum ? 1 : -1);
                    l = plus(plus(l, lin_var(t.v), -t.k), parts, t.k);
                    again = true;
                    break;
                }
        }
        return l;
    }
    u32 made(Known::Kind kind, u32 a, u32 b) const {
        if (kind == Known::Sum && a > b) swap(a, b);
        auto it = known_ids.find(u64(kind) << 60 | u64{a} << 30 | b);
        return it == known_ids.end() ? 0 : it->second;
    }
    u32 make(Known::Kind kind, u32 a, u32 b) { return kind == Known::Sum ? id(kind, min(a, b), max(a, b)) : id(kind, a, b); }

    // Learns l <= 0.
    void learn(Lin l, int depth = 0) {
        l = expand(l);
        if (!l.ok || !st.live) return;
        if (!l.n) return void(st.live = l.c <= 0);
        i64 g = 0;
        for (u32 i = 0; i < l.n; ++i)
            for (i64 a = l.t[i].k < 0 ? -l.t[i].k : l.t[i].k; a;) swap(g, a), a = a % g;
        for (u32 i = 0; i < l.n; ++i) l.t[i].k /= g;
        l.c = -floor_div(-l.c, g);
        if (l.n == 1) {
            const auto [v, k] = l.t[0];
            return k > 0 ? upper(v, floor_div(-l.c, k)) : lower(v, -floor_div(-l.c, -k));
        }
        bool unit = true;
        for (u32 i = 0; i < l.n; ++i) unit &= l.t[i].k == 1 || l.t[i].k == -1;
        if (unit && l.n == 2) {
            const auto [a, ka] = l.t[0];
            const auto [b, kb] = l.t[1];
            if (ka > 0 && kb < 0) return pair(a, b, -l.c);
            if (ka < 0 && kb > 0) return pair(b, a, -l.c);
            const u32 s = make(Known::Sum, a, b);
            if (ka > 0) upper(s, -l.c);
            else lower(s, l.c);
        }
        // Two of the variables as one, with the sign that makes a difference of the rest.
        auto fold = [&](u32 i, u32 j, bool positive) -> u32 {
            const auto [a, ka] = l.t[i];
            const auto [b, kb] = l.t[j];
            if (ka == kb) return (ka > 0) == positive ? make(Known::Sum, a, b) : 0;
            const u32 plus_one = ka > 0 ? a : b, minus_one = ka > 0 ? b : a;
            return positive ? make(Known::Diff, plus_one, minus_one) : make(Known::Diff, minus_one, plus_one);
        };
        if (unit && l.n == 3) {
            for (u32 z = 0; z < 3; ++z) {
                const auto [v, k] = l.t[z];
                if (const u32 d = fold((z + 1) % 3, (z + 2) % 3, k < 0)) k < 0 ? pair(d, v, -l.c) : pair(v, d, -l.c);
            }
        }
        if (unit && l.n == 4)
            for (u32 j = 1; j < 4; ++j) {
                const u32 r1 = j == 1 ? 2 : 1, r2 = j == 3 ? 2 : 3;
                for (bool first : {true, false}) {
                    const u32 a = fold(0, j, first), b = fold(r1, r2, !first);
                    if (a && b) first ? pair(a, b, -l.c) : pair(b, a, -l.c);
                }
            }
        // What is left when one of them is as small as it can be.
        if (depth < 3)
            for (u32 i = 0; i < l.n; ++i) {
                const auto [v, k] = l.t[i];
                const i64 least = k > 0 ? lo(v) : hi(v);
                if (least == none || least == -none) continue;
                learn(plus(plus(l, lin_var(v), -k), times(lin(least), k)), depth + 1);
            }
    }
    void learn_equal(const Lin& a, const Lin& b) { learn(minus(a, b)), learn(minus(b, a)); }

    // A goal is decided over as few variables as there can be: each equation that is
    // known removes one, and what is known is restated in those that are left.
    struct Goal {
        Vec<Pair<u32, Lin>> gone; // in the order to replace them
        Vec<Lin> least;           // each is <= 0
        UnorderedMap<u64, int> seen;
        int budget = 0;
    };
    Lin restated(const Goal& g, const Lin& in) const {
        Lin l = expand(in);
        for (const auto& [v, is] : g.gone)
            for (u32 i = 0; i < l.n && l.ok; ++i)
                if (l.t[i].v == v) {
                    const i64 k = l.t[i].k;
                    l = plus(plus(l, lin_var(v), -k), is, k);
                    break;
                }
        return l;
    }
    void settle(Goal& g) const {
        auto equal = [&](Lin l) {
            l = restated(g, l);
            for (u32 i = l.n; l.ok && i-- > 0;)
                if (const auto [v, k] = l.t[i]; k == 1 || k == -1) return void(g.gone.push_back({v, times(plus(l, lin_var(v), -k), -k)}));
        };
        for (u32 v = 1; v < known.size(); ++v)
            if (const i64 l = lo(v); l != -none && l == hi(v)) equal(plus(lin_var(v), -l));
        for (const Fact& x : st.facts)
            if (x.x < x.y && stored(st, x.y, x.x) == -x.c) equal(plus(minus(lin_var(x.x), lin_var(x.y)), -x.c));
        UnorderedSet<u64> have;
        auto say = [&](const Lin& l) {
            const Lin r = restated(g, l);
            if (r.ok && r.n && at_most(r) > 0 && have.insert(hashed(r)).second) g.least.push_back(r);
        };
        for (const Fact& x : st.facts) say(plus(minus(lin_var(x.x), lin_var(x.y)), -x.c));
        for (u32 v = 1; v < known.size(); ++v) {
            if (known[v].kind < Known::Sum && !any_of(g.gone, [&](const auto& q) { return q.first == v; })) continue;
            if (const i64 l = lo(v); l != -none) say(plus(lin(l), lin_var(v), -1));
            if (const i64 h = hi(v); h != none) say(plus(lin_var(v), -h));
        }
    }
    static u64 hashed(const Lin& l) {
        u64 key = u64(l.c) * 0x9e3779b97f4a7c15;
        for (u32 i = 0; i < l.n; ++i) key = (key ^ l.t[i].v ^ u64(l.t[i].k) << 32) * 0x9e3779b97f4a7c15, key ^= key >> 29;
        return key;
    }

    // Is l <= 0 on every path here?
    bool proves(const Lin& l) {
        if (!st.live) return true;
        if (!l.ok) return false;
        if (at_most(l) <= 0) return true;
        if (!l.n) return false;
        Goal g;
        settle(g);
        const Lin r = restated(g, l);
        // The shortest proof first: longer ones have far more ways to go.
        for (int depth = 0; depth < 6; ++depth) {
            g.seen.clear(), g.budget = 1500;
            if (search(g, r, depth)) return true;
        }
        return false;
    }
    bool below(const Lin& a, const Lin& b) { return proves(minus(a, b)); } // a <= b
    // The largest l can be, from the limits of each variable alone.
    i64 at_most(const Lin& l) const {
        Lin most = lin(l.c);
        most.ok &= l.ok;
        for (u32 i = 0; i < l.n && most.ok; ++i) {
            const auto [v, k] = l.t[i];
            const i64 b = k > 0 ? hi(v) : lo(v);
            most = b == none || b == -none ? unknown() : plus(most, lin(b), k);
        }
        return most.ok ? most.c : none;
    }
    // Takes away what is known, one inequality at a time, until the limits decide.
    bool search(Goal& g, const Lin& l, int depth) {
        if (!l.ok) return false;
        if (at_most(l) <= 0) return true;
        if (!depth || !l.n || --g.budget < 0) return false;
        if (!g.seen.try_emplace(hashed(l), depth).second) return false;
        for (const Lin& r : g.least)
            for (u32 i = 0; i < r.n; ++i) {
                u32 j = 0;
                while (j < l.n && l.t[j].v != r.t[i].v) ++j;
                if (j == l.n || l.t[j].k % r.t[i].k || l.t[j].k / r.t[i].k < 0) continue;
                const Lin left = plus(l, r, -(l.t[j].k / r.t[i].k));
                if (left.ok && left.n <= l.n && search(g, left, depth - 1)) return true;
            }
        for (u32 i = 0; l.n > 1 && i < l.n; ++i) {
            const auto [v, k] = l.t[i];
            const i64 b = k > 0 ? hi(v) : lo(v);
            if (b != none && b != -none && search(g, plus(plus(l, lin_var(v), -k), times(lin(b), k)), depth - 1)) return true;
        }
        return false;
    }
    static bool contains_term(const Lin& l, u32 v) {
        for (u32 i = 0; i < l.n; ++i)
            if (l.t[i].v == v) return true;
        return false;
    }

    // ---- States

    bool not_zero(const BoundsState& s, u32 v) const { return contains(s.nonzero, v) || lo(s, v) > 0 || hi(s, v) < 0; }
    BoundsState joined(const BoundsState& a, const BoundsState& b) const {
        if (!a.live) return b;
        if (!b.live) return a;
        BoundsState r;
        const usize n = max(max(a.lo.size(), b.lo.size()), max(a.hi.size(), b.hi.size()));
        r.lo.resize(n, -none), r.hi.resize(n, none);
        Vec<u32> moved;
        for (u32 v = 1; v < n; ++v) {
            const i64 la = lo(a, v), lb = lo(b, v), ha = hi(a, v), hb = hi(b, v);
            if (min(la, lb) > known[v].lo) r.lo[v] = min(la, lb);
            if (max(ha, hb) < known[v].hi) r.hi[v] = max(ha, hb);
            if ((la != lb || ha != hb) && moved.size() < 48) moved.push_back(v);
        }
        auto keep = [&](u32 x, u32 y) {
            const i64 c = max(apart(a, x, y), apart(b, x, y));
            if (c == none) return;
            const i64 h = hi(r, x), l = lo(r, y);
            if (h == none || l == -none || c < h - l) r.facts.push_back({x, y, c});
        };
        for (const Fact& x : a.facts) keep(x.x, x.y);
        for (const Fact& x : b.facts) keep(x.x, x.y);
        // 'i' and 'j' that each went up by one still differ by what they did.
        for (u32 x : moved)
            for (u32 y : moved)
                if (x != y) keep(x, y);
        auto less = [](const Fact& x, const Fact& y) { return x.x != y.x ? x.x < y.x : x.y < y.y; };
        std::sort(r.facts.begin(), r.facts.end(), less);
        r.facts.erase(std::unique(r.facts.begin(), r.facts.end()), r.facts.end());
        for (u32 v = 1; v < known.size(); ++v)
            if ((contains(a.nonzero, v) || contains(b.nonzero, v)) && not_zero(a, v) && not_zero(b, v)) r.nonzero.push_back(v);
        // Known by different bounds on each side: '\r' or '\n'.
        for (const Zero& z : a.zeros)
            if (contains(b.zeros, z)) r.zeros.push_back(z);
        for (const PtrInfo& x : a.ptrs) {
            auto y = find(b.ptrs, x.at, &PtrInfo::at);
            if (y == b.ptrs.end()) continue;
            PtrInfo m = x;
            if (m.obj != y->obj) m.obj = 0;
            if (m.base != y->base) m.base = 0;
            if (m.local != y->local) m.local = 0;
            if (m.mem != y->mem || m.from != y->from) m.mem = Mem::Any, m.from = 0;
            r.ptrs.push_back(m);
        }
        return r;
    }
    void join(BoundsState& a, const BoundsState& b) const { a = joined(a, b); }
    // The state at a loop head after one more round: only what was known before and still is.
    BoundsState widened(const BoundsState& old, const BoundsState& in) const {
        BoundsState r = joined(old, in);
        if (!old.live) return r;
        for (u32 v = 1; v < r.lo.size(); ++v) {
            if (lo(r, v) < lo(old, v)) r.lo[v] = -none;
            if (hi(r, v) > hi(old, v)) r.hi[v] = none;
        }
        erase_if(r.facts, [&](const Fact& x) { return x.c > apart(old, x.x, x.y); });
        return r;
    }
    bool same_state(const BoundsState& a, const BoundsState& b) const {
        if (a.live != b.live || a.facts != b.facts || a.nonzero != b.nonzero || a.zeros != b.zeros || a.ptrs != b.ptrs) return false;
        for (u32 v = 1; v < max(max(a.lo.size(), b.lo.size()), max(a.hi.size(), b.hi.size())); ++v)
            if (lo(a, v) != lo(b, v) || hi(a, v) != hi(b, v)) return false;
        return true;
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
            x.followed = !v->global && !v->tls && !(v->cv & Var::obj_vol) && !v->ty->vol && !v->ty->atomic;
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
            if (places[k].kind == kind && places[k].off == off) return k;
        const Cell& u = places[up];
        Cell x;
        x.up = up, x.kind = kind, x.off = off, x.sd = sd, x.ty = ty, x.through = u.through || kind == Cell::Deref;
        x.followed = u.followed && !(kind == Cell::Deref && u.through) && !ty->vol && !ty->atomic;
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
            if (!escapes.contains(v)) return false;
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
                if (!w.pointer && contents_hit(w, q)) {
                    if (u32 v = made(Known::Len, q, 0)) kill(v);
                    erase_if(st.zeros, [&](const Zero& z) { return z.base == q; });
                }
                if ((w.pointer || !w.sd) && may_hit(w, q) && (places[q].through || !w.through || w.pointer)) forget_pointer(q);
            } else if (t->kind == TypeKind::Array) {
                if (!w.pointer && contents_hit(w, q)) erase_if(st.zeros, [&](const Zero& z) { return z.base == q; });
            } else if (!w.pointer && t->is_integer() && may_hit(w, q)) {
                if (u32 v = made(Known::Num, q, 0)) kill(v);
            }
        }
    }
    bool contents_hit(const Writer& w, u32 q) const {
        if (w.no_text) return false;
        const Var* v = var_of(q);
        const Cell& x = places[q];
        if (x.ty->kind == TypeKind::Array && !x.through && v && !v->global) return escapes.contains(v) && !(w.through && w.through->mem == Mem::Alloc);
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
            case Ann::Unchecked: s.unchecked = true; [[fallthrough]];
            case Ann::UnsafeIndexable: s.kind = Ptr::Unsafe; break;
            default: break;
        }
        return s;
    }
    // local: the outermost level of a local variable, which keeps the bounds of what it is given.
    Said said(const StrictType* t, int level, const Type* ptr, const Var* local = nullptr) const {
        Said s;
        if (!ptr->is_ptr() || ptr->base->kind == TypeKind::Func) return s;
        if (t && level >= 0 && usize(level) < t->levels.size()) s = read(t->levels[usize(level)], ptr);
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
    };
    Lin length(const Expr* e, const Scope& in) {
        switch (e->kind) {
            case ExprKind::Int: {
                Lin l = lin(e->ival);
                l.written = true;
                return l;
            }
            case ExprKind::Cast: return length(e->a, in);
            case ExprKind::Add: return plus(length(e->a, in), length(e->b, in));
            case ExprKind::Sub: return minus(length(e->a, in), length(e->b, in));
            case ExprKind::Mul: {
                const Lin a = length(e->a, in), b = length(e->b, in);
                return constant(b) ? times(a, b.c) : constant(a) ? times(b, a.c) : unknown();
            }
            case ExprKind::Var: {
                if (auto [sd, sym] = p.strict_field_of(e->var); sd) {
                    if (in.entries) {
                        for (usize i = 0; i < in.sd->fields.size(); ++i)
                            if (in.sd->fields[i].name == sym) return i < in.entries->size() ? (*in.entries)[i].n : lin(0);
                        return unknown();
                    }
                    const u32 at = field_named(in.parent, sym);
                    return followed(at) ? lin_var(num(at)) : unknown();
                }
                if (const int i = p.strict_param_index(e->var); i >= 0 && in.args) return usize(i) < in.args->size() ? (*in.args)[usize(i)] : unknown();
                const Var* v = e->var;
                if (const int i = p.strict_param_index(v); i >= 0 && !contains(f->params, v) && usize(i) + f->hidden < f->params.size())
                    v = f->params[usize(i) + f->hidden];
                if (v->is_const && v->const_init) return lin(v->const_value);
                const u32 at = root(v);
                return followed(at) && v->ty->is_integer() ? lin_var(num(at)) : unknown();
            }
            case ExprKind::Deref: {
                const Expr* x = bare(e->a);
                if (x->kind != ExprKind::Var || in.args) return unknown();
                const Var* v = x->var;
                if (const int i = p.strict_param_index(v); i >= 0 && !contains(f->params, v) && usize(i) + f->hidden < f->params.size())
                    v = f->params[usize(i) + f->hidden];
                const u32 at = pointee(root(v));
                return followed(at) && places[at].ty->is_integer() ? lin_var(num(at)) : unknown();
            }
            default: return unknown();
        }
    }

    // ---- Values

    static bool wide_int(const Type* t) { return t->size > 8 || !t->is_integer(); }
    Lin any_value(const Expr* e, u8 bits = 0) {
        const u32 n = expr_ids.try_emplace(e, u32(expr_ids.size())).first->second;
        const u32 v = id(Known::Tmp, n, visits[e] * 8, wide_int(e->ty) ? nullptr : e->ty, bits);
        kill(v);
        return lin_var(v);
    }
    // Whether the value, worked out without wrapping, is one the type can hold.
    bool fits(const Lin& l, const Type* t) {
        if (!l.ok || wide_int(t)) return false;
        i64 low = -none, high = none;
        range(t, 0, low, high);
        return fits_side(l, t, low, false) && fits_side(l, t, high, true);
    }
    bool fits_side(const Lin& l, const Type* t, i64 limit, bool up) {
        if (limit != none && limit != -none) return up ? proves(plus(l, -limit)) : proves(plus(lin(limit), l, -1));
        // Half of what 'plus' can hold, so that adding l's own constant stays inside it.
        if (up ? proves(plus(l, -(big / 2))) : proves(plus(lin(-(big / 2)), l, -1))) return true;
        // Below something the type already holds.
        Vec<u32> seen;
        auto holds = [&](u32 v) {
            const Known& k = known[v];
            if (!v || !k.ty || contains(seen, v) || seen.size() > 24) return false;
            seen.push_back(v);
            if (up ? k.ty->is_unsigned() && k.ty->size == 8 && !t->is_unsigned() : false) return false;
            return up ? proves(minus(l, lin_var(v))) : proves(minus(lin_var(v), l));
        };
        const Lin e = expand(l);
        for (u32 i = 0; i < e.n; ++i)
            if (holds(e.t[i].v)) return true;
        for (u32 i = 0; i < e.n; ++i)
            for (usize q = 0; q < st.facts.size(); ++q) {
                const Fact x = st.facts[q];
                if ((up ? x.x : x.y) != e.t[i].v) continue;
                const u32 w = up ? x.y : x.x;
                if (known[w].kind < Known::Sum) {
                    if (holds(w)) return true;
                } else if (holds(known[w].a) || (known[w].kind == Known::Sum && holds(known[w].b))) {
                    return true;
                }
            }
        return false;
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
                if (!e->fn || !writes_nothing(interner().name(e->fn->name))) x.mem_write = true;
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
                if (contains(w.writes, v) || (w.mem_write && escapes.contains(v))) return true;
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
                    return unproven(loc, "'{}' is changed by one operand and read by the other, in no fixed order; change it in a statement of its own", of_name(v->name));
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
            v.n = followed(l.at) && !wide_int(t) ? lin_var(num(l.at)) : any_value(e, e->bit_width);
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
            const i64 u = unit_of(t);
            const u32 off = id(Known::Off, l.at), cnt = id(Known::Cnt, l.at);
            v.p.off = lin_var(off, u), v.p.cnt = lin_var(cnt, u), v.p.known = true;
        }
        if (auto i = find(st.ptrs, l.at, &PtrInfo::at); l.at && i != st.ptrs.end()) {
            if (i->obj) v.p.obj = i->obj;
            v.p.base = i->base ? i->base : l.at, v.p.local = i->local, v.p.mem = i->mem, v.p.from = i->from;
        }
        return v;
    }

    void access(const Expr* e, const Ptr& v) {
        const Type* t = e->ty;
        if (v.no_length) {
            const int was = exchange(quiet, 0); // it fails in __unsafe too
            flat(e->loc, "'{}' has no length, so no access to its elements can be proven; declare one with '__counted_by(n)'", text(e));
            quiet = was;
            return;
        }
        if (v.kind == Ptr::Unsafe) {
            const int before = diag_errors();
            unproven(e->loc, "'{}' goes through a pointer nothing bounds ('__unsafe_indexable' or '_Unchecked'); "
                                "do it in '__unsafe' code, or give the pointer a length", text(e));
            return p.strict_told_early(before);
        }
        if (v.kind != Ptr::Wide || !proven || t->kind == TypeKind::Func) return;
        if (!v.known) return unproven(e->loc, "cannot prove that '{}' is in bounds: the length of what it points into is not known here", text(e));
        const bool low = proves(times(v.off, -1)), high = below(plus(v.off, i64(t->size)), v.cnt);
        if (!low && !high)
            unproven(e->loc, "cannot prove that '{}' is in bounds; test the index against 0 and the length first", text(e));
        else if (!low)
            unproven(e->loc, "cannot prove that '{}' is not before the start; test that the index is not negative first", text(e));
        else if (!high)
            unproven(e->loc, "cannot prove that '{}' is before the end; test the index against the length first", text(e));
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
                const Val v = eval_pointer(e->a, e);
                access(e, v.p);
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
        Lin d = times(n.n, e->kind == ExprKind::Sub ? -scale : scale);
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
                // Moving it is an error in __unsafe too, except for a 'va_list', which 'va_arg' moves.
                const int was = exchange(quiet, p.strict_.va_moves.contains(ptr) ? quiet : 0);
                flat(loc, "'{}' points to one element, so it can't be {}; declare its length with '__counted_by(n)'", text(ptr),
                     index ? "indexed past 0" : "moved");
                quiet = was;
                v.p = {};
                return;
            }
            case Ptr::Terminated:
                if (index)
                    flat(loc, "'{}' is a string, whose length is not known, so it can only be read one step at a time; "
                              "take its bounds with '__null_terminated_to_indexable'", text(ptr));
                else if (!is_const(d, u))
                    flat(loc, "'{}' is a string, so it can only move forward by one; take its bounds with "
                              "'__null_terminated_to_indexable'", text(ptr));
                else if (proven && !(v.p.obj && followed(v.p.obj) && not_zero(st, num(v.p.obj))))
                    unproven(loc, "cannot prove that this does not step past the terminator of '{}'; test '*{}' first", text(ptr), text(ptr));
                v.p.base = 0;
                return;
            case Ptr::Wide:
                if (const Expr* x = bare(ptr); x->kind == ExprKind::Var && one_element.contains(x->var))
                    flat(loc, "'{}' was given a pointer to one element, so it can't be moved or indexed past 0; "
                              "declare the length where that pointer comes from", text(ptr));
                if (index && constant(d) && st.live && ptr->kind == ExprKind::AddrOf && ptr->a->ty->kind == TypeKind::Array && ptr->a->ty->count > 0
                    && (d.c < 0 || d.c / u >= ptr->a->ty->count))
                    flat(loc, "'{}' has {} elements, so there is none at {}", text(ptr), ptr->a->ty->count, floor_div(d.c, u));
                v.p.off = plus(v.p.off, d), v.p.known = v.p.known && v.p.off.ok;
                return;
            default: return;
        }
    }

    Val eval(const Expr* e) {
        Val v = value_of(e);
        if (e && !p.strict_.star_texts.empty() && p.strict_.star_texts.contains(e) && v.p.kind == Ptr::Wide && !v.p.literal) flat(e->loc, "{}", String(strict_star_text));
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
                return v.n = arithmetic(e, a.n, b.n), v;
            }
            case ExprKind::Neg: {
                const Lin a = eval(e->a).n;
                if (e->ty->is_integer()) v.n = value(e, times(a, -1));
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
                BoundsState no;
                const u32 seq = visits[e];
                split(e, no);
                visits[e] = seq;
                const Lin r = any_value(e);
                learn_equal(r, lin(1));
                swap(st, no);
                kill(r.t[0].v);
                learn_equal(r, lin(0));
                join(st, no);
                return v.n = r, v;
            }
            case ExprKind::Cond: return choose(e);
            case ExprKind::Assign: return assign(e);
            case ExprKind::PreInc:
            case ExprKind::PostInc: return step(e);
            case ExprKind::Comma: return eval(e->a), eval(e->b);
            case ExprKind::StmtExpr: return ++nested, stmt(e->body_stmt()), --nested, eval(e->a);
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
            flat(e->loc, "'{}' has a '_Pre', which a call through a pointer would not prove; call it by name", of_name(fn->name));
    }

    Lin arithmetic(const Expr* e, const Lin& a, const Lin& b) {
        const Type* t = e->ty;
        if (wide_int(t)) return any_value(e);
        auto result = [&](const Lin& l) {
            Lin r = value(e, l);
            r.written = a.written && b.written && r.ok && !r.n;
            return r;
        };
        // A value between 0 and a, for a that is not negative: k is what it is at least divided by.
        auto part = [&](i64 k) {
            const bool positive = proves(times(a, -1));
            const Lin top = held(a, e, 4);
            const Lin r = any_value(e);
            if (!positive || !a.ok) {
                if (a.ok && a.n == 1 && a.t[0].k == 1 && !a.c) {
                    if (const i64 h = hi(a.t[0].v), l = lo(a.t[0].v); h != none && l != -none)
                        learn(plus(r, -max<i64>(h, 0) / k)), learn(plus(lin(min<i64>(l, 0) / k), r, -1));
                }
                return r;
            }
            learn(times(r, -1));
            learn(minus(r, top));
            if (k > 1) {
                learn(minus(times(r, k), top));
                if (proves(plus(lin(1), top, -1))) learn(plus(minus(r, top), 1));
                Lin most = top;
                if (most.n == 1 && hi(most.t[0].v) != none) learn(plus(r, -(hi(most.t[0].v) / k)));
            }
            return r;
        };
        switch (e->kind) {
            case ExprKind::Add: return result(plus(a, b));
            case ExprKind::Sub: return result(minus(a, b));
            case ExprKind::Mul:
                if (constant(b)) return result(times(a, b.c));
                if (constant(a)) return result(times(b, a.c));
                return any_value(e);
            case ExprKind::Shl:
                if (constant(b) && b.c >= 0 && b.c < 61) return result(times(a, i64{1} << b.c));
                return any_value(e);
            case ExprKind::Shr:
                if (constant(a) && constant(b) && a.c >= 0 && b.c >= 0 && b.c < 61) return result(lin(a.c >> b.c));
                if (constant(b) && b.c >= 0 && b.c < 61 && proves(times(a, -1))) return part(i64{1} << b.c);
                return any_value(e);
            case ExprKind::Div:
                if (constant(a) && constant(b) && b.c) return result(lin(a.c / b.c));
                return constant(b) && b.c > 0 ? part(b.c) : any_value(e);
            case ExprKind::Rem: {
                if (constant(a) && constant(b) && b.c) return result(lin(a.c % b.c));
                const bool positive = proves(times(a, -1));
                const Lin top = held(a, e, 4), by = held(b, e, 5);
                const Lin r = any_value(e);
                if (positive) learn(times(r, -1)), learn(minus(r, top));
                if (proves(plus(lin(1), by, -1))) {
                    learn(plus(minus(r, by), 1));
                    if (constant(by) && !positive) learn(plus(lin(1 - by.c), r, -1));
                }
                return r;
            }
            case ExprKind::BitAnd: {
                const bool pa = proves(times(a, -1)), pb = proves(times(b, -1));
                const Lin x = held(a, e, 4), y = held(b, e, 5);
                const Lin r = any_value(e);
                if (pa || pb) learn(times(r, -1));
                if (pa) learn(minus(r, x));
                if (pb) learn(minus(r, y));
                return r;
            }
            default: {
                if (e->kind == ExprKind::BitOr || e->kind == ExprKind::BitXor)
                    if (proves(times(a, -1)) && proves(times(b, -1))) {
                        // No bit above the highest of either.
                        i64 m = 1;
                        while (m < big / 2 && !(proves(plus(a, 1 - m)) && proves(plus(b, 1 - m)))) m *= 2;
                        const Lin r = any_value(e);
                        learn(times(r, -1));
                        if (m < big / 2) learn(plus(r, 1 - m));
                        return r;
                    }
                return any_value(e);
            }
        }
    }

    Val cast(const Expr* e) {
        const StrictNote* forge = p.strict_forge(e);
        if (forge && forge->kind == Ann::Take) return take(e);
        Val v = eval(e->a);
        const Type *t = e->ty, *from = e->a->ty;
        if (t->is_ptr()) {
            if (forge) return forged(e, *forge, v);
            if (!from->is_ptr() && !(e->a->kind == ExprKind::Int && !e->a->ival)) {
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
        if (t->kind == TypeKind::Bool) {
            const Lin a = v.n;
            v.n = any_value(e);
            if (constant(a)) learn_equal(v.n, lin(a.c != 0));
            return v;
        }
        const bool written = v.n.written;
        if (!fits(v.n, t)) v.n = any_value(e);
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
                    flat(e->loc, "this makes up a writable view of a string's terminator, which nothing checks; do it in '__unsafe' code");
                r.kind = Ptr::Wide, r.off = lin(0);
                if (v.p.kind == Ptr::Terminated && v.p.base && is_const(v.p.off, 0)) {
                    r.known = true, r.cnt = lin_var(id(Known::Len, v.p.base));
                    if (n.kind == Ann::UnsafeToIndexable) r.cnt = plus(r.cnt, 1);
                    r.obj = v.p.obj, r.base = v.p.base;
                } else if (v.p.literal) {
                    r = v.p;
                }
                break;
            case Ann::UnsafeFromIndexable:
            case Ann::ForgeTerminated:
                flat(e->loc, "nothing checks that this pointer has a terminator; do it in '__unsafe' code");
                r.kind = Ptr::Terminated, r.off = lin(0);
                break;
            case Ann::ForgeSingle:
                flat(e->loc, "nothing checks that this points to an object; do it in '__unsafe' code");
                r = one_object(t);
                break;
            case Ann::ForgeBidi: {
                flat(e->loc, "nothing checks the length this makes up; do it in '__unsafe' code");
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
    void split(const Expr* e, BoundsState& no) {
        switch (e->kind) {
            case ExprKind::LogNot: {
                BoundsState yes;
                split(e->a, yes);
                no = std::move(st), st = std::move(yes);
                return;
            }
            case ExprKind::LogAnd: {
                BoundsState first;
                split(e->a, first);
                split(e->b, no);
                join(no, first);
                return;
            }
            case ExprKind::LogOr: {
                BoundsState rest, yes;
                split(e->a, rest);
                yes = exchange(st, std::move(rest));
                split(e->b, no);
                join(st, yes);
                return;
            }
            case ExprKind::Cond: {
                if (!e->ty->is_scalar()) break;
                BoundsState other, no_b, no_c;
                split(e->a, other);
                split(e->b, no_b);
                BoundsState yes = exchange(st, std::move(other));
                split(e->c, no_c);
                join(st, yes);
                no = joined(no_b, no_c);
                return;
            }
            case ExprKind::Comma: return void((eval(e->a), split(e->b, no)));
            case ExprKind::StmtExpr: return ++nested, stmt(e->body_stmt()), --nested, split(e->a, no);
            case ExprKind::Cast:
                if (e->ty->is_integer() && e->a->ty->is_integer() && (e->ty->kind == TypeKind::Bool || e->ty->size >= e->a->ty->size))
                    return split(e->a, no);
                break;
            case ExprKind::Call:
                if (e->fn && interner().name(e->fn->name).starts_with("__builtin_expect") && !e->args().empty())
                    return split(e->args()[0], no);
                break;
            case ExprKind::Eq:
            case ExprKind::Ne:
                if (e->b->kind == ExprKind::Int && !e->b->ival && e->a->ty->is_integer() && !wide_call(e->a)) {
                    split(e->a, no);
                    if (e->kind == ExprKind::Eq) swap(st, no);
                    return;
                }
                [[fallthrough]];
            case ExprKind::Lt:
            case ExprKind::Le:
            case ExprKind::Gt:
            case ExprKind::Ge: return compare(e, no);
            default: break;
        }
        const Val v = eval(e);
        no = st;
        if (!e->ty->is_integer() || !v.n.ok) return;
        equal_or_not(v.n, false);
        swap(st, no), equal_or_not(v.n, true), note_zero(e), swap(st, no);
    }
    // Learns l == 0 or l != 0.
    void equal_or_not(const Lin& l, bool equal) {
        if (!l.ok) return;
        if (equal) return learn(l), learn(times(l, -1));
        if (constant(l)) return void(st.live = st.live && l.c);
        if (proves(l)) learn(plus(l, 1));
        else if (proves(times(l, -1))) learn(plus(lin(1), l, -1));
        else if (l.n == 1 && !l.c && !contains(st.nonzero, l.t[0].v)) st.nonzero.push_back(l.t[0].v), sort(st.nonzero);
    }
    void compare(const Expr* e, BoundsState& no) {
        if (wide_call(e->a) && interner().name(e->a->fn->name).ends_with("cmp") && e->b->kind == ExprKind::Int && !e->b->ival) return compare_wide(e, no);
        Val a = eval(e->a);
        if (impure(e->b)) hold(a, e);
        const Val b = eval(e->b);
        no = st;
        if (!e->a->ty->is_integer() || !a.n.ok || !b.n.ok || collide(e->a, e->b)) return;
        const Lin d = minus(a.n, b.n), back = minus(b.n, a.n);
        auto in_no = [&](auto&& fn) { swap(st, no), fn(), swap(st, no); };
        switch (e->kind) {
            case ExprKind::Lt: learn(plus(d, 1)), in_no([&] { learn(back); }); return;
            case ExprKind::Le: learn(d), in_no([&] { learn(plus(back, 1)); }); return;
            case ExprKind::Gt: learn(plus(back, 1)), in_no([&] { learn(d); }); return;
            case ExprKind::Ge: learn(back), in_no([&] { learn(plus(d, 1)); }); return;
            default: break;
        }
        equal_or_not(d, true);
        in_no([&] { equal_or_not(d, false); });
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

    Val choose(const Expr* e) {
        BoundsState other;
        const i64 u = e->ty->is_ptr() ? unit_of(e->ty) : 1;
        const u32 seq = visits[e];
        split(e->a, other);
        Val v;
        auto arm = [&](const Expr* x, Val& out) {
            out = eval(x);
            const u32 now = visits[e];
            visits[e] = seq;
            if (e->ty->is_integer()) {
                const u32 r = slot(Known::Tmp, e, 1, wide_int(e->ty) ? nullptr : e->ty);
                kill(r), learn_equal(lin_var(r), out.n);
            } else if (e->ty->is_ptr()) {
                const u32 off = slot(Known::Hold, e, 2), cnt = slot(Known::Hold, e, 3);
                kill(off), kill(cnt);
                if (out.p.known) learn_equal(lin_var(off), divided(out.p.off, u)), learn_equal(lin_var(cnt), divided(out.p.cnt, u));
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
        // An arm that is null says nothing against the other.
        const bool only_c = b.p.kind == Ptr::Null || !b_runs, only_b = c.p.kind == Ptr::Null || !c_runs;
        if (only_c && !only_b) return c;
        if (only_b) return b;
        v.p = b.p;
        if (b.p.kind != c.p.kind) {
            // A literal beside a string is a string.
            if (b.p.kind == Ptr::Terminated && c.p.literal) return v;
            if (c.p.kind == Ptr::Terminated && b.p.literal) return v.p = c.p, v;
            if ((b.p.kind == Ptr::Terminated) != (c.p.kind == Ptr::Terminated))
                flat(e->loc, "one side of this '?:' is a string and the other is not; convert the string with '__null_terminated_to_indexable'");
            v.p.kind = Ptr::Wide;
        }
        v.p.known = b.p.known && c.p.known;
        v.p.off = lin_var(slot(Known::Hold, e, 2), u), v.p.cnt = lin_var(slot(Known::Hold, e, 3), u);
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
        const Known& k = known[v];
        // A bit-field keeps only its width.
        bool ok = l.ok;
        if (ok && k.lo != -none) ok = proves(plus(lin(k.lo), l, -1));
        if (ok && k.hi != none) ok = proves(plus(l, -k.hi));
        set(v, ok ? l : unknown());
    }
    void set(u32 v, const Lin& l) {
        if (!l.ok) return kill(v);
        i64 own = 0;
        for (u32 i = 0; i < l.n; ++i)
            if (l.t[i].v == v) own = l.t[i].k;
        if (own == 1 && l.n == 1) return shift(v, l.c);
        if (!own) {
            bool inside = false;
            for (u32 d : known[v].uses) inside |= contains_term(l, d);
            if (!inside) return kill(v), learn_equal(lin_var(v), l);
        }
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
        const i64 u = unit_of(t);
        const bool wide = s.kind == Ptr::Wide && !s.count && !s.unknown;
        const u32 off = id(Known::Off, at), cnt = id(Known::Cnt, at);
        const Lin o = v.known ? divided(v.off, u) : unknown();
        Lin n = v.known ? divided(v.cnt, u) : unknown();
        if (v.known && !n.ok && constant(v.cnt)) n = lin(floor_div(v.cnt.c, u));
        // The lengths may be in terms of the pointer's own old place.
        const u32 so = id(Known::Spare, off), sc = id(Known::Spare, cnt);
        const bool keep_cnt = wide && n.ok && n.n == 1 && n.t[0].v == cnt && n.t[0].k == 1 && !n.c;
        const bool shifted = wide && o.ok && o.n == 1 && o.t[0].v == off && o.t[0].k == 1 && keep_cnt;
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
        if (same_len) learn_equal(lin_var(id(Known::Len, at)), lin_var(same_len));
        PtrInfo& i = info(at);
        i.obj = own_obj ? 0 : v.obj, i.base = own_base ? 0 : v.base, i.local = v.local, i.mem = v.mem, i.from = v.from;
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
                flat(loc, "parameter {} of this function has other bounds than the pointer's type says, and a caller goes by the type; "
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
    };
    // v goes to a place declared as s.
    static bool other_end(const Ptr& x) {
        return x.type && x.level >= 0 && usize(x.level) < x.type->levels.size() && x.type->levels[usize(x.level)].has(Ann::TerminatedBy);
    }
    static bool volatile_in(const Expr* e) {
        if (!e) return false;
        if (e->kind == ExprKind::Var && (e->var->ty->vol || (e->var->ty->cv & Type::cv_volatile) || (e->var->cv & Var::obj_vol))) return true;
        return volatile_in(e->a) || volatile_in(e->b) || volatile_in(e->third());
    }
    void give(Val& v, const Said& s, const Type* t, const Expr* src, SrcLoc loc, Use use, const Site& site) {
        Ptr& x = v.p;
        if (x.kind == Ptr::Null || x.kind == Ptr::None || s.kind == Ptr::None || x.unchecked) return;
        const bool text_type = t->base->size == 1;
        switch (s.kind) {
            case Ptr::Single:
                if (x.kind == Ptr::Unsafe && use != Cast)
                    return flat(loc, "'{}' has no bounds ('__unsafe_indexable'), and this needs a pointer to a whole object; "
                                     "convert it in '__unsafe' code", text(src));
                if (x.kind == Ptr::Terminated && s.single_written) return;
                if (x.kind == Ptr::Terminated && text_type && use != Cast)
                    return flat(loc, "'{}' is a string, and this pointer would lose that; declare the destination '__null_terminated'", text(src));
                if (x.kind != Ptr::Wide || !proven) return;
                if (!x.known)
                    return unproven(loc, "cannot prove that '{}' points to a whole element, as a pointer without a length must: "
                                         "its length is not known here", text(src));
                if (!proves(times(x.off, -1)) || !below(plus(x.off, sized(t) ? i64(t->base->size) : 0), x.cnt))
                    unproven(loc, "cannot prove that '{}' points to a whole element, as a pointer without a length must; "
                                  "test the index against the length first", text(src));
                return;
            case Ptr::Terminated: return to_string(x, src, loc, use, site);
            case Ptr::Wide:
                if (x.kind == Ptr::Unsafe)
                    return flat(loc, "'{}' has no bounds ('__unsafe_indexable') to give this pointer", text(src));
                if (x.kind == Ptr::Terminated && use != Cast)
                    return flat(loc, "'{}' is a string, and finding its length means reading to the terminator; "
                                     "say so with '__null_terminated_to_indexable'", text(src));
                if (s.count && volatile_in(s.count))
                    return flat(loc, "the count of this pointer is 'volatile', so it can change between the bounds check and the use; remove 'volatile'");
                if (s.count) holds(x, site.bytes, src, loc, site);
                return;
            case Ptr::Unsafe:
                if (use != Argument || site.callee.empty()) return;
                if (x.kind == Ptr::Wide && !x.literal)
                    flat(loc, "'{}' has bounds, and '{}' would use it without them; use a function that takes the length", text(src), site.callee);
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
            return flat(loc, "'{}' has {} bytes here, and its count says {}", text(src), x.cnt.c - x.off.c, bytes.c);
        if (!proven) return;
        if (x.known && end.ok && proves(times(x.off, -1)) && proves(times(bytes, -1)) && below(end, x.cnt)) return;
        if (site.callee.empty())
            unproven(loc, "cannot prove that '{}' holds as many elements as its count says; assign a count it is known to hold", text(src));
        else
            unproven(loc, "cannot prove that '{}' holds as much as the size or count passed to '{}' with it; compare them before the call",
                     text(src), site.callee);
    }
    void to_string(const Ptr& x, const Expr* src, SrcLoc loc, Use use, const Site& site) {
        if (x.kind == Ptr::Terminated) return;
        if (x.literal && (is_const(x.off, 0) || use != Argument)) return;
        if (use != Argument || x.kind != Ptr::Wide)
            return flat(loc, "nothing shows that '{}' ends with a terminator; pass it to a function that takes a string, or declare it "
                             "'__null_terminated' where it comes from", text(src));
        if (!proven) return;
        const bool inside = x.known && proves(times(x.off, -1));
        for (const Zero& z : Vec<Zero>(st.zeros))
            if (inside && x.base && z.base == x.base
                && (z.pos ? below(x.off, lin_var(z.pos)) : is_const(x.off, 0) && proves(times(lin_var(z.cond), -1))))
                return;
        if (x.literal && inside && below(plus(x.off, 1), x.cnt)) return;
        unproven(loc, "cannot prove that a terminator lies within '{}'{}", text(src),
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
            else if (fd.ty->is_integer() && !wide_int(fd.ty) && followed(a) && followed(b)) set(num(a), lin_var(num(b)));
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
        equal_or_not(minus(a, b), true);
        in_no([&] { equal_or_not(minus(a, b), false); });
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
        if (l.local && !(v && escapes.contains(v))) {
            // A store by index into an array of a struct changes no field we follow, but may end a string.
            if (!l.at) {
                for (u32 q = 1; q < places.size(); ++q)
                    if (places[q].ty && places[q].ty->kind == TypeKind::Array && var_of(q) == v)
                        erase_if(st.zeros, [&](const Zero& z) { return z.base == q; });
                    else if (places[q].ty && places[q].kind == Cell::Field && places[q].ty->is_integer() && !t->is_ptr() && in_member_array(l) && var_of(q) == v)
                        kill(num(q));
            }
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
        Val v = eval(e->b);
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
            unproven(e->loc, "'{}' is part of a string, and this may overwrite its terminator; write through a pointer with a length", text(lv));
        if (!followed(l.at)) return store_through(l, t, 0);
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
        Val v = load(e->a, l), out;
        const Type* t = e->a->ty;
        const bool post = e->kind == ExprKind::PostInc;
        if (t->is_ptr()) {
            Val old = v;
            move(v, e->a, lin(e->ival), unit_of(t), e->loc, false);
            v.p.obj = 0;
            store(e, e->a, l, v);
            // The old pointer, as seen from the new one.
            out = old;
            if (old.p.known && l.at && said_place(l.at).kind == Ptr::Wide && !said_place(l.at).count) {
                const Val now = load(e->a, l);
                out.p.off = plus(now.p.off, -e->ival), out.p.cnt = now.p.cnt;
            }
            out.p.obj = 0, out.p.base = old.p.kind == Ptr::Terminated ? 0 : old.p.base;
            end(e);
            return post ? out : load(e->a, l);
        }
        if (!t->is_integer()) return store_through(l, t, 0), end(e), out;
        if (e->a->kind == ExprKind::Deref && is_text_store(l, e->a))
            flat(e->loc, "'{}' is part of a string, and counting it up or down may end the string early or remove its end; assign a character", text(e->a));
        const Lin next = plus(v.n, e->ival);
        const bool exact = fits(next, t);
        if (post && !exact) out.n = held(v.n, e, 5);
        v.n = exact ? next : unknown();
        store(e, e->a, l, v);
        const Lin now = followed(l.at) ? lin_var(num(l.at)) : any_value(e);
        if (!post) out.n = now;
        else if (exact) out.n = followed(l.at) ? plus(now, -e->ival) : any_value(e);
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
                flat(e->loc, "'_Take' of '{}' would lose its bounds: its length is not one field or a constant; "
                             "read the length into a local first", text(lv));
        }
        if (const StrictNote* n = p.strict_forge(e); n && n->by_address && s.count)
            flat(e->loc, "'_Take' of '{}' would lose its bounds: its length is read through the field's name; take the field itself", text(lv));
        hold(v, e);
        store_through(l, lv->ty, l.at);
        if (l.at) {
            forget_pointer(l.at);
            if (s.count && bare(s.count)->kind == ExprKind::Var)
                if (auto [sd, sym] = p.strict_field_of(bare(s.count)->var); sd)
                    if (const u32 n = field_named(places[l.at].up, sym); followed(n)) set(num(n), lin(0));
        }
        v.p.base = 0, v.p.obj = 0;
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
                if (fd.ty->is_struct() && field_at[i]) zeroed(field_at[i]);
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
                    flat(loc, "'{}' is given elements but has no length, so none could be read; declare one with '__counted_by(n)'", of_name(fd.name));
                if (n && !n->exprs.empty())
                    if (const Lin c = length(n->exprs[0], in); constant(c) && c.c != have * (n->kind == Ann::SizedBy ? fd.ty->base->size : 1))
                        flat(loc, "'{}' is given {} elements here, and its count says {}", of_name(fd.name), have, c.c);
            }
        for (usize i = 0; i < sd->fields.size(); ++i) {
            const Field& fd = sd->fields[i];
            const Expr* x = i < xs.size() && !left_out(xs[i]) ? xs[i] : nullptr;
            if (!fd.ty->is_ptr() || !x) continue;
            const StrictDecl* d = p.strict_ann(sd, fd);
            const Said s = said(d ? &d->type : nullptr, 0, fd.ty);
            callback(vals[i].p, d ? &d->type : nullptr, fd.ty, x->loc.line ? x->loc : list->loc);
            Site site;
            if (s.count) site.bytes = times(length(s.count, in), s.unit);
            give(vals[i], s, fd.ty, x, x->loc.line ? x->loc : list->loc, Initial, site);
        }
        if (at)
            for (usize i = 0; i < sd->fields.size(); ++i) {
                const Field& fd = sd->fields[i];
                if (!fd.name || !field_at[i]) continue;
                if (fd.ty->is_integer() && followed(field_at[i]) && !wide_int(fd.ty)) set_number(field_at[i], vals[i].n);
                else if (fd.ty->is_ptr()) set_pointer(field_at[i], vals[i].p);
                else if (fd.ty->is_struct() && vals[i].place && followed(vals[i].place)) copy_struct(field_at[i], vals[i].place);
            }
    }
    void zeroed(u32 at, int depth = 0) {
        const Type* t = places[at].ty;
        if (!t->sd || t->sd->is_union || depth > 4) return;
        for (const Field& fd : t->sd->fields) {
            if (!fd.name || fd.in_union) continue;
            const u32 k = child(at, Cell::Field, field_key(fd), t->sd, fd.ty);
            if (fd.ty->is_struct()) zeroed(k, depth + 1);
            else if (fd.ty->is_integer() && followed(k) && !wide_int(fd.ty)) set(num(k), lin(0));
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
        if (p.strict_in_unsafe(e)) return;
        deferred.push_back({e->loc, "'" + text(e->a) + "' and its count or pointer are only right together, so neither can be "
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
                    if (!part(k) && !p.strict_in_unsafe(parts[k]) && separating.insert(parts[k]).second)
                        deferred.push_back({parts[k]->loc, "this stands between a pointer and its count, which are set together: move it before or "
                                                           "after them, or use '_Set'"});
            }
        }
    }
    UnorderedSet<const Expr*> separating;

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
            if (g.array && !hidden) {
                // The count of a trailing array describes memory that already exists.
                const Expr* owner = names[i].base && names[i].base->kind == ExprKind::Deref ? names[i].base->a : nullptr;
                const bool fresh_base = owner && i > 0 && parts[i - 1]->kind == ExprKind::Assign && same(parts[i - 1]->a, owner);
                // At run time Safe C checks that the length only shrinks.
                if (owner && !fresh_base && !proven && parts[i]->kind == ExprKind::Assign && !reads_member(parts[i]->b, names[i].sym)) continue;
                if (owner && !fresh_base)
                    deferred.push_back({parts[i]->loc, what + " is the length of the array at the end of its struct, so it can only be set right "
                                                              "after the pointer to the struct is"});
                else if (owner && proven)
                    deferred.push_back({parts[i]->loc, "cannot prove that the array at the end of the struct has as many elements as " + what + " says"});
            }
            if (g.size() < 2) continue;
            if (names[i].base && impure(names[i].base)) {
                if (!hidden)
                    deferred.push_back({parts[i]->loc, "a pointer and its count are set together, through a plain variable; "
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
            if (hidden) continue;
            if (!missing.empty())
                deferred.push_back({parts[i]->loc, "a pointer and its count are set together: assign '" + missing + "' next to " + what});
            else if (twice)
                deferred.push_back({parts[i]->loc, what + " is assigned twice where a pointer and its count are set together"});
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
        if (c.name.starts_with("__builtin_expect") && !args.empty()) {
            Val v = eval(args[0]);
            for (usize i = 1; i < args.size(); ++i) eval(args[i]);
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
            site.callee = callee;
            if (s.count) site.bytes = times(length(s.count, in), s.unit);
            if (c.system && !(pt && !pt->levels.empty() && read(pt->levels[0], t).kind != Ptr::None))
                for (const LibSize& z : lib_sizes)
                    if (z.name == c.name && usize(z.ptr) == i && usize(z.size) < numbers.size()) {
                        s.kind = Ptr::Wide, s.count = a;
                        site.bytes = z.times >= 0 && usize(z.times) < numbers.size() ? times_known(numbers[usize(z.size)], numbers[usize(z.times)]) : numbers[usize(z.size)];
                    }
            if (s.kind == Ptr::Unsafe && (c.name == "free" || (vals[where[i]].p.kind == Ptr::Terminated && compares_strings(c.name)))) continue;
            if (s.kind == Ptr::Unsafe && vals[where[i]].p.kind == Ptr::Terminated && !vals[where[i]].p.literal) {
                flat(loc, "'{}' is a string, and '{}' would read it with no limit; use a function that takes a string", text(a), callee);
                continue;
            }
            if (c.system && c.name == "free") continue;
            if (nested_mismatch(a, t, pt)) {
                const int was = exchange(quiet, 0); // the caller's pointer would be left wrong in __unsafe too
                flat(loc, "'{}' keeps bounds next to its pointer, and '{}' would store a pointer without them; "
                          "declare it with the annotation the parameter has", text(bare(a)->a), callee);
                quiet = was;
                continue;
            }
            if (c.system && (c.name == "strncmp" || c.name == "strncasecmp") && vals[where[i]].p.kind == Ptr::Wide && !vals[where[i]].p.literal) {
                flat(loc, "'{}' reads until a terminator, and '{}' is a buffer that need not have one: use 'memcmp' to compare the start of a buffer", callee, text(a));
                continue;
            }
            // It stops at the terminator or at its limit, whichever comes first.
            if (c.system && c.name == "strnlen" && !other_end(vals[where[i]].p)
                && (vals[where[i]].p.kind == Ptr::Terminated || vals[where[i]].p.ended)) continue;
            if (s.kind == Ptr::Terminated && vals[where[i]].p.kind == Ptr::Wide && !vals[where[i]].p.literal) as_string(e, c, where, i, vals[where[i]].p, loc);
            give(vals[where[i]], s, t, a, loc, Argument, site);
        }
        if (takes_character(c.name) && !numbers.empty() && proven
            && !(proves(plus(lin(-1), numbers[0], -1)) && proves(plus(numbers[0], -255))))
            unproven(args[where[0]]->loc.line ? args[where[0]]->loc : e->loc,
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
                        flat(e->loc, "{} with no width can write past the end of the buffer; write the width, as in {} for 16 bytes", "'%s' or '%['", "'%15s'");
                    break;
                }

        // What it leaves behind.
        if (c.system && writes_nothing(c.name)) {
        } else if (c.system && writes_arguments(c.name)) {
            for (usize i = 0; i < where.size(); ++i) {
                const Type* t = args[where[i]]->ty;
                if (!t->is_ptr() || to_const(t) || opaque_file(t)) continue;
                written_by_call(vals[where[i]].p, holds_pointer(t->base));
            }
        } else if (!(fn->attrs & FnAttr::Const)) {
            wrote({});
        }
        if (stops_here(fn)) st.live = false;
        return result(e, c, vals, where, numbers, in);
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
        return t->base->sd && among(interner().name(t->base->sd->name), names);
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

    static bool keeps_string(StringView n) {
        static constexpr StringView names[] = {"strtok", "strtok_r", "strsep", "setenv", "putenv", "setbuf", "setvbuf"};
        return among(n, names);
    }
    static bool reads_string(StringView n) {
        static constexpr StringView names[] = {"strlen", "strnlen", "strcmp", "strncmp", "strcasecmp", "strncasecmp", "strcoll", "strchr",
            "strrchr", "strstr", "strspn", "strcspn", "strpbrk", "strdup", "strndup", "strcpy", "strcat", "strlcpy", "strlcat", "puts",
            "fputs", "printf", "fprintf", "snprintf", "sprintf", "dprintf", "vprintf", "vfprintf", "vsnprintf", "sscanf", "atoi", "atol",
            "atoll", "atof", "strtol", "strtoll", "strtoul", "strtoull", "strtod", "strtof", "strtold", "getenv", "fopen", "freopen",
            "remove", "rename", "access", "open", "stat", "lstat", "mkdir", "rmdir", "unlink", "chdir", "system", "perror"};
        return among(n, names);
    }
    // i counts from the first parameter in the source.
    bool only_for_call(const Func* fn, u32 i, Vec<Pair<const Func*, u32>>& seen) const {
        if (const StrictType* t = p.strict_param(fn, i); t && any_of(t->levels, [](const StrictLevel& l) { return l.has(Ann::Noescape); })) return true;
        const StringView n = interner().name(fn->name);
        if (keeps_string(n)) return false;
        if (reads_string(n) || fn->runtime || p.strict_declared_outside(fn->loc.line)) return true;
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
                        static constexpr StringView prints[] = {"printf", "fprintf", "snprintf", "sprintf", "dprintf", "sscanf"};
                        if (!e->fn || e->fn->dispatcher) out.kept = true;
                        else if (i < e->fn->ty->params.size()) out.passed.push_back({e->fn, i - e->fn->hidden});
                        else out.kept |= !among(interner().name(e->fn->name), prints);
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
            flat(loc, "'{}' may keep the pointer to '{}', and a later write to the buffer could erase its terminator; "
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
            static constexpr StringView fresh_result[] = {"strdup", "strndup", "getenv", "strcpy", "strcat"};
            if (e->ty->is_ptr() && e->ty->base->kind == TypeKind::Char && !among(c.name, fresh_result))
                flat(loc, "what '{}' returns points into '{}', which can still be changed, so it is not a string; search a string instead",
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
                flat(loc, "the result may be a string inside '{}', which can still be changed; pass a string, or copy it first", text(src));
        }
        for (usize k = 0; k < where.size(); ++k) {
            if (k == i) continue;
            const Expr* o = args[where[k]];
            const SrcLoc at = o->loc.line ? o->loc : e->loc;
            Effects fx;
            effects(o, fx);
            const bool sets = fx.mem_write || !fx.field_writes.empty() || any_of(fx.writes, [](const Var* v) { return !v->is_temp; });
            if (sets || (!ours && calls_ours(*this, o))) flat(at, "'{}' could change '{}' after its terminator was found; do it before the call", text(o), text(src));
            const Type* ot = o->ty;
            const Type* rt = ot->is_ptr() ? ot->base : ot;
            if (!opaque_struct(rt) && holds_writable(rt)) {
                const StrictLevel* rec = rt->sd ? p.strict_ann(rt->sd) : nullptr;
                const Var* root = starts_from(o, true);
                if ((rec && rec->has(Ann::View)) || (root && root == starts_from(src, true))) {
                    flat(at, "'{}' holds a pointer that could change '{}' after its terminator was found; pass a string, or drop the writable pointer",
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
            if (bytes && !apart) flat(at, "'{}' could change '{}' after its terminator was found; pass a string, or a local array no other argument reaches", text(o), text(src));
        }
        if (!c.system && !ours)
            flat(loc, "'{}' could change '{}' after its terminator was found, as it is not a local array; pass a string", c.pointer ? String("this function") : String(c.name), text(src));
    }
    bool opaque_struct(const Type* t) const { return !t->sd || !t->sd->def_pos || p.strict_declared_outside(p.toks_[t->sd->def_pos].line); }
    // '&local' where the callee stores a pointer: a local pointer keeps its bounds beside it.
    bool nested_mismatch(const Expr* a, const Type* t, const StrictType* pt) const {
        a = bare(a);
        if (a->kind != ExprKind::AddrOf || a->a->kind != ExprKind::Var || !a->a->ty->is_ptr() || !t->base->is_ptr()) return false;
        const Var* var = a->a->var;
        if (var->global || is_param(var) || a->a->ty->base->kind == TypeKind::Func || opaque(a->a->ty->base)) return false;
        const StrictDecl* d = p.strict_ann(var);
        if (d && !d->type.levels.empty() && read(d->type.levels[0], a->a->ty).kind != Ptr::None) return false;
        if (auto it = var_kinds.find(var); it != var_kinds.end() && it->second == Ptr::Terminated) return false;
        const Said s = said(pt, 1, t->base);
        return s.kind == Ptr::Terminated || s.kind == Ptr::Unsafe || s.kind == Ptr::Single;
    }

    Val result(const Expr* e, const Callee& c, const Vec<Val>& vals, const Vec<u32>& where, const Vec<Lin>& numbers, const Scope& in) {
        Val v;
        const Type* t = e->ty;
        if (t->is_integer()) {
            if (c.system && c.name == "strlen" && !where.empty()) {
                const Ptr& s = vals[where[0]].p;
                if (s.kind == Ptr::Terminated && s.base && is_const(s.off, 0)) return v.n = lin_var(id(Known::Len, s.base)), v;
            }
            v.n = any_value(e);
            if (!c.system) return v;
            if (c.name == "__ftl_sink_close" && sink.second && sink.first == vals[0].p.local) st.zeros.push_back({sink.second, 0, v.n.t[0].v});
            static constexpr StringView chars[] = {"getc", "fgetc", "getchar"}, counts[] = {"read", "pread", "recv", "recvfrom"};
            if (among(c.name, chars)) learn(plus(v.n, -255)), learn(plus(lin(-1), v.n, -1));
            if (among(c.name, counts) && numbers.size() > 2) learn(minus(v.n, numbers[2])), learn(plus(lin(-1), v.n, -1));
            if ((c.name == "fread" || c.name == "fwrite") && numbers.size() > 2) learn(minus(v.n, numbers[2]));
            if (c.name == "strnlen" && numbers.size() > 1) learn(minus(v.n, numbers[1]));
            // snprintf ends what it writes unless it fails.
            if (c.name == "snprintf" && !where.empty() && numbers.size() > 1) {
                const Ptr& s = vals[where[0]].p;
                if (s.known && s.base && is_const(s.off, 0) && proves(plus(lin(1), numbers[1], -1))) st.zeros.push_back({s.base, 0, v.n.t[0].v});
            }
            return v;
        }
        if (!t->is_ptr() || t->base->kind == TypeKind::Func) return v;
        const StrictType* rt = c.type ? &c.type->ret : nullptr;
        Said s = said(rt, 0, t);
        // The C library's own headers don't say it, the standard does: these return a string or null.
        static constexpr StringView strings[] = {"getenv", "strdup", "strndup", "strerror", "strsignal", "setlocale", "ctime", "asctime", "gai_strerror", "realpath"};
        if (c.system && s.kind == Ptr::Single && t->base->kind == TypeKind::Char && among(c.name, strings)) s.kind = Ptr::Terminated;
        // From inside the string they were given to the same terminator.
        static constexpr StringView inside[] = {"strchr", "strrchr", "strstr", "strpbrk"};
        if (c.system && s.kind == Ptr::Single && !where.empty() && among(c.name, inside) && vals[where[0]].p.kind == Ptr::Terminated) s.kind = Ptr::Terminated;
        v.p = declared(s, t, in, 0);
        v.p.type = rt, v.p.level = 0;
        if (c.pointer) return v;
        Lin size = unknown();
        if (c.name == "malloc" && !numbers.empty()) size = numbers[0];
        if (c.name == "calloc" && numbers.size() > 1) size = times_known(numbers[0], numbers[1]);
        if ((c.name == "realloc" || c.name == "aligned_alloc") && numbers.size() > 1) size = numbers[1];
        if (c.name == "__ftl_alloc") size = vla_size(e, numbers);
        const bool allocates = c.name == "malloc" || c.name == "calloc" || c.name == "realloc" || c.name == "aligned_alloc" || c.name == "__ftl_alloc";
        bool promised = false;
        if (const auto [a, b] = c.fn ? p.strict_alloc_size(c.fn) : Pair<int, int>{}; a > 0 && s.kind == Ptr::Single) {
            promised = true;
            const auto arg = [&](int k) { return usize(k) <= numbers.size() ? numbers[usize(k) - 1] : unknown(); };
            size = b ? times_known(arg(a), arg(b)) : arg(a);
        }
        if (!(allocates && c.system) && !promised) return v;
        v.p.kind = Ptr::Wide, v.p.counted = true, v.p.off = lin(0), v.p.cnt = size, v.p.known = size.ok;
        v.p.mem = c.name == "realloc" ? Mem::Any : Mem::Alloc;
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
        const Lin a = e->a ? length(e->a, in) : unknown(), b = e->b ? length(e->b, in) : unknown();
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
                unproven(e->loc, "cannot prove '{}', which '{}' requires of every caller; test it before the call", text(what), of_name(fn->name));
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
        const usize n = max(st.lo.size(), st.hi.size());
        for (u32 v = 1; v < known.size(); ++v)
            if (over(v) && !known[v].uses.empty()) kill(v);
        for (u32 v = 1; v < n; ++v)
            if (over(v)) {
                if (v < st.lo.size()) st.lo[v] = -none;
                if (v < st.hi.size()) st.hi[v] = none;
            }
        erase_if(st.facts, [&](const Fact& x) { return over(x.x) || over(x.y); });
        erase_if(st.nonzero, over);
    }

    void loop(const Expr* cond, const Stmt* body, const Expr* step, bool test_first) {
        BoundsState head = st;
        const bool report = exchange(settled, false);
        BoundsState out;
        auto round = [&] {
            out = dead();
            BoundsState again = dead(), no = dead();
            if (test_first && cond) split(cond, no), join(out, no);
            breaks.push_back(&out), continues.push_back(&again);
            stmt(body);
            breaks.pop_back(), continues.pop_back();
            join(st, again);
            if (!test_first && cond) split(cond, no), join(out, no);
            if (step) eval(step);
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
                head.lo.clear(), head.hi.clear(), head.facts.clear(), head.nonzero.clear(), head.zeros.clear(), head.ptrs.clear();
            }
            if (i > 62) break;
        }
        settled = report;
        if (report) {
            st = head;
            visits = at_entry;
            round();
        }
        st = std::move(out);
    }

    void arrive(i64 label) {
        BoundsState& at = labels.try_emplace(label, dead()).first->second;
        BoundsState next = pass > 3 ? widened(at, st) : joined(at, st);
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
            case StmtKind::Expr: return void(eval(s->expr));
            case StmtKind::Decl: return declare(s);
            case StmtKind::If: {
                stmt(s->init);
                BoundsState no;
                split(s->expr, no);
                stmt(s->body);
                BoundsState yes = exchange(st, std::move(no));
                stmt(s->else_stmt());
                join(st, yes);
                return;
            }
            case StmtKind::While: return stmt(s->init), loop(s->expr, s->body, nullptr, true);
            case StmtKind::DoWhile: return loop(s->expr, s->body, nullptr, false);
            case StmtKind::For: return stmt(s->init), loop(s->expr, s->body, s->step_expr(), true);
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
                Val on = eval(s->expr);
                on.n = held(on.n, s->expr, 0);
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
                if (!s->is_default && switches.back().on.ok) {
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
                flat(d->loc, "the length of '{}' is '{}', which is not declared in the same block; copy it into a local next to '{}'",
                     of_name(v->name), of_name(w->name), of_name(v->name));
        if (!scopes.empty()) scopes.back().push_back(v);
    }
    // A local that says nothing of its own takes the kind of what it starts with.
    void declare_pointer(const Expr* e, const Var* v, u32 at) {
        ++visits[e];
        Val x = eval(e->b);
        const StrictDecl* d = p.strict_ann(v);
        const bool says = d && !d->type.levels.empty() && read(d->type.levels[0], v->ty).kind != Ptr::None;
        if (!says && x.p.kind == Ptr::Terminated && v->ty->base->size == 1) var_kinds[v] = Ptr::Terminated;
        if (!says && x.p.kind == Ptr::Unsafe) var_kinds[v] = Ptr::Unsafe;
        if (!says && x.p.ended)
            flat(e->b->loc.line ? e->b->loc : e->loc, "'{}' is a string, and finding its length means reading to the terminator; "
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
        if (s->kind == StmtKind::Decl && s->expr && s->expr->kind == ExprKind::Assign) look_over(s->expr->b);
        else look_over(s->expr);
        look_over(s->init), look_over(s->body), look_over(s->else_stmt()), look_over(s->step_expr());
        for (const Stmt* x : s->list()) look_over(x);
    }
    // A variable whose address goes anywhere but straight into an access can be reached by others.
    void look_over(const Expr* e) {
        if (!e) return;
        // 'q += 1' is q = q + 1: q still points into what it started with.
        if (e->kind == ExprKind::Assign && e->a->kind == ExprKind::Var && !(e->b->a && bare(e->b)->a && bare(bare(e->b)->a)->kind == ExprKind::Var && bare(bare(e->b)->a)->var == e->a->var))
            assigned.insert(e->a->var);
        if (e->kind == ExprKind::Deref) {
            const Expr* a = e->a;
            if ((a->kind == ExprKind::Add || a->kind == ExprKind::Sub) && a->ty->is_ptr()) {
                look_over(a->b);
                a = a->a;
            }
            if (a->kind == ExprKind::AddrOf) return look_over(a->a);
            return look_over(a);
        }
        if (e->kind == ExprKind::AddrOf) {
            const Expr* r = e->a;
            while (r->kind == ExprKind::Member) r = r->a;
            if (r->kind == ExprKind::Deref && r->a->kind == ExprKind::Var && r->a->var->ty->kind == TypeKind::Ref) r = r->a;
            if (r->kind == ExprKind::Var) escapes.insert(r->var);
        }
        look_over(e->a), look_over(e->b), look_over(e->third());
        for (const Expr* a : e->args()) look_over(a);
        look_over(e->body_stmt());
    }

    void enter() {
        st = {};
        visits.clear();
        frozen.clear(), pending.clear();
        for (const Var* v : f->params) {
            const u32 at = root(v);
            if (!v->ty->is_ptr()) continue;
            const Said s = said_place(at);
            if (s.kind == Ptr::Wide && s.count) declared(s, v->ty, {}, at);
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
                    flat(loc, "the row length of '{}' is another parameter, which nothing checks; pass one row at a time, or a flat array with "
                              "'__counted_by(rows * cols)'", of_name(v->name));
                    break;
                }
            const StrictDecl* d = p.strict_ann(v);
            if (const StrictNote* n = d ? count_note(&d->type) : nullptr)
                if (any_of(n->exprs, [](const Expr* x) { return bare(x)->kind == ExprKind::Deref; }))
                    flat(loc, "the count of '{}' is behind a pointer, where it can be changed through another name; pass it by value and "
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
        if (!stable) return error(f->loc, "this function is too complicated to prove its bounds; split it up");
        settled = true;
        parameters();
        for (const Later& x : deferred) flat(x.loc, "{}", x.msg);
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
        if (pre) error(pre->loc, "'_Pre' only applies to functions: it is what their callers prove");
        return;
    }
    const String name(interner().name(f->name));
    Vec<Ann> kinds;
    for (Ann a : {Ann::BoundsProven, Ann::BoundsUnproven, Ann::NoBoundsChecks})
        if (d.own.has(a) || (before && before->own.has(a))) kinds.push_back(a);
    if (kinds.size() > 1 && (!before || any_of(kinds, [&](Ann a) { return !before->own.has(a); })))
        error(d.loc, "'{}' has two bounds annotations, '{}' and '{}', which say different things; keep one", name, ann_info(kinds[0]).text,
              ann_info(kinds[1]).text);
    if (!pre) return;
    if (name == "main") return error(pre->loc, "'main' has no caller to prove its '_Pre'; test the condition in its body");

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
        if (why && report) error(n.loc, "'{}' cannot be in a '_Pre': {}", n.text, why);
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
        return why ? Vec<PreAtom>() : out;
    };
    const Vec<PreAtom> now = atoms(d, *pre, true);
    if (now.empty() || (!before && !strict_.plain_funcs.contains(f))) return;
    const StrictNote* first = before ? before->own.get(Ann::Pre) : nullptr;
    if (!first || atoms(*before, *first, false) != now)
        error(pre->loc, "this '_Pre' differs from the first declaration of '{}', which callers above it went by; write the same one there", name);
}

}
