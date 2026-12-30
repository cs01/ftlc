// MIT License, see LICENSE
// --strict: a member of a '_Tagged_by' union is read or written only where the
// tag is known to name it.
//
// One walk over a body carries the values each tag may hold: states at loop heads
// and labels only lose facts, the walk is repeated until none changes, and errors
// come from one last walk.

#include "front/parser_impl.h"

namespace Ftl {

namespace {

// 'p->a.b' and '(*p).a.b' are the same path: which one it is follows from the types.
struct TagPath {
    const Var* root = nullptr;
    Vec<u32> names;
    Vec<bool> overlaps; // the field at each step shares its bytes with its siblings
    explicit operator bool() const { return root; }
    bool operator==(const TagPath& o) const { return root == o.root && names == o.names; }
};
// No values: the tag may hold anything, but its member is known not to be written yet.
struct TagFact {
    TagPath at;
    Vec<i64> values; // sorted
    bool written = true; // false after the tag changes, until the member it names is written
    bool operator==(const TagFact&) const = default;
};
struct TagState {
    bool live = true;
    Vec<TagFact> facts;
};

}

struct Parser::StrictTagFlow {
    Parser& p;
    Func* f;
    TagState st{};
    UnorderedSet<const Var*> taken; // locals whose address went somewhere
    UnorderedMap<const void*, TagState> kept;
    UnorderedMap<i64, TagState> labels;
    Vec<i64> all_labels;
    Vec<TagState*> breaks, continues;
    struct Choice {
        const TagState* in;
        TagPath tag;
    };
    Vec<Choice> switches;
    UnorderedSet<u64> told;
    bool settled = false, changed = false, any = false;
    int quiet = 0;

    template <class T, class... Ts>
    void report(SrcLoc loc, SafeC code, FmtFor<T, Ts...> fmt, const T& a, const Ts&... as) {
        if (settled && !quiet && st.live && told.insert(u64{loc.line} << 32 | loc.col).second) strict_error(loc, code, fmt, a, as...);
    }
    static String of(u32 sym) { return String(interner().name(sym)); }

    // ---- Names

    static const Expr* skip(const Expr* e) {
        while (e->kind == ExprKind::Cast && e->a->ty->is_scalar() && e->ty->is_scalar() && e->ty->size >= e->a->ty->size) e = e->a;
        return e;
    }
    const Field* field(const Expr* m) const {
        const StructDef* sd = m->a->ty->is_struct() ? m->a->ty->sd : nullptr;
        if (!sd) return nullptr;
        // Two members of a union may share both offset and type: only the parser knew the name.
        auto it = p.strict_.union_names.find(m);
        const Field* loose = nullptr;
        for (const Field& x : sd->fields) {
            if (it != p.strict_.union_names.end() ? x.name != it->second : x.offset != u32(m->ival) || x.bit_offset != m->bit_offset) continue;
            if (Types::unqual(x.ty) == Types::unqual(m->ty)) return &x;
            if (!loose) loose = &x;
        }
        return loose;
    }
    TagPath path(const Expr* e) const {
        e = skip(e);
        switch (e->kind) {
            case ExprKind::Var: {
                TagPath t;
                t.root = e->var;
                return t;
            }
            case ExprKind::Deref:
            case ExprKind::AddrOf: return path(e->a);
            case ExprKind::Member: {
                TagPath t = path(e->a);
                const Field* x = field(e);
                if (!t || !x) return {};
                t.names.push_back(x->name), t.overlaps.push_back(x->in_union || e->a->ty->sd->is_union);
                return t;
            }
            default: return {};
        }
    }
    const StrictBan::Tag* tag_of(const Expr* m) const {
        if (m->kind != ExprKind::Member) return nullptr;
        const Field* x = field(m);
        for (const auto& t : p.strict_ban().tags)
            if (x && t.in == m->a->ty->sd && t.field == x->name) return &t;
        return nullptr;
    }
    static const Field* tag_field(const StrictBan::Tag& t) {
        for (const Field& x : t.in->fields)
            if (x.name == t.field) return &x;
        return nullptr;
    }

    // ---- Facts

    TagFact* fact(const TagPath& at) {
        for (TagFact& x : st.facts)
            if (x.at == at) return &x;
        return nullptr;
    }
    void set(const TagPath& at, Vec<i64> values, bool written) {
        erase_if(st.facts, [&](const TagFact& x) { return x.at == at; });
        if (values.empty() && written) return;
        sort(values);
        st.facts.push_back({at, std::move(values), written});
    }
    // A member not written since its tag changed stays so when the tag is forgotten:
    // a later test says which member it is, not that its bytes are there.
    template <class F>
    void forget(F&& gone) {
        for (TagFact& x : st.facts)
            if (gone(x.at)) x.values.clear();
        erase_if(st.facts, [](const TagFact& x) { return x.values.empty() && x.written; });
    }
    void narrow(TagState& s, const TagPath& at, i64 v) {
        swap(st, s);
        const TagFact* was = fact(at);
        const bool written = !was || was->written;
        set(at, {v}, written);
        swap(st, s);
    }
    // What a call, or a store through another name, may change.
    bool shared(const Var* v) const { return v->global || v->tls || v->ty->is_ptr() || contains(f->params, v) || taken.contains(v); }

    static void join(TagState& a, const TagState& b) {
        if (!b.live) return;
        if (!a.live) return void(a = b);
        Vec<TagFact> out;
        for (const TagFact& x : a.facts) {
            auto y = find(b.facts, x.at, &TagFact::at);
            TagFact z = x;
            if (y == b.facts.end()) {
                z.values.clear();
            } else {
                if (x.values.empty() || y->values.empty()) z.values.clear();
                else for (i64 v : y->values)
                    if (!contains(z.values, v)) z.values.push_back(v);
                z.written = x.written && y->written;
            }
            sort(z.values);
            if (!z.values.empty() || !z.written) out.push_back(std::move(z));
        }
        for (const TagFact& y : b.facts)
            if (!y.written && find(a.facts, y.at, &TagFact::at) == a.facts.end()) out.push_back({y.at, {}, false});
        a.facts = std::move(out);
    }
    static bool same(const TagState& a, const TagState& b) {
        return a.live == b.live && a.facts.size() == b.facts.size()
            && std::ranges::all_of(a.facts, [&](const TagFact& x) { return contains(b.facts, x); });
    }
    static TagState dead() {
        TagState s;
        s.live = false;
        return s;
    }
    void arrive(TagState& at) {
        TagState was = at;
        join(at, st);
        changed |= !same(was, at);
    }

    // ---- Expressions

    // A member of a tagged union, named here. write: the whole member is assigned.
    void access(const Expr* m, bool write) {
        const Field* x = field(m);
        if (!x) return;
        const StructDef* sd = m->a->ty->sd;
        const StructDef* members = x->anon_of ? x->anon_of : sd;
        const StrictLevel* on = p.strict_ann(members);
        if (!on || !on->has(Ann::TaggedBy)) return;
        // An unnamed union's members are fields of the struct that holds the tag.
        const Expr* holder = members == sd ? skip(m->a) : m;
        if (holder->kind != ExprKind::Member) return report(m->loc, SafeC::UnionMember,
                                                            "'{}' is reached through something whose tag cannot be followed here: "
                                                            "reach it from the struct that holds the tag", of(x->name));
        const StrictBan::Tag* t = nullptr;
        for (const auto& k : p.strict_ban().tags)
            if (k.members == members && k.in == holder->a->ty->sd) t = &k;
        if (!t) return;
        TagPath at = path(holder->a);
        if (!at) return report(m->loc, SafeC::UnionMember,
                               "'{}' is reached through something whose tag cannot be followed here (an array element, or what a call "
                               "returned): take a pointer to the struct first, and test the tag through it", of(x->name));
        at.names.push_back(t->field), at.overlaps.push_back(false);
        Vec<i64> mine;
        for (auto [v, name] : t->values)
            if (name == x->name) mine.push_back(v);
        if (mine.empty()) return; // no '_When': reported where it is declared
        TagFact* known = fact(at);
        const bool ok = known && !known->values.empty()
            && std::ranges::all_of(known->values, [&](i64 v) { return contains(mine, v); });
        if (ok && write) known->written = true;
        else if (ok && !known->written)
            report(m->loc, SafeC::UnionMember,
                   "the tag '{}' now names '{}', but '{}' has not been written since the tag changed, so it holds another member's bytes: "
                   "assign the whole member first", of(t->field), of(x->name), of(x->name));
        if (ok) return;
        const Field* tag = tag_field(*t);
        String want = std::to_string(mine[0]);
        if (tag && tag->ty->kind == TypeKind::Bool) want = mine[0] ? "true" : "false";
        else if (const Vec<Pair<u32, i64>>* all = tag ? p.enum_scope(Types::unqual(tag->ty)) : nullptr)
            for (auto [sym, v] : *all)
                if (v == mine[0]) want = of(sym);
        report(m->loc, SafeC::UnionMember,
               "{} '{}' needs the tag '{}' known to be {} here, or the union's bytes could be another member's: test it first",
               write ? "writing" : "reading", of(x->name), of(t->field), want);
    }

    void eval(const Expr* e) {
        if (!e) return;
        switch (e->kind) {
            case ExprKind::Member: return eval(e->a), access(e, false);
            case ExprKind::Assign: return assign(e);
            case ExprKind::PreInc:
            case ExprKind::PostInc:
                eval(e->a);
                if (const TagPath at = path(e->a)) forget([&](const TagPath& q) { return q == at || (at.names.empty() && q.root == at.root); });
                return;
            case ExprKind::LogNot:
            case ExprKind::LogAnd:
            case ExprKind::LogOr:
            case ExprKind::Cond: {
                TagState no;
                split(e, no);
                return join(st, no);
            }
            case ExprKind::StmtExpr: return stmt(e->body_stmt()), eval(e->a);
            case ExprKind::Call: return call(e);
            default: break;
        }
        eval(e->a), eval(e->b), eval(e->third());
        for (const Expr* a : e->args()) eval(a);
    }

    // The values an assignment can leave in a tag. False when it can be any.
    static bool values(const Expr* e, const Type* t, Vec<i64>& out) {
        while (e->kind == ExprKind::Cast && e->a->ty->is_integer()) e = e->a;
        if (e->kind == ExprKind::Cond) return values(e->b, t, out) && values(e->c, t, out);
        if (e->kind != ExprKind::Int) return false;
        i64 v = e->ival;
        if (t->kind == TypeKind::Bool) v = v != 0;
        else if (t->size < 8) {
            const int drop = 64 - int(t->size) * 8;
            v = t->is_unsigned() ? i64(u64(v) << drop >> drop) : i64(u64(v) << drop) >> drop;
        }
        if (!contains(out, v)) out.push_back(v);
        return true;
    }

    void assign(const Expr* e) {
        const Expr* lv = e->a;
        if (e->b->kind == ExprKind::InitList) {
            if (lv->kind == ExprKind::Var) return start(lv->var, e->b);
            eval(lv), eval(e->b);
        } else {
            // The right side first: what it calls may change the tag the left side needs.
            eval(e->b);
            if (lv->kind == ExprKind::Member) eval(lv->a), access(lv, true);
            else eval(lv);
        }
        const TagPath at = path(lv);
        if (const StrictBan::Tag* t = tag_of(lv)) {
            // The same tag of another struct may be this one under another name.
            for (TagFact& x : st.facts)
                if (x.at.names.back() == t->field && (!at || (x.at.root != at.root && shared(x.at.root)))) x.values.clear(), x.written = false;
            if (!at) return;
            Vec<i64> now;
            if (!values(e->b, lv->ty, now)) now.clear();
            return set(at, std::move(now), false);
        }
        if (!at) return;
        if (at.names.empty()) return forget([&](const TagPath& q) { return q.root == at.root; });
        if (!lv->ty->is_struct()) return;
        // 'e.kind = A; e.a = v;' leaves e.kind known: only what v's bytes cover is forgotten.
        forget([&](const TagPath& q) {
            if (q.root != at.root) return false;
            usize k = 0;
            while (k < q.names.size() && k < at.names.size() && q.names[k] == at.names[k]) ++k;
            return k == q.names.size() || k == at.names.size() || (at.overlaps[k] && q.overlaps[k]);
        });
    }

    void call(const Expr* e) {
        eval(e->a);
        for (const Expr* a : e->args()) eval(a);
        const Func* fn = e->fn;
        const bool library = fn && !fn->dispatcher && (fn->runtime || !fn->loc.line || diag_line_in_system_header(fn->loc.line));
        bool calls_back = false;
        for (const Expr* a : e->args()) calls_back |= a->ty->is_ptr() && a->ty->base->kind == TypeKind::Func;
        bool changes = !(library && !calls_back) && !(fn && !fn->dispatcher && (fn->attrs & FnAttr::Const));
        for (const Expr* a : e->args()) {
            const Type* t = a->ty;
            if (!t->is_ptr() || t->base->kind == TypeKind::Func || t->const_pointee || ((t->pcv | t->base->cv) & Type::cv_const)) continue;
            changes = true;
            const Expr* r = a;
            while (r->kind == ExprKind::Cast || r->kind == ExprKind::AddrOf || r->kind == ExprKind::Deref || r->kind == ExprKind::Member
                   || ((r->kind == ExprKind::Add || r->kind == ExprKind::Sub) && r->a->ty->is_ptr()))
                r = r->a;
            if (r->kind == ExprKind::Var) forget([&](const TagPath& q) { return q.root == r->var; });
        }
        if (changes) forget([&](const TagPath& q) { return shared(q.root); });
        if (fn && never_returns(fn)) st.live = false;
    }

    // ---- Conditions

    // Runs a condition. The state becomes the one where it holds; 'no' gets the other.
    void split(const Expr* e, TagState& no) {
        switch (e->kind) {
            case ExprKind::LogNot: {
                TagState yes;
                split(e->a, yes);
                no = std::move(st), st = std::move(yes);
                return;
            }
            case ExprKind::LogAnd: {
                TagState first;
                split(e->a, first), split(e->b, no);
                return join(no, first);
            }
            case ExprKind::LogOr: {
                TagState rest;
                split(e->a, rest);
                TagState yes = exchange(st, std::move(rest));
                split(e->b, no);
                return join(st, yes);
            }
            case ExprKind::Cond: {
                TagState other, no_b, no_c;
                split(e->a, other);
                split_value(e->b, no_b);
                TagState yes = exchange(st, std::move(other));
                split_value(e->c, no_c);
                join(st, yes), join(no_b, no_c);
                no = std::move(no_b);
                return;
            }
            case ExprKind::Comma: return eval(e->a), split_value(e->b, no);
            case ExprKind::StmtExpr: return stmt(e->body_stmt()), split_value(e->a, no);
            case ExprKind::Cast:
                if (e->ty->is_scalar() && e->a->ty->is_scalar() && (e->ty->kind == TypeKind::Bool || e->ty->size >= e->a->ty->size)) return split(e->a, no);
                break;
            case ExprKind::Eq:
            case ExprKind::Ne: {
                const Expr *a = skip(e->a), *b = skip(e->b);
                if (a->kind == ExprKind::Int) swap(a, b);
                if (b->kind != ExprKind::Int) break;
                eval(e->a), eval(e->b);
                return known(a, b->ival, e->kind == ExprKind::Eq, no);
            }
            case ExprKind::Int:
                no = st;
                (e->ival ? no : st).live = false;
                return;
            case ExprKind::Member:
                eval(e);
                if (e->ty->kind == TypeKind::Bool) return known(e, 1, true, no);
                return void(no = st);
            default: break;
        }
        eval(e);
        no = st;
    }
    void split_value(const Expr* e, TagState& no) {
        if (e->ty->is_scalar()) return split(e, no);
        eval(e), no = st;
    }
    void known(const Expr* tag, i64 v, bool equal, TagState& no) {
        no = st;
        if (!tag_of(tag)) return;
        const TagPath at = path(tag);
        if (!at) return;
        narrow(equal ? st : no, at, v);
        // A bool that is not one value is the other.
        if (tag->ty->kind == TypeKind::Bool) narrow(equal ? no : st, at, v == 0);
    }

    // ---- Declarations

    void start(const Var* v, const Expr* list) {
        forget([&](const TagPath& q) { return q.root == v; });
        for (const Expr* x : list->args()) eval(x);
        const StructDef* sd = v->ty->is_struct() ? v->ty->sd : nullptr;
        if (!sd || sd->is_union) return;
        for (const auto& t : p.strict_ban().tags) {
            if (t.in != sd) continue;
            auto given = [&](const Expr* l, usize i) {
                const Expr* x = i < l->args().size() ? l->args()[i] : nullptr;
                return x && !(x->kind == ExprKind::InitList && x->ty && x->ty->kind == TypeKind::Void && x->args().empty()) ? x : nullptr;
            };
            const Field* tag = nullptr;
            const Expr* init = nullptr;
            const Expr* filled = nullptr;
            u32 member = 0;
            for (usize i = 0; i < sd->fields.size(); ++i) {
                const Field& x = sd->fields[i];
                const Expr* g = given(list, i);
                if (x.name == t.field) tag = &x, init = g;
                else if (g && x.anon_of == t.members) filled = g, member = x.name;
                else if (g && x.ty->sd == t.members && x.ty->is_struct() && g->kind == ExprKind::InitList)
                    for (usize k = 0; k < t.members->fields.size(); ++k)
                        if (const Expr* m = given(g, k)) filled = m, member = t.members->fields[k].name;
            }
            if (!tag) continue;
            Vec<i64> now;
            if (!init) now = {0};
            else if (!values(init, tag->ty, now) || now.size() != 1) now.clear();
            const SrcLoc loc = filled && filled->loc.line ? filled->loc : list->loc;
            if (now.empty() && filled)
                report(loc, SafeC::UnionMember,
                       "the tag '{}' is known only at run time here, so nothing shows that '{}' is the member it names: test the tag, and "
                       "assign the member where it is known", of(t.field), of(member));
            else if (filled && std::ranges::none_of(t.values, [&](const auto& x) { return x.first == now[0] && x.second == member; }))
                report(loc, SafeC::UnionMember,
                       "this initializer sets the tag to {} but fills '{}', which is not the member that value names", now[0], of(member));
            TagPath at;
            at.root = v, at.names.push_back(t.field), at.overlaps.push_back(false);
            set(at, std::move(now), true);
        }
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
        TagState out = dead(), again = dead(), no = dead();
        TagState& head = kept.try_emplace(s, dead()).first->second;
        arrive(head);
        st = head;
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
            case StmtKind::Expr: return eval(s->expr);
            case StmtKind::Decl:
                if (s->var) forget([&](const TagPath& q) { return q.root == s->var; });
                if (s->var && s->expr && s->expr->kind == ExprKind::InitList) return start(s->var, s->expr);
                return eval(s->expr);
            case StmtKind::If: {
                stmt(s->init);
                TagState no;
                split(s->expr, no);
                stmt(s->body);
                TagState yes = exchange(st, std::move(no));
                stmt(s->else_stmt());
                return join(st, yes);
            }
            case StmtKind::While: return stmt(s->init), loop(s, s->expr, s->body, nullptr, true);
            case StmtKind::DoWhile: return loop(s, s->expr, s->body, nullptr, false);
            case StmtKind::For: return stmt(s->init), loop(s, s->expr, s->body, s->step_expr(), true);
            case StmtKind::Return: return eval(s->expr), void(st.live = false);
            case StmtKind::Break:
                if (!breaks.empty()) join(*breaks.back(), st);
                return void(st.live = false);
            case StmtKind::Continue:
                if (!continues.empty()) join(*continues.back(), st);
                return void(st.live = false);
            case StmtKind::Switch: {
                stmt(s->init), eval(s->expr);
                const TagState in = st;
                TagState out = dead();
                st.live = false;
                const Expr* on = skip(s->expr);
                breaks.push_back(&out), switches.push_back({&in, tag_of(on) ? path(on) : TagPath{}});
                stmt(s->body);
                breaks.pop_back(), switches.pop_back();
                join(st, out);
                if (std::ranges::none_of(s->list(), [](const Stmt* x) { return x->is_default; })) join(st, in);
                return;
            }
            case StmtKind::Case: {
                if (switches.empty()) return;
                TagState in = *switches.back().in;
                if (switches.back().tag && !s->is_default && s->case_hi() == s->case_value) narrow(in, switches.back().tag, s->case_value);
                return join(st, in);
            }
            case StmtKind::Goto:
                if (s->expr) {
                    eval(s->expr);
                    for (i64 l : all_labels) arrive(labels.try_emplace(l, dead()).first->second);
                } else {
                    arrive(labels.try_emplace(s->label, dead()).first->second);
                }
                return void(st.live = false);
            case StmtKind::Label: {
                TagState& at = labels.try_emplace(s->label, dead()).first->second;
                arrive(at);
                st = at;
                return;
            }
            case StmtKind::Try:
                for (const Stmt* x : s->list()) stmt(x);
                return stmt(s->body);
            case StmtKind::Empty: return;
        }
    }

    // ---- The body as a whole

    void look(const Expr* e) {
        if (!e) return;
        if (e->kind == ExprKind::AddrOf) {
            const Expr* r = e->a;
            while (r->kind == ExprKind::Member) r = r->a;
            if (r->kind == ExprKind::Var) taken.insert(r->var);
        }
        if (e->kind == ExprKind::Member && !any)
            if (const Field* x = field(e)) {
                const StrictLevel* on = p.strict_ann(x->anon_of ? x->anon_of : e->a->ty->sd);
                any = on && on->has(Ann::TaggedBy);
            }
        // A struct given by value is a copy, though the tree passes its address.
        if (e->kind == ExprKind::Call && e->fn)
            for (usize i = 0; i < e->args().size(); ++i) {
                const Expr* a = e->args()[i];
                const bool copy = i < e->fn->ty->params.size() && e->fn->ty->params[i]->kind == TypeKind::Ref;
                look(copy && a->kind == ExprKind::AddrOf ? a->a : a);
            }
        else
            for (const Expr* a : e->args()) look(a);
        look(e->a), look(e->b), look(e->third()), look(e->body_stmt());
    }
    void look(const Stmt* s) {
        if (!s) return;
        if (s->kind == StmtKind::Label) all_labels.push_back(s->label);
        if (s->kind == StmtKind::Decl && s->var && s->var->ty->is_struct())
            for (const auto& t : p.strict_ban().tags) any |= t.in == s->var->ty->sd;
        look(s->expr), look(s->init), look(s->body), look(s->else_stmt()), look(s->step_expr());
        for (const Stmt* x : s->list()) look(x);
    }
    void function(const Stmt* body) {
        look(body);
        if (!any) return;
        // Every walk takes facts from a kept state, or this is the last.
        for (int i = 0; i < 1000; ++i) {
            changed = false;
            st = {}, stmt(body);
            if (changed) continue;
            settled = true;
            st = {}, stmt(body);
            return;
        }
        strict_error(f->loc, SafeC::NoOwnershipRule, "this function is too complicated to follow its tagged unions; split it up");
    }
};

void Parser::strict_tags_function(Func* f, Stmt* body) {
    if (!strict_rules || !strict_ban_ || strict_ban_->tags.empty() || strict_unsafe(f) || f->body_errors) return;
    StrictTagFlow{*this, f}.function(body);
}

}
