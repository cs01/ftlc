// MIT License, see LICENSE
// Included inside CxxFlow (front/strict_cxx_flow.cpp). __bounds_proven on C++
// input: every index into a container or array has to be shown to be inside
// by a test before it. The library checks as the program runs either way;
// the annotation asks for the check to be provable. Only a container with a
// name and an unsigned index are followed.

//@names-reported (compared)
    bool proving = false;
    bool asked_to_prove() const {
        // A definition outside its class, or made from a template, is noted where its body starts.
        const CxxFnFacts *f = cxx_unit.fn(fn->loc), *d = cxx_unit.fn(whole->loc);
        return (f && f->proven) || (d && d->proven) || (strict_bounds_proven && !(f && f->unproven) && !(d && d->unproven));
    }
    struct Term {
        const Var* v = nullptr; // v + n, or the constant n
        i64 n = 0;
        bool ok = false;
    };
    UnorderedMap<const Var*, bool> shared_index;
    // Whether anything but its own name can change v.
    bool aliased(const Var* v) {
        auto [it, first] = shared_index.try_emplace(v, false);
        if (!first) return it->second;
        bool taken = false;
        cxx_each(whole, [&](const Expr* x) { taken |= x->kind == ExprKind::AddrOf && strip(x->a)->kind == ExprKind::Var && var_of(strip(x->a)) == v; });
        return shared_index[v] = taken;
    }
    // A 64-bit counter that starts at a constant and only goes up by one does not wrap, so 'i + 1 < v.size()' speaks for i too.
    bool counts_up(const Var* v) {
        bool ok = v->ty->size == 8 && !aliased(v), made = false;
        cxx_each(whole, [&](const Expr* x) {
            if (x->kind != ExprKind::Assign || strip(x->a)->kind != ExprKind::Var || var_of(strip(x->a)) != v) return;
            ok &= !made && widened(x->b)->kind == ExprKind::Int && widened(x->b)->ival >= 0 && widened(x->b)->ival < 1000000;
            made = true;
        });
        return ok && made;
    }
    // Casts that keep the value of an unsigned number or a size.
    static const Expr* widened(const Expr* e) {
        while (e->kind == ExprKind::Cast && e->a && e->ty->is_arith() && !e->ty->is_float() && e->a->ty->is_arith() && !e->a->ty->is_float() && e->ty->size >= e->a->ty->size) e = e->a;
        return e;
    }
    Term term(const Expr* e) {
        e = widened(e);
        if (e->kind == ExprKind::Int) return {nullptr, i64(e->ival), i64(e->ival) >= 0};
        if (e->kind == ExprKind::Add) {
            const Term a = term(e->a), b = term(e->b);
            if (!a.ok || !b.ok || (a.v && b.v) || a.n > (i64{1} << 40) || b.n > (i64{1} << 40)) return {};
            return {a.v ? a.v : b.v, a.n + b.n, true};
        }
        if (e->kind != ExprKind::Var || !is_local(e->var) || e->var->is_temp || !e->var->ty->is_unsigned() || aliased(var_of(e))) return {};
        return {var_of(e), 0, true};
    }
    // The container whose size e is.
    bool size_term(const Expr* e, CxxPlace* of) {
        e = widened(e);
        bool empty = false;
        const Expr* o = size_of(e, &empty);
        return o && !empty && container_at(sized_object(o), of);
    }
    bool container_at(const CxxLoans& l, CxxPlace* of) {
        if (l.size() != 1) return false;
        const CxxPlace& x = l[0].loan.place;
        // Part of another object can change with that object, and a container of another kind has rules of its own.
        if (!is_local(x.root) || x.root->is_temp || x.root->ty->kind == TypeKind::Ptr || x.path.size() > usize(x.from_caller())) return false;
        const CxxClass* k = ty.cls(CxxTypes::pointee(x.root->ty));
        if (!k || !cxx_one_of(k->name, {"std::vector", "std::basic_string", "std::span", "std::basic_string_view"})) return false;
        return *of = x, true;
    }
    void less(CxxState& in, const Expr* a, const Expr* b, bool strict) {
        CxxPlace of;
        const Term t = term(a);
        if (!t.ok) return;
        if (size_term(b, &of)) {
            if (!t.v) in.sizes.at_least(of, t.n + strict);
            else if (strict) in.sizes.below[{{t.v, t.n}, of}] = true, in.sizes.at_least(of, 1);
        } else if (const Term n = term(b); n.ok && !n.v && t.v && !t.n) {
            const i64 top = n.n + !strict;
            auto [it, first] = in.sizes.under.try_emplace(t.v, top);
            if (!first) it->second = min(it->second, top);
        }
    }
    // What a condition shows of sizes: st where it holds, f where it does not.
    void sizes_compared(const Expr* x, CxxState& f) {
        if (!proving) return;
        bool empty = false;
        CxxPlace of;
        if (const Expr* o = size_of(x, &empty); o && empty) {
            if (container_at(sized_object(o), &of)) f.sizes.asked[of] = true;
            return;
        }
        switch (x->kind) {
            case ExprKind::Lt: less(st, x->a, x->b, true), less(f, x->b, x->a, false); return;
            case ExprKind::Le: less(st, x->a, x->b, false), less(f, x->b, x->a, true); return;
            case ExprKind::Gt: less(st, x->b, x->a, true), less(f, x->a, x->b, false); return;
            case ExprKind::Ge: less(st, x->b, x->a, false), less(f, x->a, x->b, true); return;
            case ExprKind::Eq:
            case ExprKind::Ne: {
                CxxState &same = x->kind == ExprKind::Eq ? st : f, &other = x->kind == ExprKind::Eq ? f : st;
                const Term zero = term(x->b);
                // The front end writes v.empty() as a comparison too, of the size as it is stored.
                const bool written = x->a->kind != ExprKind::Member;
                if (zero.ok && !zero.v && !zero.n && size_term(x->a, &of)) {
                    if (written) other.sizes.at_least(of, 1);
                    else other.sizes.asked[of] = true;
                    return;
                }
                less(same, x->a, x->b, false), less(same, x->b, x->a, false);
                return;
            }
            default: return;
        }
    }
    static constexpr CxxSays unproven = {228, "nothing before this shows it is inside the container, which __bounds_proven asks for: test the index against size() first"};
    static i64 array_count(const Type* t) {
        t = CxxTypes::pointee(t);
        const Type* of = CxxTypes::element_of(t);
        return of && of->size > 0 ? i64(t->size) / i64(of->size) : 0;
    }
    bool inside(const Term& t, const CxxPlace& of, bool end_member) {
        if (!t.ok) return false;
        if (t.v)
            return st.sizes.below.contains({{t.v, t.n}, of})
                || (counts_up(t.v) && std::ranges::any_of(st.sizes.below, [&](auto& x) { return x.first.first.first == t.v && x.first.first.second > t.n && x.first.second == of; }));
        if (end_member) return st.sizes.asked.contains(of);
        return st.sizes.enough(of, t.n + 1);
    }
    // 'v.front()' and 'v[0]' are one tree.
    bool end_member(SrcLoc at) {
        const auto& t = p.toks_;
        const usize i = cxx_token(t, p.user_start_, at);
        return i && (t[i].kind == Tok::Dot || t[i].kind == Tok::Arrow) && t[i + 1].kind == Tok::Ident && cxx_one_of(interner().name(t[i + 1].sym), {"front", "back"});
    }
    // 'v.size() - 1'
    bool last_index(const Expr* i, CxxPlace* of) {
        i = widened(i);
        return i->kind == ExprKind::Sub && size_term(i->a, of) && widened(i->b)->kind == ExprKind::Int && widened(i->b)->ival == 1;
    }
    void prove_call(const Expr* e) {
        const Func* f = e->fn;
        const auto args = e->args();
        CxxPlace of, other;
        if (interner().name(f->name) == "__ftl_hard_index" && args.size() == 2) {
            const Expr *i = widened(args[0]), *n = args[1];
            const Term t = term(i), count = term(n);
            if (count.ok && !count.v) {
                if (!(t.ok && (t.v ? st.sizes.under.contains(t.v) && st.sizes.under[t.v] + t.n <= count.n : t.n < count.n))) report(e->loc, unproven);
                return;
            }
            const bool last = last_index(i, &other);
            if (!size_term(n, &of) || !(last ? other == of && (end_member(e->loc) ? st.sizes.asked.contains(of) : st.sizes.enough(of, 1)) : inside(t, of, end_member(e->loc)))) report(e->loc, unproven);
            return;
        }
        const CxxCallee& c = ty.callee(f, e);
        if (!c.std || !c.method || c.ctor) return;
        const usize self = usize(max(c.sret, 0)), n = args.size();
        const CxxClass* k = f->cls ? ty.cls(f->cls) : nullptr;
        if (!k || n <= self) return;
        if (c.member == "operator*" || c.member == "operator->") {
            const Expr* o = strip(args[self]);
            if (o->kind == ExprKind::AddrOf) o = strip(o->a);
            if (k->name.contains("iter") && !(o->kind == ExprKind::Var && o->var->is_temp)) report(e->loc, 228, "nothing shows this iterator is inside its container, which __bounds_proven asks for: index the container instead");
            return;
        }
        const bool map = k->name.contains("map"), known = container_at(value_quiet(args[self]).loans, &of);
        const auto constant = [&](usize i) { return n > i && term(args[i]).ok && !term(args[i]).v ? term(args[i]).n : i64(-1); };
        if (c.member == "pop_back" && !(known && st.sizes.asked.contains(of))) return report(e->loc, unproven);
        if (cxx_one_of(c.member, {"operator[]", "front", "back"}) && !map) {
            if (c.member == "operator[]" && known && n > self + 1 && last_index(args[self + 1], &other) && other == of && st.sizes.enough(of, 1)) return;
            if (k->name == "std::array" && c.member == "operator[]") {
                const Term t = n > self + 1 ? term(args[self + 1]) : Term{};
                const i64 count = array_count(f->cls);
                if (!(t.ok && (t.v ? st.sizes.under.contains(t.v) && st.sizes.under[t.v] + t.n <= count : t.n < count))) report(e->loc, unproven);
            } else if (const Term t = c.member == "operator[]" && n > self + 1 ? term(args[self + 1]) : Term{}; k->name == "std::span" && t.ok && !t.v && strip(args[self])->kind != ExprKind::Var && t.n < part_count(args[self])) {
            } else if (k->name != "std::array" && !(known && (c.member == "operator[]" ? n > self + 1 && inside(term(args[self + 1]), of, false) : inside({nullptr, 0, true}, of, true)))) report(e->loc, unproven);
        } else if (cxx_one_of(c.member, {"subspan", "first", "last", "remove_prefix", "remove_suffix"})) {
            const i64 a = constant(self + 1), b = c.member == "subspan" && !(n > self + 2 && widened(args[self + 2])->kind == ExprKind::Int && widened(args[self + 2])->ival == -1) ? constant(self + 2) : 0;
            if (!known || a < 0 || b < 0 || !(st.sizes.enough(of, a + b) || (a + b <= 1 && st.sizes.asked.contains(of)))) report(e->loc, 228, "nothing before this shows the view is this long, which __bounds_proven asks for: test size() first");
        }
    }
    // A view made shorter by a constant.
    void shortened(const Expr* e) {
        const CxxCallee& c = ty.callee(e->fn, e);
        if (!proving || !c.std || !c.method || (c.member != "remove_prefix" && c.member != "remove_suffix") || e->args().size() != 2) return;
        CxxPlace of;
        const Term t = term(e->args()[1]);
        const i64 had = container_at(value_quiet(e->args()[0]).loans, &of) && st.sizes.least.contains(of) ? st.sizes.least[of] : 0;
        st.sizes.drop(of);
        if (t.ok && !t.v && had > t.n) st.sizes.at_least(of, had - t.n);
    }
    // How many elements 's.subspan(1, 3)' has, which its own check has shown.
    i64 part_count(const Expr* e) {
        i64 count = -1;
        cxx_each(e, [&](const Expr* x) {
            if (x->kind != ExprKind::Call || !x->fn) return;
            const CxxCallee& c = ty.callee(x->fn, x);
            if (!c.std || !cxx_one_of(c.member, {"subspan", "first", "last"})) return;
            const usize at = usize(max(c.sret, 0)) + (c.member == "subspan" ? 2 : 1);
            const Term t = x->args().size() > at ? term(x->args()[at]) : Term{};
            count = count == -1 && t.ok && !t.v ? t.n : -2;
        });
        return count;
    }
    void made_view(const Var* v, const Expr* e) {
        if (!proving || !ty.cls(v->ty) || ty.cls(v->ty)->name != "std::span") return;
        if (const i64 count = part_count(e); count > 0) st.sizes.at_least({v, {}}, count);
    }
    // 'table[i]' on an array.
    void prove_element(const Expr* e) {
        if (e->kind != ExprKind::Deref || strip(e->a)->kind != ExprKind::Add) return;
        const Expr *add = strip(e->a), *base = strip(add->a), *i = widened(add->b);
        if (base->kind == ExprKind::AddrOf) base = strip(base->a);
        if (base->kind != ExprKind::Var && base->kind != ExprKind::Member) return;
        const Type* t = CxxTypes::bare(base->ty);
        if (t->kind != TypeKind::Array || !t->base->size) return;
        if (i->kind == ExprKind::Mul) i = i->a;
        else if (e->ty->size != 1 && i->kind != ExprKind::Int) return report(e->loc, unproven);
        const Term x = term(i);
        const i64 count = i64(t->size) / i64(t->base->size), scale = i == widened(add->b) ? i64(max(e->ty->size, decltype(e->ty->size)(1))) : 1;
        if (!(x.ok && (x.v ? st.sizes.under.contains(x.v) && st.sizes.under[x.v] + x.n <= count : x.n / scale < count))) report(e->loc, unproven);
    }
    void prove_inside(const Expr* e) {
        if (!e || e->kind == ExprKind::LogAnd || e->kind == ExprKind::LogOr || e->kind == ExprKind::Cond || e->kind == ExprKind::StmtExpr) return;
        prove(e);
        prove_inside(e->a), prove_inside(e->b);
        for (const Expr* x : e->args()) prove_inside(x);
    }
    void prove(const Expr* e) {
        if (!proving || reported_off) return;
        if (e->kind == ExprKind::Call && e->fn) prove_call(e);
        else prove_element(e);
        // What a temporary is made to refer to is not always evaluated as a value.
        if (e->kind == ExprKind::Assign && strip(e->a)->kind == ExprKind::Var && strip(e->a)->var->is_temp) prove_inside(e->b);
    }
//@end
