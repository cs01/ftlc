// MIT License, see LICENSE
// --strict on C++ input: the part of CxxFlow that reads what the front end made
// of the built-in std::string and std::vector (included inside the struct by
// strict_cxx_flow.cpp).
//
// Their operations are not calls by the time a body is followed: v[0] is a read
// of v's data word and an addition, s += x a call of __ftl_str_append_raw. The
// rules here go by what those do to the object: a read of its data word is a
// borrow of its elements, a write to any of its words ends those borrows, and
// each runtime function says what it does with its arguments
// (cxx_runtime_effects). A word or a function none of this explains is refused.
//@names-reported (compared, so the library image need not carry what they name)

    static constexpr i64 data_word = 0, size_word = 8, inline_length = 23;

    // For a read or write of a word of a string or vector: the string or vector.
    static const Expr* cxx_owner_word(const Expr* e) {
        return e->kind == ExprKind::Member && e->a && CxxTypes::bare(e->a->ty)->is_owning() ? e->a : nullptr;
    }
    // Addresses go through integers of their size in the code made for a string.
    static bool cxx_address_word(const Type* t) { return t->is_integer() && t->size == 8; }
    // A string keeps short text in itself: its data is (inline ? &s : s.data). The string, for that expression.
    static const Expr* cxx_string_data(const Expr* e) {
        if (e->kind != ExprKind::Cond || e->a->kind != ExprKind::Lt) return nullptr;
        const Expr *tag = strip(e->a->a), *heap = strip(e->b);
        const Expr *s = cxx_owner_word(tag), *o = cxx_owner_word(heap);
        return s && o && tag->ival == inline_length && heap->ival == data_word ? s : nullptr;
    }
    static const Expr* freed_by(const Expr* e) {
        e = strip(e);
        if (e->kind != ExprKind::Call || !e->fn || e->args().empty()) return nullptr;
        const StringView n = interner().name(e->fn->name);
        return n == "__ftl_str_free" || n == "__ftl_vec_free" ? strip(e->args()[0]) : nullptr;
    }
    // For the code that destroys a string or vector: its address.
    static const Expr* cxx_destroyed(const Expr* e) {
        if (e->kind == ExprKind::Comma) return e->b ? freed_by(e->b) : nullptr;
        return e->kind == ExprKind::Cond && (e->a->kind == ExprKind::Lt || e->a->kind == ExprKind::Ne) ? freed_by(e->b) : nullptr;
    }

    // Borrows of what o holds.
    CxxLoans elements(const Expr* o, SrcLoc at) {
        CxxLoans l = borrow(o, at);
        for (CxxHeld& h : l) read(h.loan.place, at), h.loan.place = h.loan.place.step(CxxPlace::elem);
        cxx_once(l);
        return l;
    }
    CxxValue owner_word(const Expr* e, const Expr* o) {
        CxxValue r;
        CxxLoans l = elements(o, e->loc);
        // A container of views is not read while one of them is dead, whatever is asked of it.
        use(content(l));
        if (e->ival == data_word) r.loans = std::move(l);
        return r;
    }
    // The borrows a container of views holds, wherever it is.
    CxxLoans content(const CxxLoans& of) {
        CxxLoans out;
        for (const CxxHeld& h : of)
            if (auto it = st.held.find(h.loan.place.root); it != st.held.end())
                for (const CxxHeld& x : it->second)
                    if (x.loan.place.root != h.loan.place.root || !copy_of_ref(h.loan.place.root) || copy_param(h.loan.place.root)) cxx_add(out, {x});
        return out;
    }
    void set_place(const CxxPlace& x) {
        std::erase_if(st.moved, [&](auto& m) { return m.first.within(x); });
        if (x.path.empty()) st.held.erase(x.root);
    }
    // One word written, by code the front end made: a move out of it word by word, clear() or pop_back().
    CxxValue owner_store(const Expr* e, const Expr* o) {
        const Expr *to = strip(e->a), *from = strip(e->b);
        const Expr* source = cxx_owner_word(from);
        const bool zero = from->kind == ExprKind::Int && !from->ival, pinned = o->kind == ExprKind::Deref && strip(o->a)->kind == ExprKind::Var && strip(o->a)->var->is_temp;
        CxxLoans in;
        if (source && from->ival == data_word) {
            const CxxLoans whole = borrow(source, e->loc);
            for (const CxxHeld& h : whole) read(h.loan.place, e->loc);
            in = content(whole);
        }
        else if (!source) value(e->b);
        const Var* via = nullptr;
        CxxLoans through;
        // pop_back()
        if (to->ival == size_word && from->kind == ExprKind::Sub) needs_element(borrow(o, e->loc), e->loc);
        for (const CxxPlace& x : places(o, &through, &via)) {
            change(x, e->loc, true, via);
            if (zero && to->ival == data_word && pinned && is_local(x.root) && !x.root->is_temp && !x.from_caller() && !std::ranges::any_of(x.path, CxxPlace::any_elem))
                st.moved.try_emplace(x, e->loc);
            if (zero && to->ival == size_word && !pinned) set_place(x);
            if (!in.empty()) cxx_add(st.held[x.root], in);
        }
        for (const CxxHeld& h : through) frozen(h.loan, e->loc);
        return {};
    }
    void destroy_owner(const Expr* e, const Expr* address) {
        // The address is kept in a temporary first when the elements are destroyed too.
        for (const Expr* x = e; x; x = x->kind == ExprKind::Comma || x->kind == ExprKind::Cast ? x->a : nullptr)
            if (x->kind == ExprKind::Assign && x->a->kind == ExprKind::Var && address->kind == ExprKind::Var && x->a->var == address->var) assign(x);
        const CxxState keep = st;
        const CxxLoans l = value_quiet(address).loans;
        for (const CxxHeld& h : l)
            end([&](const CxxLoan& x) { return x.place.held_by(h.loan.place); }, h.loan.place.path.empty() && !h.loan.place.root->is_temp ? CxxEnd::Scope : CxxEnd::Changed, e->loc);
    }

    // ---- Iterators, which nothing checks at run time: one is read only where it was compared with its end

    UnorderedSet<const Var*> iterators;  // variables of pointer type that hold an iterator of std::array or std::span
    UnorderedSet<const Var*> loop_temps; // what a range-for keeps its iterators in

    void front_end_loop(const Expr* e) {
        if (!e) return;
        if (e->kind == ExprKind::Var && e->var->is_temp) loop_temps.insert(var_of(e));
        // A temporary that is the range itself lives as long as the loop.
        if (e->kind == ExprKind::Assign) {
            const Expr* o = strip(e->b);
            while (o->kind == ExprKind::Comma) o = strip(o->b);
            if (const Expr* s = cxx_string_data(o)) o = s;
            else if (const Expr* w = cxx_owner_word(o)) o = w;
            else if (o->kind == ExprKind::AddrOf) o = strip(o->a);
            if (o->kind == ExprKind::Var && o->var->is_temp) kept.insert(var_of(o));
        }
        front_end_loop(e->a), front_end_loop(e->b);
        for (const Expr* x : e->args()) front_end_loop(x);
    }
    template <typename F> static void cxx_each(const Expr* e, const F& f) {
        if (!e) return;
        f(e);
        cxx_each(e->a, f), cxx_each(e->b, f), cxx_each(e->third(), f);
        for (const Expr* x : e->args()) cxx_each(x, f);
        cxx_each(e->body_stmt(), f);
    }
    template <typename F> static void cxx_each(const Stmt* s, const F& f) {
        if (!s) return;
        cxx_each(s->expr, f), cxx_each(s->init, f), cxx_each(s->body, f), cxx_each(s->else_stmt(), f), cxx_each(s->step_expr(), f);
        for (const Stmt* x : s->list()) cxx_each(x, f);
    }

    const Stmt* whole = nullptr; // the function's body
    UnorderedMap<const Var*, bool> sole;
    // A std::shared_ptr made here that nothing in the function copies, moves or hands on has no other owners.
    bool sole_owner(const Expr* object) {
        const Expr* o = strip(object);
        if (o->kind != ExprKind::AddrOf || o->a->kind != ExprKind::Var || !is_local(o->a->var) || o->a->var->is_temp) return false;
        const Var* v = o->a->var;
        auto [it, made] = sole.try_emplace(v, false);
        if (!made) return it->second;
        usize uses = 0, reads = 0;
        cxx_each(whole, [&](const Expr* x) {
            uses += x->kind == ExprKind::Var && x->var == v;
            if (x->kind != ExprKind::Call || !x->fn || !x->fn->cls) return;
            const CxxCallee& c = ty.callee(x->fn, x);
            const usize self = usize(max(c.sret, 0));
            if (!c.std || !c.method || x->args().size() <= self || !(c.dtor || cxx_one_of(c.member, {"operator*", "operator->", "operator[]", "get", "operator bool", "use_count"}))) return;
            const Expr* a = strip(x->args()[self]);
            reads += a->kind == ExprKind::AddrOf && a->a->kind == ExprKind::Var && a->a->var == v;
        });
        bool here = false;
        std::function<void(const Stmt*)> decl = [&](const Stmt* s) {
            if (!s || here) return;
            if (s->kind == StmtKind::Decl && s->var == v)
                cxx_each(s->expr, [&](const Expr* x) { here |= x->kind == ExprKind::Call && x->fn && ty.callee(x->fn, x).std && ty.callee(x->fn, x).member == "make_shared"; });
            decl(s->init), decl(s->body), decl(s->else_stmt());
            for (const Stmt* x : s->list()) decl(x);
        };
        decl(whole);
        return sole[v] = here && uses == reads;
    }

    // A pointer that a function of the library hands out for a position.
    bool library_pointer(const Expr* e) {
        for (e = strip(e); e->kind == ExprKind::Assign || e->kind == ExprKind::Comma;) e = strip(e->b);
        if (e->kind == ExprKind::Var) return iterators.contains(e->var);
        if (e->kind != ExprKind::Call || !e->fn || e->fn->ty->base->kind != TypeKind::Ptr) return false;
        const CxxCallee& c = ty.callee(e->fn, e);
        return c.std && c.system && ty.built_in_call(e->fn) && !cxx_one_of(c.member, {"get", "release", "c_str", "operator->", "what", "address"});
    }
    bool library_iterator(const Type* t) {
        const CxxClass* k = ty.cls(CxxTypes::pointee(t));
        return k && k->std && k->view && ty.built_in(CxxTypes::pointee(t)->sd) && (k->name.contains("iter") || k->name.contains("Iter"));
    }
    // The variable an iterator is in, for the expression of its position.
    const Var* iterator_in(const Expr* e, bool* any) {
        e = strip(e);
        while (e->kind == ExprKind::Comma) e = strip(e->b);
        if (e->kind == ExprKind::Member && !e->ival && library_iterator(e->a->ty)) e = strip(e->a), *any = true;
        else if (e->kind == ExprKind::AddrOf && library_iterator(e->a->ty)) e = strip(e->a), *any = true;
        if (e->kind == ExprKind::Deref && *any) e = strip(e->a);
        if (e->kind == ExprKind::Var && (*any || iterators.contains(e->var))) return *any = true, var_of(e);
        if (!*any && library_pointer(e)) *any = true;
        return nullptr;
    }
    // An operator is given the iterator itself, which may be a reference to one, as a structured binding is.
    void iterator_read(const Expr* position, SrcLoc at, bool index = false, bool itself = false) {
        const Expr* e = strip(position);
        // *v.data(), which is v[0] without its check.
        if (!index && position->kind == ExprKind::Cast)
            if (const Expr* o = cxx_owner_word(e); (o && e->ival == data_word) || cxx_string_data(e)) return report(at, 126, "nothing checks that there is an element here: use front() or an index");
        bool any = false, moved = index;
        if (e->kind == ExprKind::Add) moved = !(e->b->kind == ExprKind::Int && !e->b->ival), e = strip(e->a);
        const Var* v = iterator_in(e, &any);
        if (!any && itself && e->kind == ExprKind::Var && library_iterator(e->var->ty)) any = true, v = var_of(e);
        if (!any || (v && loop_temps.contains(v))) return;
        const Type* t = CxxTypes::pointee(v ? v->ty : e->ty);
        if (const CxxClass* k = ty.cls(t); k && k->view && !k->name.contains("contig_iter") && !k->name.ends_with("reverse_iterator"))
            return report(at, 145, "nothing checks an iterator of this container against its end: use a range-for loop, or look the key up with contains() and at()");
        if (!v || moved || !st.in_range.contains(v)) report(at, 145, "nothing checks that this iterator is not at the end: compare it with end() just before, or use a range-for loop or an index");
    }
    // Set while evaluating what a reference is made from: *it is then just the pointer inside the iterator, read by nobody yet.
    bool referring = false;
    static bool refers(const Type* t) { return t && t->kind == TypeKind::Ref && !t->copy_in; }
    void reference_made(const Expr* e) {
        if ((e->kind == ExprKind::Member && !e->ival && library_iterator(e->a->ty)) || ((e->kind == ExprKind::Var || e->kind == ExprKind::Call) && !refers(e->kind == ExprKind::Var ? e->var->ty : e->fn ? e->fn->ty->base : nullptr) && library_pointer(e)))
            iterator_read(e, e->loc);
    }
    CxxValue iterator_step(const Expr* e) {
        CxxValue r = value(e->a);
        bool any = false;
        const Var* v = iterator_in(e->a, &any);
        if (v) st.in_range.erase(v);
        if (const Expr* x = strip(e->a); x->kind == ExprKind::Var) st.sizes.drop({var_of(x), {}});
        if (!any && e->a->ty->is_ptr() && !(strip(e->a)->kind == ExprKind::Var && strip(e->a)->var->is_temp))
            report(e->loc, 55, "the result of pointer arithmetic can point outside the object: use std::span, or an index into a container");
        return r;
    }
    // After 'it != v.end()', it can be read.
    void compared_with_end(const Expr* x, CxxState& f) {
        const Expr* made = x;
        while (x->kind == ExprKind::Comma) x = strip(x->b);
        const Expr *l = x->a, *r = x->b;
        bool same = x->kind == ExprKind::Eq;
        if (x->kind == ExprKind::Call && x->fn && x->args().size() >= 2) {
            const CxxCallee& c = ty.callee(x->fn, x);
            if (!c.std || (c.member != "operator!=" && c.member != "operator==")) return;
            l = x->args()[0], r = x->args()[1], same = c.member == "operator==";
        } else if (x->kind != ExprKind::Eq && x->kind != ExprKind::Ne) return;
        std::function<const Expr*(const Expr*)> end_call = [&](const Expr* e) -> const Expr* {
            if (!e) return nullptr;
            if (e->kind == ExprKind::Call && e->fn && cxx_one_of(ty.callee(e->fn, e).member, {"end", "cend", "rend", "crend"}) && ty.callee(e->fn, e).std) return e;
            if (const Expr* c = end_call(e->a)) return c;
            return end_call(e->b);
        };
        for (int k = 0; k < 2; ++k, std::swap(l, r)) {
            bool any = false;
            const Var* v = iterator_in(l, &any);
            if (!v || v->is_temp) continue;
            const Expr* e = end_call(r);
            // The call is evaluated into a temporary before the comparison.
            if (!e && made->kind == ExprKind::Comma) e = end_call(made->a);
            if (!e) continue;
            const CxxLoans of = value_quiet(e->args()[usize(max(ty.callee(e->fn, e).sret, 0))]).loans;
            auto held = st.held.find(v);
            if (of.size() != 1 || held == st.held.end() || held->second.empty() || !std::ranges::all_of(held->second, [&](const CxxHeld& h) { return h.loan.place.within(of[0].loan.place) || of[0].loan.place.within(h.loan.place); })) continue;
            (same ? f : st).in_range[v] = true;
            return;
        }
    }

    // ---- Whether a container holds an element, for the members that need one and do not check

    // The string or vector whose size e reads, or for a call the object asked.
    const Expr* size_of(const Expr* e, bool* empty = nullptr) {
        e = strip(e);
        if (e->kind == ExprKind::Cond && e->a->kind == ExprKind::Lt && strip(e->b)->ival == size_word && strip(e->a->a)->ival == inline_length)
            return cxx_owner_word(strip(e->a->a)) ? cxx_owner_word(strip(e->b)) : nullptr;
        if (e->kind == ExprKind::Member && e->ival == size_word) return cxx_owner_word(e);
        if (e->kind != ExprKind::Call || !e->fn) return nullptr;
        const CxxCallee& c = ty.callee(e->fn, e);
        if (!c.std || !c.method || !cxx_one_of(c.member, {"size", "length", "empty"}) || e->args().empty()) return nullptr;
        if (c.member == "empty" ? !empty : false) return nullptr;
        if (empty) *empty = c.member == "empty";
        return e->args()[0];
    }
    CxxLoans sized_object(const Expr* o) { return CxxTypes::bare(o->ty)->is_struct() ? borrow_quiet(o) : value_quiet(o).loans; }
    CxxLoans borrow_quiet(const Expr* o) {
        const bool was = reported_off;
        const CxxState keep = st;
        reported_off = true;
        CxxLoans l = borrow(o, o->loc);
        reported_off = was, st = keep;
        return l;
    }
    void counted(const Expr* x, CxxState& f) {
        const auto one = [&](const Expr* o, CxxState& in) {
            if (const CxxLoans l = sized_object(o); l.size() == 1) in.some[l[0].loan.place] = true;
        };
        bool empty = false;
        if (const Expr* o = size_of(x, &empty)) return one(o, empty ? f : st);
        const Expr *l = x->a, *r = x->b;
        ExprKind k = x->kind;
        if (k != ExprKind::Eq && k != ExprKind::Ne && k != ExprKind::Lt && k != ExprKind::Le && k != ExprKind::Gt && k != ExprKind::Ge) return;
        const Expr* o = size_of(l);
        if (!o) {
            o = size_of(r), std::swap(l, r);
            k = k == ExprKind::Lt ? ExprKind::Gt : k == ExprKind::Gt ? ExprKind::Lt : k == ExprKind::Le ? ExprKind::Ge : k == ExprKind::Ge ? ExprKind::Le : k;
        }
        if (!o) return;
        // What the size is compared with, when it cannot be negative.
        const Expr* c = strip(r);
        const bool known = c->kind == ExprKind::Int && c->ival >= 0, positive = known && c->ival > 0;
        const bool natural = known || (r->ty->is_unsigned() && r->ty->size == 8 && strip(r)->ty->is_unsigned());
        if (known && !c->ival && (k == ExprKind::Eq || k == ExprKind::Ne)) return one(o, k == ExprKind::Eq ? f : st);
        if (positive && k == ExprKind::Eq) return one(o, st);
        if (natural && k == ExprKind::Gt) return one(o, st);
        if (positive && k == ExprKind::Ge) return one(o, st);
        if (natural && k == ExprKind::Le) return one(o, f);
        if (positive && k == ExprKind::Lt) return one(o, f);
    }
    bool holds_element(const CxxLoans& l) {
        return !l.empty() && std::ranges::all_of(l, [&](const CxxHeld& h) { return st.some.contains(h.loan.place); });
    }
    void needs_element(const CxxLoans& l, SrcLoc at) {
        CxxPlace of;
        if (!holds_element(l) || (proving && !(container_at(l, &of) && st.sizes.asked.contains(of)))) report(at, 4, "nothing checks that there is an element to remove: test empty() just before");
    }
    // After push_back() there is one.
    void library_added(const Expr* e) {
        if (!e->fn) return;
        const StringView n = interner().name(e->fn->name);
        usize self = 0;
        // A checked read of an element stops the program when there is none.
        if (n == "__ftl_hard_index" && e->args().size() == 2) {
            if (const Expr* o = size_of(e->args()[1]))
                if (const CxxLoans l = sized_object(o); l.size() == 1) st.some[l[0].loan.place] = true;
            return;
        }
        const auto count = [&](usize i) { return e->args().size() > i && strip(e->args()[i])->kind == ExprKind::Int && strip(e->args()[i])->ival > 0; };
        if (n != "__ftl_vec_push_slot" && n != "__ftl_str_push" && !(n == "__ftl_vec_resize" && count(1)) && !(n == "__ftl_str_set" && count(2))) {
            const CxxCallee& c = ty.callee(e->fn, e);
            if (!c.std || !c.method || !ty.built_in_call(e->fn) || !cxx_one_of(c.member, {"push", "push_back", "push_front", "emplace_back", "emplace_front"})) return;
            self = usize(max(c.sret, 0));
        }
        if (e->args().size() <= self) return;
        if (const CxxLoans l = value_quiet(e->args()[self]).loans; l.size() == 1) st.some[l[0].loan.place] = true;
    }

    // ---- Iterators given to the library, which does not check them either

    struct Spot {
        char kind = '?'; // b: begin() of a container, e: its end(), v: a variable at an element
        CxxLoans of;
    };
    // What makes the temporary t in e.
    const Expr* maker(const Expr* e, const Var* t) {
        if (!e) return nullptr;
        if (e->kind == ExprKind::Assign && e->a->kind == ExprKind::Var && e->a->var == t) return e->b;
        if (e->kind == ExprKind::Call && e->fn)
            for (const Expr* x : e->args())
                if (const Expr* o = strip(x); o->kind == ExprKind::AddrOf && o->a->kind == ExprKind::Var && o->a->var == t) return e;
        if (const Expr* x = maker(e->a, t)) return x;
        return maker(e->b, t);
    }
    Spot spot(const Expr* e, const Expr* made = nullptr) {
        e = strip(e);
        if (e->kind == ExprKind::Comma) {
            const Spot s = spot(e->b, e->a);
            return s.kind == '?' && made ? spot(e->b, made) : s;
        }
        if (e->kind == ExprKind::AddrOf || e->kind == ExprKind::Deref || (e->kind == ExprKind::Member && !e->ival)) return spot(e->a, made);
        if (e->kind == ExprKind::Var) {
            if (e->var->is_temp) {
                const Expr* x = maker(made, e->var);
                return x ? spot(x) : Spot{};
            }
            const Var* v = var_of(e);
            if (auto it = st.held.find(v); st.in_range.contains(v) && it != st.held.end()) return {'v', it->second};
            return {};
        }
        if (e->kind != ExprKind::Call || !e->fn) return {};
        const CxxCallee& c = ty.callee(e->fn, e);
        const usize self = usize(max(c.sret, 0));
        if (!c.std || e->args().size() <= self) return {};
        if ((c.ctor && e->args().size() > self + 1) || cxx_one_of(c.member, {"make_move_iterator", "move", "forward"})) return spot(e->args()[self + c.ctor]);
        const char k = cxx_one_of(c.member, {"begin", "cbegin", "rbegin", "crbegin"}) ? 'b' : cxx_one_of(c.member, {"end", "cend", "rend", "crend"}) ? 'e' : '?';
        if (k == '?') return {};
        return {k, value_quiet(e->args()[self]).loans};
    }
    static bool one_container(const Spot& a, const Spot& b) {
        const auto root = [](const Spot& s) {
            CxxPlace p = s.of[0].loan.place;
            while (!p.path.empty() && CxxPlace::any_elem(p.path.back())) p.path.pop_back();
            return p;
        };
        return a.of.size() == 1 && b.of.size() == 1 && root(a) == root(b);
    }
    void library_iterators(const Expr* e, const Func* f, const CxxCallee& c, usize self, usize first, usize n) {
        if (!ty.built_in_call(f) || c.member.starts_with("operator")) return;
        if (cxx_one_of(c.member, {"next", "prev", "advance", "distance", "make_move_iterator", "back_inserter", "front_inserter", "inserter", "move", "forward", "to_address", "addressof", "swap"}) && n - first < 3 && !(c.member == "move" && n - first > 1)) return;
        if (c.method && library_iterator(f->cls)) return; // an iterator made from another
        const auto iter = [&](usize i) {
            const CxxClass* k = ty.cls(CxxTypes::pointee(f->ty->params[i]));
            if (k) return library_iterator(f->ty->params[i]) && !k->name.contains("insert_iterator") && !k->name.contains("stream") && !k->name.contains("directory");
            return f->ty->params[i]->is_ptr() && library_pointer(e->args()[i]);
        };
        const CxxClass* made = c.ctor ? ty.cls(f->cls) : nullptr;
        for (usize i = first; i < n; ++i) {
            // A container or span made from a pointer, for as many elements as it is told.
            if (made && (made->name == "std::span" || (made->lib && made->lib->members.size() > 8)) && f->ty->params[i]->kind == TypeKind::Ptr && f->ty->params[i]->base->kind != TypeKind::Func && !iter(i)
                && made->name != "std::basic_string" && made->name != "std::basic_string_view")
                return report(e->args()[i]->loc, 30, "nothing checks how many elements there are at this raw pointer: use the container or array itself");
            if (!iter(i)) continue;
            const SrcLoc at = e->args()[i]->loc;
            if (const CxxClass* k = ty.cls(CxxTypes::pointee(f->ty->params[i])); k && !k->name.contains("contig_iter") && !k->name.ends_with("reverse_iterator") && !k->name.ends_with("move_iterator"))
                return report(at, 145, "nothing checks an iterator of this container against its end: pass the container to a std::ranges function, use a range-for loop, or erase by key");
            const Spot x = spot(e->args()[i]);
            const bool text = c.method && !c.ctor && c.cls == "std::basic_string", position = c.method && !c.ctor && !cxx_one_of(c.member, {"assign", "append"}) && i == first;
            if (i + 1 < n && iter(i + 1) && !(position && c.member != "erase" && c.member != "replace")) {
                usize last = i + 1;
                Spot y = spot(e->args()[last]);
                if (last + 1 < n && iter(last + 1) && cxx_one_of(c.member, {"rotate", "nth_element", "partial_sort", "inplace_merge"})) {
                    if (y.kind == '?' || !one_container(x, y)) return report(e->args()[last]->loc, 133, "nothing checks that this position is inside the container: compare it with end() first, or use a loop");
                    y = spot(e->args()[++last]);
                }
                if (text || (x.kind != 'b' && x.kind != 'v') || y.kind != 'e' || !one_container(x, y))
                    return report(at, 132, "nothing checks that these two iterators are the start and end of one container: pass the whole container");
                i = last;
                continue;
            }
            if (position) {
                const Spot here{'b', value_quiet(e->args()[self]).loans};
                const bool adds = c.member.starts_with("insert") || c.member.starts_with("emplace");
                const bool ok = !text && one_container(x, here) && (adds ? x.kind == 'b' || x.kind == 'e' : x.kind == 'v' || (x.kind == 'b' && holds_element(here.of)));
                if (!ok) return report(at, 133, adds ? "nothing checks that this position is inside the container: insert at begin() or end()" : "nothing checks that there is an element at this position: compare the iterator with end() first, or use std::erase");
                continue;
            }
            // An algorithm that writes over the range it reads.
            if (x.kind == 'b' && i >= first + 2 && !c.method && iter(i - 2) && one_container(x, spot(e->args()[i - 2])) && spot(e->args()[i - 2]).kind == 'b') continue;
            if (x.kind != 'v' && !(c.member == "iter_swap" && x.kind == 'b' && holds_element(x.of))) report(at, 133, "nothing checks that this position is inside the container: compare it with end() first, or use a loop");
        }
    }
    // Members that take an element away without looking whether there is one, and views made longer than what they view.
    void unchecked(const Expr* e, const Func* f, const CxxCallee& c, usize self, usize first, usize n) {
        if (!c.std || !c.method || !ty.built_in_call(e->fn)) return;
        if (c.member == "operator[]" && (c.cls == "std::unique_ptr" || c.cls == "std::shared_ptr")) return report(e->loc, 147, "a smart pointer to an array does not know its length, so nothing checks this index: use std::vector");
        if (c.cls == "std::array" && (c.member == "front" || c.member == "back") && std::ranges::any_of(CxxTypes::bare(f->cls)->sd->fields, [](const Field& x) { return x.ty->kind == TypeKind::Array && !x.ty->count; }))
            return report(e->loc, 36, "this array has no elements");
        if (c.cls == "std::span") {
            // A span's length as part of its type is taken on trust when the span is made from one that has its own.
            auto extent = [](const Type* t) {
                t = CxxTypes::pointee(t);
                if (t->sd)
                    for (const Field& x : t->sd->fields)
                        if (interner().name(x.name) == "__n") return !x.ty->is_struct();
                return true;
            };
            const bool trims = !c.ctor && n == first && cxx_one_of(c.member, {"first", "last", "subspan"});
            const Type* pt = c.ctor && n > first ? CxxTypes::pointee(f->ty->params[first]) : nullptr;
            const bool sized = pt && (pt->kind == TypeKind::Array || (pt->sd && ty.cls(pt)->name == "std::array") || (pt->sd && ty.cls(pt)->name == "std::span" && !extent(pt)));
            if (trims || (c.ctor && n > first && !extent(f->cls) && !sized)) report(e->loc, 28, "nothing checks that the span is this long: use a span of any length, and its members that take a count");
            return;
        }
        if (!(c.member.starts_with("pop") || c.member.starts_with("remove_"))) return;
        const CxxLoans object = value_quiet(e->args()[self]).loans;
        if (cxx_one_of(c.member, {"pop_front", "pop_back", "pop"}) && !c.cls.contains("filesystem")) needs_element(object, e->loc);
    }
    // A call that may move an iterator, or shorten a view, it is given.
    void moved_on(const Expr* e, const Func* f, const CxxCallee& c, usize self, usize n) {
        for (usize i = self; i < n; ++i) {
            const Expr* o = strip(e->args()[i]);
            if (o->kind == ExprKind::AddrOf) o = strip(o->a);
            if (o->kind != ExprKind::Var || (c.method && i == self ? f->const_method || !cxx_one_of(c.member, {"operator++", "operator--", "operator+=", "operator-=", "operator=", "remove_prefix", "remove_suffix", "swap"}) : !ty.param_writes(f, i))) continue;
            st.in_range.erase(var_of(o));
            const CxxClass* k = ty.cls(CxxTypes::pointee(o->var->ty));
            if (k && k->view) std::erase_if(st.some, [&](auto& x) { return x.first.root == var_of(o); });
        }
    }
    // Writing through a std::back_inserter changes the container.
    void inserting(const Expr* e, const Func* f, const CxxCallee& c, const Vec<CxxLoans>& direct, const Vec<CxxLoans>& inner, usize self, usize n) {
        if (c.ctor || c.dtor) return;
        for (usize i = self; i < n; ++i)
            if (const CxxClass* k = ty.cls(CxxTypes::pointee(f->ty->params[i])); k && k->std && k->name.contains("insert_iterator")) {
                CxxLoans into = inner[i];
                for (const CxxHeld& h : content(direct[i])) cxx_add(into, {h});
                for (const CxxHeld& h : into) {
                    CxxPlace x = h.loan.place;
                    while (!x.path.empty() && CxxPlace::any_elem(x.path.back())) x.path.pop_back();
                    const Expr* o = strip(e->args()[i]);
                    if (o->kind == ExprKind::AddrOf) o = strip(o->a);
                    for (usize k = c.method ? n : self; k < n; ++k)
                        if (k != i && (std::ranges::any_of(inner[k], [&](const CxxHeld& y) { return y.loan.place.held_by(x); }) || std::ranges::any_of(direct[k], [&](const CxxHeld& y) { return !y.loan.place.root->is_temp && overlaps(y.loan.place, x); })))
                            report(e->loc, 1, "this adds to the container it is reading, which can move what it reads: collect the new elements in another one first");
                    change(x, e->loc, true, o->kind == ExprKind::Var ? var_of(o) : nullptr);
                    // What the algorithm read may be, or may hold, what the new elements borrow.
                    if (!ty.borrows(CxxTypes::element_of(CxxTypes::pointee(x.root->ty)))) continue;
                    for (usize k = self; k < n; ++k)
                        if (k != i) keep(x.root, content(inner[k]), e->loc), keep(x.root, inner[k], e->loc);
                }
            }
    }
    // The reference a catch clause declares.
    static bool from_exception(const Expr* e) {
        bool found = false;
        cxx_each(e, [&](const Expr* x) { found |= x->kind == ExprKind::Var && interner().name(x->var->name) == "__ftl_exc_obj"; });
        return found;
    }

    // A std::string put where the element type is a view: the element is made from it, and borrows it.
    void view_of_owner(const Expr*, const Func* f, const CxxCallee& c, usize i, const CxxLoans& direct, CxxLoans& inner) {
        const Type* pt = f->ty->params[i];
        const CxxClass* k = ty.cls(CxxTypes::pointee(pt));
        if (!k || !k->owner || k->borrows || pt->kind != TypeKind::Ref) return;
        bool views = false;
        CxxTypes::each_bound(c.on ? c.on : CxxTypes::bare(f->cls)->sd, [&](const Type* t) { views |= ty.borrows(t); });
        if (!views) return;
        for (CxxHeld h : direct) h.loan.place = h.loan.place.step(CxxPlace::elem), cxx_add(inner, {h});
    }

    // ---- Calls of the runtime

    // Text whose length is known: a literal, or what a string or view holds.
    static bool sized_text(const Expr* e, const Expr* count) {
        e = strip(e);
        if (e->kind == ExprKind::AddrOf && e->a->kind == ExprKind::Str) e = e->a;
        else if (e->kind == ExprKind::AddrOf) return false;
        if (e->kind == ExprKind::Call && !count) return false;
        if (e->kind == ExprKind::Str) return !count || (strip(count)->kind == ExprKind::Int && strip(count)->ival < max(e->ty->count, i64(1)));
        if (e->kind == ExprKind::Add) return false;
        if (cxx_string_data(e)) return true;
        return e->kind != ExprKind::Var || e->var->is_temp;
    }
    void no_rule(SrcLoc at, const String& what) { report(at, 28, "--strict has no rule for " + what + " yet: use another way to write this"); }
    // The library's classes whose fields are part of what they promise; the others' are read by their own functions only.
    bool library_storage(const Type* t) {
        const CxxClass* k = ty.cls(t);
        return k && cxx_one_of(k->name, {"std::variant", "std::function", "std::expected", "std::optional", "std::array"}) && ty.built_in(CxxTypes::bare(t)->sd);
    }
    void library_field(const Expr* e) {
        const CxxClass* k = ty.cls(e->a->ty);
        if (!k || !k->std || k->view || k->closure || !ty.built_in(CxxTypes::bare(e->a->ty)->sd) || CxxTypes::bare(e->a->ty)->is_owning()) return;
        if (cxx_one_of(k->name, {"std::pair", "std::tuple", "std::array", "std::complex", "std::exception_ptr", "std::variant", "std::function", "std::expected", "std::optional", "std::atomic",
                                  "std::basic_istream", "std::basic_ostream", "std::basic_iostream", "std::basic_ios", "std::ios_base"}) || k->name.starts_with("std::__ftl_co_") || k->name.ends_with("_result") || k->name.ends_with("div_t")) return;
        no_rule(e->loc, "this use of '" + k->name + "'");
    }

    // s.append(s), or of a view of s: the callee has one object under two names.
    void shares(const Expr* e) {
        auto it = cxx_unit.named.find(CxxUnit::key(e->loc));
        if (it == cxx_unit.named.end() || !cxx_unit.sites.contains(CxxUnit::key(e->loc)) || reported_off) return;
        const CxxUnit::Named& c = it->second;
        const bool text = CxxTypes::pointee(c.obj->ty)->is_string();
        auto reach = [&](const Expr* x) { return CxxTypes::bare(x->ty)->is_struct() || CxxTypes::bare(x->ty)->is_owning() ? borrow_quiet(x) : value_quiet(x).loans; };
        if (c.name == "=") {
            // The parts are written one at a time, and none of them is read.
            if (const Expr* o = strip(c.obj); e->is_lvalue() && (o->kind == ExprKind::Var || (o->kind == ExprKind::Deref && strip(o->a)->kind == ExprKind::Var && copy_param(strip(o->a)->var))))
                for (const CxxHeld& h : borrow_quiet(o)) std::erase_if(st.moved, [&](auto& m) { return m.first.within(h.loan.place); });
            if (!c.moved) return;
        }
        const CxxLoans self = reach(c.obj);
        for (usize i = 0; i < c.args.size(); ++i) {
            const Expr* x = c.args[i];
            const Type* t = CxxTypes::pointee(x->ty);
            if (t->is_arith() || (!text && !x->xvalue && !(c.moved >> min(i, usize(63)) & 1))) continue;
            CxxLoans with = x->is_lvalue() || x->xvalue ? reach(x) : CxxLoans();
            if (const CxxClass* k = ty.cls(t); k && k->view) cxx_add(with, value_quiet(x).loans), cxx_add(with, content(CxxLoans(with)));
            for (const CxxHeld& a : self)
                for (const CxxHeld& b : with)
                    if (!a.loan.place.root->is_temp && overlaps(a.loan.place, b.loan.place)) return report(x->loc, 1, "this argument is part of what the call changes, or may be: copy it to a variable first");
        }
    }

    CxxValue runtime_call(const Expr* e, StringView name) {
        CxxValue r;
        // Nothing after a throw runs, and a handler starts from what holds here.
        if (name == "__ftl_throw_point") {
            for (CxxState* t : tries) t->join(st);
            st.dead = true;
            return r;
        }
        const Vec<Expr*>& args = e->args();
        const StringView rule = cxx_runtime_effects(name.substr(0, name.find('<')));
        if (rule.empty()) {
            bool plain = !CxxTypes::bare(e->ty)->is_struct() && !ty.borrows(e->ty);
            for (const Expr* x : args) {
                use(value(x).loans);
                plain &= strip(x)->kind == ExprKind::Str || (CxxTypes::bare(x->ty)->is_arith() && !cxx_address_word(strip(x)->ty)) || strip(x)->kind == ExprKind::Int || (!ty.borrows(x->ty) && !ty.borrows(strip(x)->ty) && !CxxTypes::bare(x->ty)->is_struct());
            }
            if (!plain) no_rule(e->loc, "the library operation '" + String(name) + "'");
            return r;
        }
        if (name == "__ftl_str_resize_zeroed" && args.size() > 1 && strip(args[1])->kind == ExprKind::Sub && size_of(strip(args[1])->a)) needs_element(value_quiet(args[0]).loans, e->loc);
        // An iterator of a list, map, set or deque says nothing of where its container ends.
        if (name.starts_with("__ftl_range_assign") && args.size() >= 3)
            if (const CxxClass* k = ty.cls(CxxTypes::pointee(e->fn->ty->params.back())); k && k->std && std::ranges::any_of(Vec<StringView>{"list", "map", "set", "deque", "tree", "hash", "node"}, [&](StringView w) { return k->name.contains(w); }))
                report(e->loc, 144, "nothing checks that these two iterators belong to one container: add the elements in a loop");
        if (name.starts_with("__ftl_range_assign") && args.size() >= 3)
            if (const Spot x = spot(args[args.size() - 2]), y = spot(args.back()); (x.kind != 'b' && x.kind != 'v') || y.kind != 'e' || !one_container(x, y))
                report(args[args.size() - 2]->loc, 132, "nothing checks that these two iterators are the start and end of one container: pass the whole container");
        Vec<CxxLoans> a(args.size());
        CxxLoans read_from;
        auto does = [&](usize i) {
            if (i >= rule.size() && rule.contains('*') && i < e->fn->ty->params.size() && ty.param_writes(e->fn, i)) return 'o';
            return i < rule.size() && rule[i] != '>' ? rule[i] : rule.contains('*') ? 'r' : '.';
        };
        for (usize i = 0; i < args.size(); ++i) {
            const char d = does(i);
            // *it handed to a string operation, which reads the text there.
            referring = d != 'n' && d != 'f' && name.starts_with("__ftl_str");
            a[i] = d == 'n' || d == 'f' ? value_quiet(args[i]).loans : value(args[i]).loans;
            if (d == 'n' || d == 'f') continue;
            use(a[i]);
            if (d == '.' || (strip(args[i])->ty->is_arith() && a[i].empty())) continue;
            if (d == 't' && !sized_text(args[i], i + 1 < args.size() ? args[i + 1] : nullptr))
                report(e->loc, 30, "nothing checks where the text at this raw pointer ends: use a std::string_view");
            if (d == 'z' && !ends_in_zero(args[i]))
                report(e->loc, 30, "nothing checks where the text at this raw pointer ends: use c_str() of a std::string");
            for (const CxxHeld& h : a[i]) read(h.loan.place, args[i]->loc, true);
            if (d == 'r' || d == 't') cxx_add(read_from, content(a[i]));
            for (usize k = 0; k < i; ++k)
                if (does(k) == 'o' || does(k) == 'n')
                    for (const CxxHeld& x : a[k])
                        for (const CxxHeld& y : a[i])
                            if (overlaps(x.loan.place, y.loan.place) && !x.loan.place.root->is_temp)
                                report(e->loc, 1, "what is read here is part of what this changes, or may be: copy it to a variable first");
        }
        // An argument read here can borrow from the string or vector that is about to change; it was read first.
        const bool emptied = args.size() > 1 && does(0) == 'o' && strip(args[1])->kind == ExprKind::Int && !strip(args[1])->ival && rule.contains('0');
        for (usize i = 0; i < args.size(); ++i) {
            const char d = does(i);
            if (d != 'n' && d != 'o' && d != 'p' && d != 'f') continue;
            for (const CxxHeld& h : a[i]) {
                const CxxPlace& x = h.loan.place;
                change(x, e->loc);
                frozen(h.loan, args[i]->loc);
                if (d == 'n' || emptied) set_place(x);
                if (!read_from.empty()) keep(x.root, read_from, e->loc);
            }
        }
        if (rule.contains('>'))
            for (usize i = 0; i < args.size(); ++i)
                if (does(i) != '.')
                    for (CxxHeld h : a[i]) {
                        if (does(i) == 'o' || does(i) == 'R') h.loan.place = h.loan.place.step(CxxPlace::elem);
                        cxx_add(r.loans, {h});
                    }
        return r;
    }
//@end
