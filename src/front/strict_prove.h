// MIT License, see LICENSE
// --strict: what follows from what is known of the integers of a function.
//
// A value is 'k*v + c' over variables that stand for whole numbers, and a fact is 'x - y <= c' or a limit 'lo <= v <= hi'.
// Everything that follows from the facts is worked out when one is learned. Nothing here knows about the syntax tree or the
// flow graph: strict_bounds.cpp says what each step makes true.
//
// This is Safe C's prover, step for step: a stronger one would accept what it refuses.

#pragma once
#include "front/ast.h"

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
    LinTerm t[most]; // only the first n are set, and only those are copied
    u32 n = 0;
    bool ok = true;       // false: nothing is known of the value
    bool written = false; // a constant in the source, not one found by following values
    i64 c = 0;
    Lin() = default;
    Lin(const Lin& o) : n(o.n), ok(o.ok), written(o.written), c(o.c) { std::copy(o.t, o.t + n, t); }
    Lin& operator=(const Lin& o) {
        n = o.n, ok = o.ok, written = o.written, c = o.c;
        if (this != &o) std::copy(o.t, o.t + n, t);
        return *this;
    }
    bool operator==(const Lin& o) const { return ok == o.ok && (!ok || (c == o.c && n == o.n && written == o.written && std::equal(t, t + n, o.t))); }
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

// The facts of a state, in rows by x and each sorted by y. In a long function nearly every state knows nearly the same,
// so a row is shared until one of its owners writes to it.
class Pairs {
public:
    struct To {
        u32 y;
        i64 c;
        bool operator==(const To&) const = default;
    };
    using Row = Vec<To>;
    using Ref = Shared<Row>;

    // Null for an x with no facts.
    const Ref& row(u32 x) const {
        static const Ref nothing;
        auto it = place(x);
        return it != rows.end() && it->first == x ? it->second : nothing;
    }
    static const To* find(const Row& r, u32 y) {
        auto it = std::ranges::lower_bound(r, y, {}, &To::y);
        return it != r.end() && it->y == y ? &*it : nullptr;
    }
    i64 at(u32 x, u32 y) const {
        const Ref& r = row(x);
        const To* t = r ? find(*r, y) : nullptr;
        return t ? t->c : none;
    }
    void put(u32 x, u32 y, i64 c) {
        auto it = rows.begin() + (place(x) - rows.cbegin());
        if (it == rows.end() || it->first != x) it = rows.insert(it, {x, std::make_shared<Row>()});
        Row& r = own(it->second);
        auto t = std::ranges::lower_bound(r, y, {}, &To::y);
        if (t != r.end() && t->y == y) t->c = min(t->c, c);
        else r.insert(t, {y, c});
    }
    // For a new set that is built in order.
    void append(u32 x, Ref r) {
        if (r && !r->empty()) rows.emplace_back(x, std::move(r));
    }
    const Vec<Pair<u32, Ref>>& all() const { return rows; }
    // fn(x, c) for each x - y <= c, by x.
    template <class F>
    void into(u32 y, F&& fn) const {
        for (const auto& [x, r] : rows)
            if (const To* t = find(*r, y)) fn(x, t->c);
    }
    // keep(x, t) may change t.c, and says whether the fact stays. whole(x, row) is true of a row that stays as it is.
    template <class F, class G>
    void edit(F&& keep, G&& whole) {
        erase_if(rows, [&](auto& row) {
            auto& [x, r] = row;
            if (whole(x, r)) return false;
            for (usize i = 0; i < r->size(); ++i) {
                To t = (*r)[i];
                if (keep(x, t) && t == (*r)[i]) continue;
                Row now(r->begin(), r->begin() + isize(i));
                for (; i < r->size(); ++i)
                    if (t = (*r)[i]; keep(x, t)) now.push_back(t);
                if (now.empty()) return true;
                r = std::make_shared<Row>(std::move(now));
                break;
            }
            return false;
        });
    }
    void drop(u32 v) {
        edit([&](u32 x, const To& t) { return x != v && t.y != v; }, [&](u32 x, const Ref& r) { return x != v && !find(*r, v); });
    }
    bool operator==(const Pairs& b) const {
        return rows.size() == b.rows.size() && std::equal(rows.begin(), rows.end(), b.rows.begin(), [](const auto& x, const auto& y) {
            return x.first == y.first && (x.second == y.second || *x.second == *y.second);
        });
    }

private:
    Vec<Pair<u32, Ref>> rows; // none empty
    Vec<Pair<u32, Ref>>::const_iterator place(u32 x) const { return std::ranges::lower_bound(rows, x, {}, &Pair<u32, Ref>::first); }
    static Row& own(Ref& r) {
        if (r.use_count() > 1) r = std::make_shared<Row>(*r);
        return *r;
    }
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
    bool passes = false; // the value of an expression, or a sum of one: gone when the expression is over
};

// lo <= v <= hi
struct Limit {
    u32 v;
    i64 lo = -none, hi = none;
    bool operator==(const Limit&) const = default;
};

// What was known before the first sum of an expression that is worked out on the spot.
struct Spot {
    u32 id;
    Vec<Limit> limits;
    Pairs facts;
};

// What is known at one point of the function. 'live' is false where no path arrives: there everything holds.
struct Facts {
    bool live = true;
    Vec<Limit> limits; // sorted by v; none that says nothing
    Pairs facts;
    // The variables whose limits or facts may say more since two paths last met. A fact of two others says more than
    // their limits do, so where paths meet it needs no second look.
    Vec<u32> touched;
    Vec<u32> passing; // those with limits or facts that are gone when an expression is over, and maybe some more
    Vec<u32> nonzero;
    Vec<Spot> spots;
};

struct Prover {
    Facts* st = nullptr; // the state of the step being run
    Vec<Known> known{Known{Known::Num}}; // 0 is the number 0
    UnorderedMap<u64, u32> ids;

    // ---- Names for what is known

    u32 id(Known::Kind kind, u32 a, u32 b = 0, const Type* ty = nullptr, u8 bits = 0) {
        const u64 key = u64(kind) << 60 | u64{a} << 30 | b;
        auto [it, fresh] = ids.try_emplace(key, u32(known.size()));
        if (!fresh) return it->second;
        Known k{kind, a, b};
        k.ty = ty;
        if (kind == Known::Len) k.lo = 0, k.ty = Types::ulong_type;
        if (ty) range(ty, bits, k.lo, k.hi);
        known.push_back(std::move(k));
        if (kind >= Known::Sum) known[a].uses.push_back(it->second), known[b].uses.push_back(it->second);
        known.back().passes = kind >= Known::Sum ? known[a].passes || known[b].passes : kind == Known::Tmp || kind == Known::Hold || kind == Known::Spare;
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

    static bool past(i64 a, i64 b, i64& r) { return __builtin_add_overflow(a, b, &r) || r > big || r < -big; }
    static bool past_times(i64 a, i64 b, i64& r) { return __builtin_mul_overflow(a, b, &r) || r > big || r < -big; }

    // What is known, and nothing more: a type's own limits hold only once they were said ('ranged').
    // This whole part is Safe C's prover, step for step: a stronger one would accept what it refuses.
    i64 lo(u32 v) const { return lo(*st, v); }
    i64 hi(u32 v) const { return hi(*st, v); }
    static const Limit* limit(const Facts& s, u32 v) {
        auto it = std::ranges::lower_bound(s.limits, v, {}, &Limit::v);
        return it != s.limits.end() && it->v == v ? &*it : nullptr;
    }
    static i64 lo(const Facts& s, u32 v) {
        const Limit* x = v ? limit(s, v) : nullptr;
        return !v ? 0 : x ? x->lo : -none;
    }
    static i64 hi(const Facts& s, u32 v) {
        const Limit* x = v ? limit(s, v) : nullptr;
        return !v ? 0 : x ? x->hi : none;
    }
    Limit& limit_of(u32 v) {
        auto it = std::ranges::lower_bound(st->limits, v, {}, &Limit::v);
        if (it == st->limits.end() || it->v != v) it = st->limits.insert(it, Limit{v});
        if (st->touched.empty() || st->touched.back() != v) st->touched.push_back(v);
        note(v);
        return *it;
    }
    void note(u32 v) {
        if (known[v].passes && (st->passing.empty() || st->passing.back() != v)) st->passing.push_back(v);
    }

    // ---- Facts

    static i64 implied(i64 h, i64 l) {
        i64 r;
        return h == none || l == -none || past(h, -l, r) ? none : r;
    }
    // The least c for which x - y <= c is known, or none.
    static i64 apart(const Facts& s, u32 x, u32 y) {
        if (x == y) return 0;
        const i64 c = implied(hi(s, x), lo(s, y));
        return x && y ? min(c, s.facts.at(x, y)) : c;
    }
    // x - y <= c, and all that follows from it. A variable 0 is the number 0.
    void pair(u32 x, u32 y, i64 c) {
        if (!st->live || c > big || c < -big) return;
        if (x == y) return void(st->live = c >= 0);
        if (apart(*st, x, y) <= c) return;
        Vec<Pair<u32, i64>> before{{x, 0}}, after{{y, 0}};
        if (x && lo(x) != -none) before.push_back({0, -lo(x)});
        if (y && hi(y) != none) after.push_back({0, hi(y)});
        if (x) st->facts.into(x, [&](u32 w, i64 cw) { before.push_back({w, cw}); });
        if (const Pairs::Ref r = st->facts.row(y))
            for (const Pairs::To& t : *r) after.push_back({t.y, t.c});
        Vec<Fact> fresh;
        for (auto [a, ka] : before)
            for (auto [b, kb] : after) {
                i64 t, r;
                if (past(ka, c, t) || past(t, kb, r)) continue;
                if (a == b) {
                    if (r < 0) return void(st->live = false);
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
        // Those of one x are together. Most are known already, so its row is read once and written only for the others.
        for (usize i = 0; i < fresh.size();) {
            const u32 a = fresh[i].x;
            const Pairs::Ref have = st->facts.row(a);
            const i64 h = hi(a);
            for (; i < fresh.size() && fresh[i].x == a; ++i) {
                const Fact& z = fresh[i];
                const Pairs::To* t = have ? Pairs::find(*have, z.y) : nullptr;
                if (z.c >= (t ? t->c : none) || z.c >= implied(h, lo(z.y))) continue;
                st->facts.put(a, z.y, z.c), note(a), note(z.y);
            }
        }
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
        if (const Limit* x = limit(*st, v)) st->limits.erase(st->limits.begin() + (x - st->limits.data()));
        st->facts.drop(v);
        erase_if(st->nonzero, [&](u32 x) { return x == v; });
    }
    void drop_all(u32 v) {
        drop_var(v);
        const Vec<u32> uses = known[v].uses;
        for (u32 d : uses) drop_all(d);
    }
    // v gets a value nothing is known of. A sum it is part of holds on for a variable that equals v.
    void kill(u32 v) {
        const Known::Kind kind = known[v].kind;
        if (st->live && kind == Known::Num && !known[v].uses.empty()) {
            u32 e = 0;
            any_from(v, false, [&](u32 w, i64 c) { return w && !c && apart(*st, w, v) == 0 && !depends(w, v) && (e = w); });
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
        if (limit(*st, v)) {
            Limit& x = limit_of(v);
            move(x.lo, c), move(x.hi, c);
            if (x.lo == none) x.lo = -none;
            if (x.hi == -none) x.hi = none;
            if (x.lo == -none && x.hi == none) st->limits.erase(st->limits.begin() + (&x - st->limits.data()));
        }
        st->touched.push_back(v);
        st->facts.edit([&](u32 x, Pairs::To& t) {
            if (x == v) move(t.c, c);
            else if (t.y == v) move(t.c, -c);
            return t.c != -none && t.c != none;
        }, [&](u32 x, const Pairs::Ref& r) { return x != v && !Pairs::find(*r, v); });
        const Vec<u32> uses = known[v].uses;
        for (u32 d : uses) {
            const Known& k = known[d];
            if (k.kind == Known::Diff && k.a == k.b) continue;
            shift(d, k.kind == Known::Diff && k.b == v ? -c : c);
        }
        erase_if(st->nonzero, [&](u32 x) { return x == v; });
    }

    u32 made(Known::Kind kind, u32 a, u32 b) const {
        if (kind == Known::Sum && a > b) swap(a, b);
        auto it = ids.find(u64(kind) << 60 | u64{a} << 30 | b);
        return it == ids.end() ? 0 : it->second;
    }
    u32 make(Known::Kind kind, u32 a, u32 b) {
        const u32 v = kind == Known::Sum ? id(kind, min(a, b), max(a, b)) : id(kind, a, b);
        return known[v].kept |= keeping, v;
    }
    // One made for a check elsewhere is not there for this one.
    bool usable(u32 sum) const { return any_sum || known[sum].kept; }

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
        if (!l.ok || !st->live) return;
        if (!l.n) return void(st->live = l.c <= 0);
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

    // The y and the c of each x - y <= c that is stored (or, turned, y - x <= c).
    Vec<Pair<u32, i64>> facts_of(u32 x, bool turned) const {
        Vec<Pair<u32, i64>> r;
        if (turned) st->facts.into(x, [&](u32 y, i64) { r.push_back({y, apart(*st, y, x)}); });
        else if (const Pairs::Ref& row = st->facts.row(x))
            for (const Pairs::To& t : *row) r.push_back({t.y, apart(*st, x, t.y)});
        return r;
    }
    template <class F>
    bool any_fact(u32 x, bool turned, F&& fn) const {
        return any_of(facts_of(x, turned), [&](const auto& z) { return fn(z.first, z.second); });
    }
    // Calls fn(y, c) for each x - y <= c known (or, turned, y - x <= c), 0 first, until it returns true.
    template <class F>
    bool any_from(u32 x, bool turned, F&& fn) const {
        const i64 own = turned ? lo(x) : hi(x);
        const bool bound = own != none && own != -none;
        if (x && bound && fn(0u, turned ? -own : own)) return true;
        const Vec<Pair<u32, i64>> on = facts_of(x, turned);
        for (auto [y, c] : on)
            if (fn(y, c)) return true;
        if (!bound) return false;
        return any_of(st->limits, [&](const Limit& y) {
            if (y.v == x || std::ranges::binary_search(on, y.v, {}, &Pair<u32, i64>::first)) return false;
            const i64 c = turned ? implied(y.hi, own) : implied(own, y.lo);
            return c != none && fn(y.v, c);
        });
    }

    // Is l <= 0 on every path here?
    bool proves(const Lin& l) {
        if (!l.ok) return false;
        if (!st->live) return true;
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
            const i64 k = min(a > 0 ? a : -a, b > 0 ? b : -b), d = a > 0 ? apart(*st, x, y) : apart(*st, y, x);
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
                    if (c || !w || known[w].kind < Known::Sum || apart(*st, w, v) != 0 || depends(w, v)) return false;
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

    // ---- Two paths

    // The limits of a state by variable, for a step that asks for most of them.
    struct ByVar {
        const Facts& s;
        Vec<i64>&lo, &hi; // kept between uses, as most variables have no limits: only those that do are set, and set back at the end,
                            // so s has to live longer and stay as it is
        ByVar(const Facts& s, Pair<Vec<i64>, Vec<i64>>& kept, usize n) : s(s), lo(kept.first), hi(kept.second) {
            if (lo.size() < n) lo.resize(n * 2, -none), hi.resize(n * 2, none);
            lo[0] = hi[0] = 0;
            for (const Limit& x : s.limits) lo[x.v] = x.lo, hi[x.v] = x.hi;
        }
        ~ByVar() {
            for (const Limit& x : s.limits) lo[x.v] = -none, hi[x.v] = none;
        }
        ByVar(const ByVar&) = delete;
    };
    mutable Pair<Vec<i64>, Vec<i64>> by_var[3];
    mutable Vec<u8> marks; // all 0 between uses
    template <class T>
    static void sort_unique(Vec<T>& v) {
        std::ranges::sort(v);
        v.erase(std::unique(v.begin(), v.end()), v.end());
    }
    Facts joined(const Facts& a, const Facts& b) const {
        if (!a.live) return b;
        if (!b.live) return a;
        auto spots = [&](Facts& r) {
            for (const Spot& x : b.spots)
                if (find(r.spots, x.id, &Spot::id) == r.spots.end()) r.spots.push_back(x);
        };
        Facts r;
        if (a.limits == b.limits && a.facts == b.facts && a.nonzero == b.nonzero) return r = a, spots(r), r;
        // Two limits that changed in opposite directions can say less of the difference than both sides did.
        Vec<u32> up_a, up_b, down_a, down_b, look;
        // A long run without a branch touches the same few over and over.
        if (marks.size() < known.size()) marks.resize(known.size() * 2);
        for (const Facts* x : {&a, &b})
            for (u32 v : x->touched)
                if (!exchange(marks[v], u8(1))) look.push_back(v);
        for (u32 v : look) marks[v] = 0;
        for (usize i = 0, j = 0; i < a.limits.size() || j < b.limits.size();) {
            const Limit x = i < a.limits.size() ? a.limits[i] : Limit{UINT32_MAX}, y = j < b.limits.size() ? b.limits[j] : Limit{UINT32_MAX};
            if (x.v != y.v) {
                look.push_back(min(x.v, y.v));
                x.v < y.v ? ++i : ++j;
                continue;
            }
            ++i, ++j;
            if (x != y) look.push_back(x.v);
            const Limit both{x.v, min(x.lo, y.lo), max(x.hi, y.hi)};
            if (x.hi != none && y.hi != none && x.hi != y.hi) (x.hi > y.hi ? up_a : up_b).push_back(x.v);
            if (x.lo != -none && y.lo != -none && x.lo != y.lo) (x.lo < y.lo ? down_a : down_b).push_back(x.v);
            if (both.lo != -none || both.hi != none) r.limits.push_back(both);
        }
        sort_unique(look);
        r.passing = a.passing;
        r.passing.insert(r.passing.end(), b.passing.begin(), b.passing.end());
        sort_unique(r.passing);
        if (down_b.empty()) up_a.clear();
        if (down_a.empty()) up_b.clear();
        join_facts(r, a, b, look, up_a, up_b, down_a, down_b);
        for (u32 v : a.nonzero)
            if (contains(b.nonzero, v)) r.nonzero.push_back(v);
        r.spots = a.spots; // leaving one only loses facts, so one path's is as good as the other's
        spots(r);
        return r;
    }
    // r has its limits already. A row changes only for a variable of 'look', or for a pair of 'up' and 'down'.
    void join_facts(Facts& r, const Facts& a, const Facts& b, const Vec<u32>& look, const Vec<u32>& up_a, const Vec<u32>& up_b, const Vec<u32>& down_a,
                    const Vec<u32>& down_b) const {
        for (u32 v : look) {
            if (marks.size() <= v) marks.resize(known.size());
            marks[v] = 1;
        }
        // Whether a fact of the row is of a variable to look at and is one 'which' is true of.
        auto looked = [&](const Pairs::Row& row, auto&& which) {
            if (look.size() * 4 > row.size()) return any_of(row, [&](const Pairs::To& t) { return t.y < marks.size() && marks[t.y] && which(t); });
            return any_of(look, [&](u32 y) { const Pairs::To* t = Pairs::find(row, y); return t && which(*t); });
        };
        const ByVar in_a(a, by_var[0], known.size()), in_b(b, by_var[1], known.size()), in_r(r, by_var[2], known.size());
        auto i = a.facts.all().begin(), i_end = a.facts.all().end(), j = b.facts.all().begin(), j_end = b.facts.all().end();
        static const Pairs::Row empty;
        for (auto ka = up_a.begin(), kb = up_b.begin(); i != i_end || j != j_end || ka != up_a.end() || kb != up_b.end();) {
            u32 x = UINT32_MAX;
            if (i != i_end) x = i->first;
            if (j != j_end) x = min(x, j->first);
            if (ka != up_a.end()) x = min(x, *ka);
            if (kb != up_b.end()) x = min(x, *kb);
            const Pairs::Ref one = i != i_end && i->first == x ? i++->second : nullptr, two = j != j_end && j->first == x ? j++->second : nullptr;
            // The y that only the limits of the two paths relate this x to.
            const Vec<u32>* more = nullptr;
            if (ka != up_a.end() && *ka == x) ++ka, more = &down_b;
            if (kb != up_b.end() && *kb == x) ++kb, more = &down_a; // no x is in both
            const i64 ha = in_a.hi[x], hb = in_b.hi[x], hr = in_r.hi[x];
            // The c the fact of y has now, or none.
            auto both = [&](u32 y, i64 ca, i64 cb) {
                const i64 p = min(ca, implied(ha, in_a.lo[y])), q = min(cb, implied(hb, in_b.lo[y]));
                return p != none && q != none && max(p, q) < implied(hr, in_r.lo[y]) ? max(p, q) : none;
            };
            // A fact that is in both changes only if the limits of both say as much, for which x needs a most in both.
            if (one == two && !more && (ha == none || hb == none || (!std::ranges::binary_search(look, x)
                && !looked(*one, [&](const Pairs::To& t) { return both(t.y, t.c, t.c) != t.c; })))) {
                r.facts.append(x, one);
                continue;
            }
            const Pairs::Row &ra = one ? *one : empty, &rb = two ? *two : empty;
            Pairs::Ref now; // written once it differs from the row of 'a'
            usize same = 0;
            auto add = [&](const Pairs::To& t) {
                if (!now) {
                    if (same < ra.size() && ra[same] == t) return void(++same);
                    now = std::make_shared<Pairs::Row>(ra.begin(), ra.begin() + isize(same));
                }
                now->push_back(t);
            };
            auto ia = ra.begin(), ib = rb.begin();
            auto m = more ? more->begin() : up_a.end(), m_end = more ? more->end() : up_a.end();
            while (ia != ra.end() || ib != rb.end() || m != m_end) {
                const u32 ya = ia != ra.end() ? ia->y : UINT32_MAX, yb = ib != rb.end() ? ib->y : UINT32_MAX, ym = m != m_end ? *m : UINT32_MAX;
                const u32 y = min(min(ya, yb), ym);
                const i64 ca = ya == y ? ia++->c : none, cb = yb == y ? ib++->c : none;
                if (ym == y) ++m;
                if (y == x) continue;
                if (const i64 c = both(y, ca, cb); c != none) add({y, c});
            }
            if (!now && same == ra.size()) now = one;
            else if (!now) now = std::make_shared<Pairs::Row>(ra.begin(), ra.begin() + isize(same));
            r.facts.append(x, two && now != one && *now == rb ? two : now);
        }
        for (u32 v : look) marks[v] = 0;
    }
    // The state at a loop head after one more round: only what was known before and still is.
    Facts widened(const Facts& old, const Facts& in) const {
        Facts r = joined(old, in);
        if (!old.live || !in.live) return r;
        for (Limit& x : r.limits) {
            const Limit* was = limit(old, x.v);
            if (!was || x.lo < was->lo) x.lo = -none;
            if (!was || x.hi > was->hi) x.hi = none;
        }
        erase_if(r.limits, [](const Limit& x) { return x.lo == -none && x.hi == none; });
        // What stayed as it was in 'old' says no less than its limits there, unless one of the two was touched.
        r.facts.edit([&](u32 x, const Pairs::To& t) { return t.c <= apart(old, x, t.y); }, [&](u32 x, const Pairs::Ref& row) {
            return row == old.facts.row(x) && !contains(old.touched, x) && none_of(old.touched, [&](u32 y) { return Pairs::find(*row, y); });
        });
        return r;
    }
    static bool same_state(const Facts& a, const Facts& b) {
        if (a.live != b.live || a.nonzero != b.nonzero || a.limits != b.limits) return false;
        auto same_facts = [&](const Pairs& fs, const Pairs& other) {
            return none_of(fs.all(), [&](const auto& row) {
                return row.second != other.row(row.first) && any_of(*row.second, [&](const Pairs::To& t) { return apart(a, row.first, t.y) != apart(b, row.first, t.y); });
            });
        };
        return same_facts(a.facts, b.facts) && same_facts(b.facts, a.facts);
    }

    // ---- Arithmetic

    static bool wide_int(const Type* t) { return t->size > 8 || !t->is_integer(); }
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
    // What a step gives. 'fresh' is a variable nothing is known of but its type, for a result that has no name yet.
    struct Fresh {
        const Type* t;
        u32 fresh;
    };
    Lin any_value(const Fresh& r) { return lin_var(ranged(r.fresh)); }
    Lin value(const Fresh& r, const Lin& l) { return fits(l, r.t) ? l : any_value(r); }

    // The value of an operand is asked for once, and what it says of the result is said by now.
    void used_up(const Lin& l, const Lin& result) {
        if (l.ok && l.n == 1 && known[l.t[0].v].kind == Known::Tmp && !(result.n && depends(result.t[0].v, l.t[0].v))) drop_all(l.t[0].v);
    }

    Lin arithmetic(ExprKind op, const Fresh& e, const Lin& a, const Lin& b) {
        if (wide_int(e.t)) return any_value(e);
        auto result = [&](const Lin& l) {
            Lin r = value(e, l);
            r.written = a.written && b.written && r.ok && !r.n;
            return r;
        };
        // The operations Safe C reasons about, and what it learns of each. Any other gives a value nothing is known of.
        if (constant(a) && constant(b)) return folded(op, e, a, b);
        const bool positive = proves(times(a, -1)), counts = proves(plus(lin(1), b, -1)); // 0 <= a, 1 <= b
        switch (op) {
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
                const bool div = op == ExprKind::Div;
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
    Lin folded(ExprKind op, const Fresh& e, const Lin& a, const Lin& b) {
        const i64 x = a.c, y = b.c;
        const bool shift = y >= 0 && y < 61 && x >= 0;
        Lin l = unknown();
        switch (op) {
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
    Lin sum(const Fresh& e, const Lin& a, const Lin& b, bool adds) {
        if (!a.ok || !b.ok || !term(a) || !term(b) || (adds && (a.t[0].k != 1 || b.t[0].k != 1))) return any_value(e);
        auto end = [&](const Lin& x, bool top) {
            if (!x.n) return x.c;
            const i64 l = top ? hi(x.t[0].v) : lo(x.t[0].v);
            i64 r;
            return l == none || l == -none || past(l, x.c, r) ? none : r;
        };
        const Type* t = e.t;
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
        if (!r.ok || !r.n) r = lin_var(e.fresh);
        if (spot && !keeping && known[r.t[0].v].kind >= Known::Sum && find(st->spots, spot, &Spot::id) == st->spots.end()) st->spots.push_back({spot, st->limits, st->facts});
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

    // Learns a != b.
    void differ(const Lin& a, const Lin& b) {
        if (!term(a) || !term(b)) return;
        if (a.n && b.n) {
            const u32 x = a.t[0].v, y = b.t[0].v;
            i64 k;
            if (a.t[0].k != 1 || b.t[0].k != 1 || x == y || past(b.c, -a.c, k)) return;
            if (apart(*st, x, y) == k) pair(x, y, k - 1);
            if (apart(*st, y, x) == -k) pair(y, x, -k - 1);
            return;
        }
        const Lin &l = a.n ? a : b, &c = a.n ? b : a;
        if (!l.n || l.t[0].k != 1) return;
        const u32 v = l.t[0].v;
        if (lo(v) != -none && lo(v) + l.c == c.c) lower(v, lo(v) + 1);
        if (hi(v) != none && hi(v) + l.c == c.c) upper(v, hi(v) - 1);
    }

    // ---- What is worked out on the spot

    // Safe C works out a sum on the way through a function only for a store to a variable or a field and for a
    // condition. For an index, an argument or a result it does so on the spot: what that says is not there after.
    u32 spot = 0;         // the one this step is part of
    bool keeping = false; // it goes to a variable, a field or a condition
    bool any_sum = false; // the spot has no effects, so a sum made elsewhere serves too
    void leave_spot(u32 id, bool pure) {
        const auto x = find(st->spots, id, &Spot::id);
        if (x == st->spots.end()) return;
        // What a call wrote stays, and what it learned of its result.
        auto own = [&](u32 v) { return v && known[v].kind < Known::Sum && known[v].kind != Known::Num && !(pure && (known[v].kind == Known::Off || known[v].kind == Known::Cnt)); };
        for (Limit& l : st->limits) {
            if (own(l.v)) continue;
            const auto was = find(x->limits, l.v, &Limit::v);
            l.lo = was == x->limits.end() ? -none : min(l.lo, was->lo), l.hi = was == x->limits.end() ? none : max(l.hi, was->hi);
        }
        erase_if(st->limits, [](const Limit& l) { return l.lo == -none && l.hi == none; });
        st->facts.edit([&](u32 v, Pairs::To& t) {
            if ((own(v) && known[t.y].kind < Known::Sum) || (own(t.y) && known[v].kind < Known::Sum)) return true;
            const i64 was = x->facts.at(v, t.y);
            if (was == none) return false;
            if (was > t.c) t.c = was, st->touched.push_back(v);
            return true;
        }, [&](u32 v, const Pairs::Ref& r) { return r == x->facts.row(v); });
        st->spots.erase(st->spots.begin() + (x - st->spots.begin()));
    }

    // Drops what is said of the passing variables 'over' is true of, and of the sums they are part of.
    template <class F>
    void sweep(F&& over) {
        auto gone = [&](auto& self, u32 v) -> bool { return known[v].kind >= Known::Sum ? self(self, known[v].a) || self(self, known[v].b) : v && over(v); };
        sort_unique(st->passing);
        erase_if(st->passing, [&](u32 v) { return gone(gone, v) && (drop_var(v), true); });
        erase_if(st->nonzero, [&](u32 v) { return gone(gone, v); });
    }
};

}

}
