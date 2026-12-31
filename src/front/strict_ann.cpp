// MIT License, see LICENSE
// --strict: reads Safe C's annotations and keeps them for the checkers.
//
// strip_attributes (parser.cpp) takes the annotation tokens out of the token
// stream and records each with the position of the token it stood before, so
// the parser proper sees plain C. When a declarator is done, StrictScan walks
// the same tokens again, only to learn which '*' each record belongs to. The
// result waits in strict_.pending until the variable, function or typedef
// exists. A record nothing took is an error: an annotation is never dropped.

#include "front/parser_impl.h"

namespace Ftl {

static constexpr AnnInfo ann_table[] = {
#define X(kind, tok, text, place, args) {tok, text, AnnPlace::place, AnnArgs::args},
    FTL_STRICT_ANNS(X)
#undef X
};
const AnnInfo& ann_info(Ann a) { return ann_table[usize(a)]; }

Ann ann_token(u32 sym) {
    static const Vec<u32> syms = [] {
        Vec<u32> v;
        for (const AnnInfo& i : ann_table) v.push_back(interner().intern("__ftl_ann_" + String(i.tok)));
        return v;
    }();
    for (usize k = 0; k < syms.size(); ++k)
        if (syms[k] == sym) return Ann(k);
    return Ann::Count;
}

Ann ann_attribute(u32 sym) {
    StringView n = interner().name(sym);
    if (n.size() > 4 && n.starts_with("__") && n.ends_with("__")) n = n.substr(2, n.size() - 4);
    for (Ann a : {Ann::CountedBy, Ann::CountedByOrNull, Ann::SizedBy, Ann::SizedByOrNull, Ann::EndedBy, Ann::TerminatedBy, Ann::Single,
                  Ann::Indexable, Ann::BidiIndexable, Ann::UnsafeIndexable, Ann::Noescape})
        if (ann_info(a).tok == n) return a;
    return Ann::Count;
}

void ann_attributes(LexResult& lx, usize from) {
    Vec<Token>& t = lx.tokens;
    auto is = [&](usize i, StringView w) { return i < t.size() && t[i].kind == Tok::Ident && interner().name(t[i].sym) == w; };
    auto kind = [&](usize i, Tok k) { return i < t.size() && t[i].kind == k; };
    // 'annotate("safec_x", "arg")' at i: appends its token to out, and returns where it ends.
    auto annotation = [&](usize i, Vec<Token>& out) -> usize {
        if ((!is(i, "annotate") && !is(i, "annotate_type")) || !kind(i + 1, Tok::LParen) || !kind(i + 2, Tok::StrLit)) return 0;
        StringView s = lx.strings[t[i + 2].str];
        while (!s.empty() && !s.back()) s.remove_suffix(1);
        if (!s.starts_with("safec_")) return 0;
        const bool arg = kind(i + 3, Tok::Comma) && kind(i + 4, Tok::StrLit);
        String name = "__ftl_ann_" + String(s.substr(6)) + (arg && s == "safec_owned" ? "_by" : "");
        Token x = t[i];
        x.sym = interner().intern(name);
        if (ann_token(x.sym) == Ann::Count || !kind(i + (arg ? 5 : 3), Tok::RParen)) return 0;
        out.push_back(x);
        if (!arg) return i + 4;
        StringView a = lx.strings[t[i + 4].str];
        while (!a.empty() && !a.back()) a.remove_suffix(1);
        out.push_back(t[i + 1]);
        x.sym = interner().intern(a);
        out.push_back(x), out.push_back(t[i + 5]);
        return i + 6;
    };
    auto any = [&](const Token& x) { return x.kind == Tok::Ident && interner().name(x.sym).starts_with("annotate"); };
    if (std::none_of(t.begin() + isize(from), t.end(), any)) return;
    Vec<Token> out(t.begin(), t.begin() + isize(from));
    for (usize i = from; i < t.size();) {
        if (kind(i, Tok::LBrack) && kind(i + 1, Tok::LBrack) && is(i + 2, "clang") && kind(i + 3, Tok::ColonColon))
            if (Vec<Token> x; usize e = annotation(i + 4, x))
                if (kind(e, Tok::RBrack) && kind(e + 1, Tok::RBrack)) {
                    for (const Token& y : x) out.push_back(y);
                    i = e + 2;
                    continue;
                }
        if ((is(i, "__attribute__") || is(i, "__attribute")) && kind(i + 1, Tok::LParen) && kind(i + 2, Tok::LParen)) {
            Vec<Token> x, rest;
            usize k = i + 3;
            for (; k < t.size() && !kind(k, Tok::RParen);) {
                usize e = annotation(k, x);
                if (!e) {
                    if (!rest.empty()) rest.push_back(t[i + 1]), rest.back().kind = Tok::Comma;
                    int depth = 0;
                    for (; k < t.size() && (depth || (!kind(k, Tok::Comma) && !kind(k, Tok::RParen))); ++k) {
                        depth += kind(k, Tok::LParen) ? 1 : kind(k, Tok::RParen) ? -1 : 0;
                        rest.push_back(t[k]);
                    }
                    e = k;
                }
                k = kind(e, Tok::Comma) ? e + 1 : e;
            }
            if (!x.empty()) {
                for (const Token& y : x) out.push_back(y);
                if (!rest.empty()) {
                    for (usize j = i; j < i + 3; ++j) out.push_back(t[j]);
                    for (const Token& y : rest) out.push_back(y);
                    out.push_back(t[k]), out.push_back(t[k + 1]);
                }
                i = k + 2;
                continue;
            }
        }
        out.push_back(t[i++]);
    }
    t = std::move(out);
}

static constexpr u64 ann_bit(Ann a) { return u64{1} << u32(a); }
static constexpr u64 null_kinds = ann_bit(Ann::Nullable) | ann_bit(Ann::Nonnull) | ann_bit(Ann::NullUnspecified);
static constexpr u64 bounds_kinds = ann_bit(Ann::Single) | ann_bit(Ann::Indexable) | ann_bit(Ann::BidiIndexable)
    | ann_bit(Ann::UnsafeIndexable) | ann_bit(Ann::CountedBy) | ann_bit(Ann::CountedByOrNull) | ann_bit(Ann::SizedBy)
    | ann_bit(Ann::SizedByOrNull) | ann_bit(Ann::EndedBy) | ann_bit(Ann::NullTerminated) | ann_bit(Ann::TerminatedBy);

bool StrictType::empty() const {
    if (!array.empty()) return false;
    for (const StrictLevel& l : levels)
        if (!l.empty()) return false;
    if (!fn) return true;
    if (!fn->ret.empty()) return false;
    for (const StrictType& p : fn->params)
        if (!p.empty()) return false;
    return true;
}

static int pointer_depth(Type* t, Type** leaf) {
    int n = 0;
    for (; t && (t->kind == TypeKind::Ptr || t->kind == TypeKind::Array); t = t->base) n += t->kind == TypeKind::Ptr;
    *leaf = t;
    return n;
}

// A declarator as written, before it is known which level each step is.
struct StrictRaw {
    struct Step {
        char kind; // '*', '[' or '('
        StrictLevel level;
        Vec<StrictRaw> params;
    };
    Vec<Step> steps; // from the declared name outwards
    Vec<u32> post;   // records after the name, or before it but not on a '*'
    Vec<u32> spec;   // records among the specifiers
    usize from = 0;
    SrcLoc at{};     // of the name
    const StrictType* base = nullptr; // from the typedef or typeof the specifiers name
    Type* base_ty = nullptr;
    u32 name = 0;
};

struct Parser::StrictScan {
    Parser& p;
    usize pos;
    StrictDecl& d;
    bool failed = false;

    const Token& tok(usize k = 0) const { return p.toks_[min(pos + k, p.toks_.size() - 1)]; }
    Tok kind(usize k = 0) const { return tok(k).kind; }

    template <class F>
    void here(F f) {
        const auto& recs = p.lx_.strict_recs;
        auto it = std::ranges::lower_bound(recs, u32(pos), {}, &LexResult::StrictRec::at);
        for (; it != recs.end() && it->at == pos; ++it)
            if (it->kind != u8(Ann::Count)) f(u32(it - recs.begin()));
    }
    void skip_group() { pos = p.closer(pos) + 1; }

    StrictNote* note(u32 rec) {
        d.recs.push_back(rec);
        return p.strict_note(rec);
    }

    StrictLevel star(StrictRaw& r) {
        StrictLevel l;
        for (;; ++pos) {
            here([&](u32 rec) {
                AnnPlace pl = ann_info(Ann(p.lx_.strict_recs[rec].kind)).place;
                if (pl == AnnPlace::Ptr || pl == AnnPlace::Entity) l.add(note(rec));
                else r.post.push_back(rec);
            });
            if (kind() == Tok::KwConst || kind() == Tok::KwVolatile) continue;
            if (kind() == Tok::Ident && tok().sym == S__Atomic && kind(1) != Tok::LParen) continue;
            return l;
        }
    }

    bool type_at(usize k) {
        usize sv = exchange(p.pos_, pos + k);
        p.peek_lim_ = 0;
        bool r = p.is_type_start(0);
        p.pos_ = sv, p.peek_lim_ = 0;
        return r;
    }
    void boundary(StrictRaw& r) {
        here([&](u32 rec) { r.post.push_back(rec); });
    }

    void declarator(StrictRaw& r) {
        Vec<StrictLevel> stars;
        while (kind() == Tok::Star) ++pos, stars.push_back(star(r));
        Tok k1 = kind(1);
        if (kind() == Tok::LParen
            && (k1 == Tok::Star || k1 == Tok::LParen || k1 == Tok::LBrack || (k1 == Tok::Ident && !type_at(1)))) {
            ++pos;
            declarator(r);
            if (kind() != Tok::RParen) return void(failed = true);
            ++pos;
            boundary(r);
        } else if (kind() == Tok::Ident && !marker()) {
            r.name = tok().sym, r.at = tok().loc();
            ++pos;
            boundary(r);
        }
        for (;;) {
            if (kind() == Tok::LBrack) {
                // 'int data[__counted_by(n)]'
                ++pos;
                here([&](u32 rec) {
                    if (r.steps.empty() && (ann_bit(Ann(p.lx_.strict_recs[rec].kind)) & bounds_kinds)) r.post.push_back(rec);
                });
                --pos;
                skip_group();
                r.steps.push_back({'[', {}, {}});
            } else if (kind() == Tok::LParen) {
                r.steps.push_back({'(', {}, {}});
                Vec<StrictRaw> ps;
                params(ps);
                r.steps.back().params = std::move(ps);
                if (failed) return;
            } else if (kind() == Tok::Ident && marker()) {
                ++pos;
                if (kind() == Tok::LParen) skip_group();
            } else {
                break;
            }
            boundary(r);
        }
        for (usize i = stars.size(); i-- > 0;) r.steps.push_back({'*', std::move(stars[i]), {}});
    }

    bool marker() const { return interner().name(tok().sym).starts_with("__ftl_"); }

    void params(Vec<StrictRaw>& out) {
        ++pos;
        if (kind() == Tok::RParen) return void(++pos);
        for (;;) {
            if (kind() == Tok::Ellipsis) {
                ++pos;
            } else {
                StrictRaw& r = out.emplace_back();
                specs(r, SIZE_MAX);
                declarator(r);
                if (failed) return;
            }
            if (kind() != Tok::Comma) break;
            ++pos;
        }
        if (kind() != Tok::RParen) return void(failed = true);
        ++pos;
    }

    // Walks the declaration specifiers up to `stop`, or as far as they go for a
    // parameter, whose end nobody noted.
    void specs(StrictRaw& r, usize stop) {
        r.from = pos;
        bool typed = false;
        auto word = [&](u32 sym) { return interner().name(sym); };
        for (;;) {
            here([&](u32 rec) { r.spec.push_back(rec); });
            if (pos >= stop) return;
            const Token& t = tok();
            if (t.kind == Tok::KwStruct || t.kind == Tok::KwEnum || (t.kind == Tok::Ident && t.sym == S_union)) {
                ++pos;
                while (kind() == Tok::Ident && marker()) ++pos;
                if (kind() == Tok::Ident) ++pos;
                if (kind() == Tok::LBrace) skip_group();
                typed = true;
            } else if (t.kind == Tok::Ident) {
                StringView w = word(t.sym);
                bool open = kind(1) == Tok::LParen;
                if (open && (w == "typeof" || w == "__typeof__" || w == "__typeof" || w == "typeof_unqual" || w == "_Atomic")) {
                    typeof_base(r);
                    ++pos;
                    skip_group();
                    typed = true;
                } else if (open && (marker() || w == "_Alignas" || w == "alignas" || w == "_BitInt")) {
                    typed |= w == "_BitInt";
                    ++pos;
                    skip_group();
                } else if (const Entry* e = typed ? nullptr : p.lookup(t.sym); e && e->kind == EntryKind::Type) {
                    r.base_ty = static_cast<Type*>(e->p);
                    if (usize at = usize(e->value) >> 8; at && at < p.strict_.typedefs.size())
                        r.base = &p.strict_.typedefs[at]->type;
                    typed = true;
                    ++pos;
                } else if (marker() || (name_class(t.sym) & NameSpec) || stop != SIZE_MAX) {
                    typed |= name_class(t.sym) == NameCls_SE;
                    ++pos;
                } else {
                    return;
                }
            } else if (t.kind >= Tok::KwInt && t.kind <= Tok::KwFloat) {
                typed = true;
                ++pos;
            } else if (stop != SIZE_MAX || t.kind == Tok::KwConst || t.kind == Tok::KwVolatile || t.kind == Tok::KwRegister
                       || t.kind == Tok::KwStatic || t.kind == Tok::KwAuto) {
                ++pos;
            } else {
                return;
            }
        }
    }

    // typeof(p) of an annotated variable, function or type is annotated
    // the same way. typeof of a longer expression is not followed.
    void typeof_base(StrictRaw& r) {
        usize k = pos + 2;
        if (auto it = p.strict_.type_names.find(k); it != p.strict_.type_names.end()) return void(r.base = &it->second->type);
        while (p.toks_[k].kind == Tok::LParen) ++k;
        if (p.toks_[k].kind != Tok::Ident || p.toks_[k + 1].kind != Tok::RParen) return;
        const Entry* e = p.lookup(p.toks_[k].sym);
        const StrictDecl* d = !e ? nullptr : e->kind == EntryKind::Var ? p.strict_ann(static_cast<Var*>(e->p))
            : e->kind == EntryKind::Func ? p.strict_ann(static_cast<Func*>(e->p)) : nullptr;
        if (d) r.base = &d->type;
    }

    // Matches the steps against the type the parser made of the same tokens.
    // False when they differ, which means this walk misread the declarator.
    bool build(StrictRaw& r, Type* t, bool param, StrictType& out, StrictLevel* own, Vec<Var*>* real) {
        Type* cur = t;
        StrictType* s = &out;
        usize i = 0;
        auto decay = [&] {
            if (cur->kind != TypeKind::Ptr) return false;
            s->levels.emplace_back();
            cur = cur->base;
            return true;
        };
        if (param && !r.steps.empty() && r.steps[0].kind != '*') {
            if (!decay()) return false;
            i = r.steps[0].kind == '[';
        }
        for (; i < r.steps.size(); ++i) {
            StrictRaw::Step& st = r.steps[i];
            if (st.kind != (cur->kind == TypeKind::Ptr ? '*' : cur->kind == TypeKind::Array ? '[' : cur->kind == TypeKind::Func ? '(' : 0))
                return false;
            if (st.kind == '*') s->levels.push_back(std::move(st.level));
            if (st.kind == '(') {
                auto* fn = s->fn = arena().make<StrictFn>();
                usize n = cur->params.size();
                if (n == 0 && st.params.size() == 1) st.params.clear(); // (void)
                if (st.params.size() != n) return false;
                fn->params.resize(n);
                bool named = i == 0 && real && real->size() == n;
                for (usize k = 0; k < n; ++k) {
                    Var* v = named ? (*real)[k] : arena().make<Var>();
                    if (!named) v->name = st.params[k].name, v->ty = cur->params[k];
                    if (!v->loc.line) v->loc = st.params[k].at;
                    fn->vars.push_back(v);
                    p.strict_.param_index[v] = i32(k);
                    if (!build(st.params[k], cur->params[k], true, fn->params[k], nullptr, nullptr)) return false;
                }
                s = &fn->ret;
            }
            cur = cur->base;
        }
        if (param && r.steps.empty() && r.base_ty
            && (r.base_ty->kind == TypeKind::Array || r.base_ty->kind == TypeKind::Func) && !decay())
            return false;
        usize at = s->levels.size();
        Type* leaf;
        usize n = usize(pointer_depth(cur, &leaf));
        s->levels.resize(at + n);
        if (r.base) {
            if (r.base->levels.size() > n) return false;
            for (usize k = 0; k < r.base->levels.size(); ++k) s->levels[at + k] = r.base->levels[k];
            if (leaf && leaf->kind == TypeKind::Func) s->fn = r.base->fn;
            if (cur->kind == TypeKind::Array) s->array = r.base->array;
        }
        if (!n && r.base_ty && r.base_ty->kind == TypeKind::Char && !s->levels.empty()) s->levels.back().renamed_char = true;
        StrictLevel* base_level = n ? &s->levels[at] : nullptr;

        bool is_fn = out.levels.empty() && out.fn;
        bool is_array = !param && t->kind == TypeKind::Array;
        StrictType& entity = is_fn ? out.fn->ret : out;
        auto route = [&](u32 rec, bool spec) {
            const LexResult::StrictRec& x = p.lx_.strict_recs[rec];
            Ann a = Ann(x.kind);
            StrictLevel* to = nullptr;
            switch (ann_info(a).place) {
                case AnnPlace::Fn: to = is_fn ? own : nullptr; break;
                case AnnPlace::Obj: to = is_fn ? nullptr : own; break;
                case AnnPlace::Unsafe: to = spec && x.at == r.from ? own : nullptr; break;
                case AnnPlace::Ptr:
                case AnnPlace::Entity:
                    if (spec && ann_info(a).place == AnnPlace::Ptr) to = base_level;
                    else if (is_array && (ann_bit(a) & bounds_kinds)) to = &out.array;
                    else to = entity.levels.empty() ? nullptr : &entity.levels[0];
                    break;
                case AnnPlace::Rec:
                case AnnPlace::Value: break;
            }
            if (to) to->add(note(rec));
        };
        for (u32 rec : r.spec) route(rec, true);
        for (u32 rec : r.post) route(rec, false);
        return true;
    }
};

StrictNote* Parser::strict_note(u32 rec) {
    const LexResult::StrictRec& x = lx_.strict_recs[rec];
    auto* n = arena().make<StrictNote>();
    n->kind = Ann(x.kind), n->loc = x.loc, n->args = x.args;
    for (usize i = 0; i < x.args.size(); ++i) {
        if (i && x.args[i].space) n->text += ' ';
        n->text += spell_token(lx_, x.args[i]);
    }
    return n;
}

StrictDecl* Parser::strict_scan(usize from, usize decl, Type* t, u32 name, Vec<Var*>* params) {
    auto* d = arena().make<StrictDecl>();
    d->name = name, d->loc = toks_[decl].loc();
    StrictScan s{*this, from, *d};
    StrictRaw r;
    s.specs(r, decl);
    s.pos = decl;
    s.declarator(r);
    if (s.failed || !s.build(r, t, false, d->type, &d->own, params)) {
        bool noted = r.base && !r.base->empty();
        const auto& recs = lx_.strict_recs;
        auto it = std::ranges::lower_bound(recs, u32(from), {}, &LexResult::StrictRec::at);
        for (; it != recs.end() && it->at <= pos_; ++it) noted |= !it->used;
        if (noted) error(d->loc, "--strict cannot tell which pointer the annotations of this declaration belong to");
        strict_drop(from, pos_ + 1);
        return arena().make<StrictDecl>();
    }
    return d;
}

void Parser::strict_declarator(const DeclSpec& ds, usize decl, Type* t, u32 name, Vec<Var*>* params) {
    strict_.pending = nullptr;
    StrictDecl* d = strict_scan(ds.from, decl, t, name, params);
    if (d->empty()) return;
    if (strict_.frames.empty()) strict_resolve(*d);
    strict_.pending = d;
}

void Parser::strict_type_name(usize from, usize decl, Type* t) {
    strict_.last_type_name = nullptr;
    StrictDecl* d = strict_scan(from, decl, t, 0, nullptr);
    if (d->empty()) return;
    d->loc = toks_[from].loc();
    strict_resolve(*d);
    strict_use(*d);
    strict_.last_type_name = strict_.type_names[from] = d;
    if (!soft_depth) strict_show("type name", Types::display(t), d->loc, d);
}

void Parser::strict_use(const StrictDecl& d) {
    for (u32 rec : d.recs) lx_.strict_recs[rec].used = true;
}

// Forgets the records of tokens the parser gave up on: their error is out already.
void Parser::strict_drop(usize from, usize to) {
    auto& recs = lx_.strict_recs;
    auto it = std::ranges::lower_bound(recs, u32(from), {}, &LexResult::StrictRec::at);
    for (; it != recs.end() && it->at < to; ++it) it->used = true;
}

void Parser::strict_recover(usize from, usize to) {
    strict_drop(from, to);
    strict_.pending = nullptr;
    strict_.frames.clear();
}

void Parser::strict_unattached(LexResult::StrictRec& x) {
    if (x.used || soft_depth) return;
    x.used = true;
    const AnnInfo& i = ann_info(Ann(x.kind));
    static constexpr StringView goes[] = {
        "it goes after the '*' it describes, or after the name of a pointer",
        "it goes on a pointer parameter or on a function that returns a pointer",
        "it goes on a function, before it or after its parameter list",
        "it goes after the name of a variable or field",
        "it goes after 'struct' or 'union' where the fields are listed",
        "it goes before a function, a declaration or a statement",
        "it goes before a parenthesized expression",
    };
    strict_error(x.loc, SafeC::TrustedPromise, "'{}' does nothing here: {}", i.text, goes[usize(i.place)]);
}

void Parser::strict_end_top(usize from) {
    auto& recs = lx_.strict_recs;
    strict_.frames.clear();
    strict_.pending = nullptr;
    if (strict_take(from, Ann::Unsafe)) strict_show_unsafe("declaration", from);
    for (; strict_.flushed < recs.size() && recs[strict_.flushed].at < pos_; ++strict_.flushed)
        strict_unattached(recs[strict_.flushed]);
}

LexResult::StrictRec* Parser::strict_take(usize at, Ann a) {
    auto& recs = lx_.strict_recs;
    auto it = std::ranges::lower_bound(recs, u32(at), {}, &LexResult::StrictRec::at);
    for (; it != recs.end() && it->at == at; ++it)
        if (it->kind == u8(a)) return it->used = true, &*it;
    return nullptr;
}

// Old-style parameter declarations are moved into the parameter list, which
// leaves the positions of their annotations pointing elsewhere.
void Parser::strict_knr(usize from, usize to) {
    auto& recs = lx_.strict_recs;
    auto it = std::ranges::lower_bound(recs, u32(from), {}, &LexResult::StrictRec::at);
    for (; it != recs.end() && it->at <= to; ++it) {
        if (!it->used) strict_error(it->loc, SafeC::FunctionType, "'{}' on an old-style parameter: declare the parameter inside the parentheses",
                                    ann_info(Ann(it->kind)).text);
        it->used = true, it->kind = u8(Ann::Count);
    }
}

// Whether two struct bodies with the same tokens are annotated the same too.
bool Parser::strict_same_body(usize a, usize b) {
    auto& recs = lx_.strict_recs;
    usize end = closer(b);
    auto i = std::ranges::lower_bound(recs, u32(a), {}, &LexResult::StrictRec::at);
    auto j = std::ranges::lower_bound(recs, u32(b), {}, &LexResult::StrictRec::at), first = j;
    for (; j != recs.end() && j->at <= end; ++i, ++j)
        if (i->at - a != j->at - b || i->kind != j->kind
            || strict_note(u32(i - recs.begin()))->text != strict_note(u32(j - recs.begin()))->text)
            return false;
    if (i != recs.end() && i->at - a <= end - b) return false;
    for (; first != j; ++first) first->used = true;
    return true;
}

// ---- What the argument of an annotation names

void Parser::strict_resolve(StrictNote& n) {
    if (n.resolved || ann_info(n.kind).args != AnnArgs::Exprs) return;
    n.resolved = true;
    bool ok = !n.args.empty();
    for (usize i = 0; ok && i < n.args.size();) {
        usize e = i;
        for (int d = 0; e < n.args.size() && !(d == 0 && n.args[e].kind == Tok::Comma); ++e) d += nesting(n.args[e].kind);
        // The parser reads tokens by position, so the argument goes behind the program for as long as it is read.
        usize at = toks_.size();
        if (at + (e - i) + 2 > toks_.capacity()) fatal(n.loc, "internal: token stream capacity exceeded");
        toks_.append(n.args.begin() + isize(i), n.args.begin() + isize(e));
        Token end = toks_[at - 1];
        end.kind = Tok::Semi, end.line = n.loc.line, end.col = n.loc.col;
        toks_.push_back(end);
        end.kind = Tok::Eof;
        toks_.push_back(end);
        SavedState st = save();
        Expr* x = nullptr;
        if (!fn_) {
            fn_ = arena().make<Func>();
            fn_->ty = Types::func(void_type, {}, false);
        }
        no_odr_use_fn_ = fn_;
        pos_ = at, peek_lim_ = 0;
        ok = softly([&] { return (x = conditional()) && is(Tok::Semi); }, true) && x;
        restore(st);
        toks_.resize(at);
        if (ok) n.exprs.push_back(x);
        i = e + 1;
    }
    if (!ok && !soft_depth) {
        const int before = diag_errors();
        strict_error(n.loc, n.kind == Ann::TaggedBy ? SafeC::UnionDeclaration : SafeC::TrustedPromise, "cannot read the argument of '{}({})': it must name what is declared next to it or before it",
              ann_info(n.kind).text, n.text);
        if (n.kind == Ann::InPoolOf) strict_told_early(before);
    }
}

template <class F>
void Parser::strict_in_scope(const Vec<Pair<u32, Var*>>& names, F f) {
    Override global(force_global_, false);
    Override cls(class_body_depth_, 0);
    Override body(cond_body_depth_, ~0u);
    push_scope();
    for (auto [name, v] : names)
        if (name) declare(name, EntryKind::Var, v, 0, {});
    f();
    pop_scope();
}

void Parser::strict_resolve(StrictFn& fn, const StrictLevel* own) {
    Vec<Pair<u32, Var*>> names;
    for (Var* v : fn.vars) names.push_back({v->name, v});
    strict_in_scope(names, [&] {
        if (own)
            for (StrictNote* n : own->notes) strict_resolve(*n);
        strict_resolve(fn.ret);
        for (StrictType& t : fn.params) strict_resolve(t);
    });
}

void Parser::strict_resolve(StrictType& t) {
    for (StrictLevel& l : t.levels)
        for (StrictNote* n : l.notes) strict_resolve(*n);
    for (StrictNote* n : t.array.notes) strict_resolve(*n);
    if (t.fn) strict_resolve(*t.fn, nullptr);
}

void Parser::strict_resolve(StrictDecl& d) {
    if (d.type.fn && d.type.levels.empty()) return strict_resolve(*d.type.fn, &d.own);
    for (StrictNote* n : d.own.notes) strict_resolve(*n);
    strict_resolve(d.type);
}

// ---- A declaration seen again keeps what its earlier declarations said

static Expr* renamed(const Expr* e, const UnorderedMap<const Var*, Var*>& to) {
    if (!e) return nullptr;
    auto* c = new (ast_alloc(sizeof(Expr), alignof(Expr))) Expr(*e);
    if (e->kind == ExprKind::StmtExpr) return c;
    c->a = renamed(e->a, to), c->b = renamed(e->b, to);
    if (e->kind == ExprKind::Cond) c->c = renamed(e->c, to);
    if (Expr::has_args(e->kind) && c->list)
        for (Expr*& x : *c->list) x = renamed(x, to);
    if (e->kind == ExprKind::Var)
        if (auto it = to.find(e->var); it != to.end()) c->var = it->second;
    return c;
}

struct StrictMerge {
    UnorderedMap<const Var*, Var*> vars;

    void level(StrictLevel& to, const StrictLevel& from) {
        const u64 had = to.set;
        for (StrictNote* n : from.notes) {
            u64 bit = ann_bit(n->kind), group = bit & null_kinds ? null_kinds : bit & bounds_kinds ? bounds_kinds : bit;
            if (u64 other = had & group) {
                // Bounds that differ are an error already (strict_redeclared).
                if (!(other & bit) && group != bounds_kinds) conflict(to, *n, group);
                continue;
            }
            auto* c = arena().make<StrictNote>(*n);
            for (Expr*& e : c->exprs) e = renamed(e, vars);
            to.add(c);
        }
    }
    static void conflict(const StrictLevel& to, const StrictNote& was, u64 group) {
        for (const StrictNote* n : to.notes)
            if (ann_bit(n->kind) & group) {
                diag_note_at(was.loc, "declared '{}' here", ann_info(was.kind).text);
                strict_error(n->loc, SafeC::FunctionType, "'{}' differs from the '{}' of an earlier declaration", ann_info(n->kind).text,
                             ann_info(was.kind).text);
                return;
            }
    }
    void type(StrictType& to, const StrictType& from) {
        if (to.levels.size() < from.levels.size()) to.levels.resize(from.levels.size());
        for (usize i = 0; i < from.levels.size(); ++i) level(to.levels[i], from.levels[i]);
        level(to.array, from.array);
        if (!from.fn || from.fn == to.fn) return;
        if (!to.fn) return void(to.fn = from.fn);
        // A typedef's record may be shared, so change a copy.
        to.fn = arena().make<StrictFn>(*to.fn);
        for (usize i = 0; i < to.fn->vars.size() && i < from.fn->vars.size(); ++i) vars[from.fn->vars[i]] = to.fn->vars[i];
        if (to.fn->params.size() < from.fn->params.size()) to.fn->params.resize(from.fn->params.size());
        type(to.fn->ret, from.fn->ret);
        for (usize i = 0; i < from.fn->params.size(); ++i) type(to.fn->params[i], from.fn->params[i]);
    }
    void decl(StrictDecl& to, const StrictDecl& from) {
        type(to.type, from.type);
        StrictLevel own = from.own;
        // '__unsafe' covers the text it is written on, not the function's other declarations.
        erase_if(own.notes, [](const StrictNote* n) { return n->kind == Ann::Unsafe; });
        level(to.own, own);
    }
};

void Parser::strict_declared(EntryKind kind, void* p, i64* value, Vec<Var*>* params, SrcLoc loc) {
    StrictDecl* d = strict_.pending;
    if (kind == EntryKind::Func) {
        auto* f = static_cast<Func*>(p);
        StrictDecl*& slot = strict_.funcs[f];
        strict_.pending = nullptr;
        // A name the C library has too may be declared a second time from the same tokens.
        const Func* was = exchange(strict_.last_func, f);
        if (!d && !slot && was && was != f && was->name == f->name)
            if (auto it = strict_.funcs.find(was); it != strict_.funcs.end()) slot = it->second;
        if (!d) {
            if (!slot) return strict_.plain.try_emplace(f, loc), void(strict_.funcs.erase(f));
            d = arena().make<StrictDecl>();
            d->name = f->name, d->loc = loc;
            d->type.fn = arena().make<StrictFn>();
            for (usize i = 0; params && i < params->size(); ++i) d->type.fn->vars.push_back((*params)[i]);
        }
        strict_use(*d);
        StrictFn* fn = d->type.fn;
        for (usize i = 0; fn && i < fn->vars.size(); ++i) strict_.param_index[fn->vars[i]] = i32(i);
        strict_bounds_declared(f, *d, slot);
        strict_redeclared(f, f->ty, *d, slot, loc);
        if (slot && slot != d) StrictMerge().decl(*d, *slot);
        slot = d, fn = d->type.fn;
        for (usize i = 0; fn && i < fn->vars.size() && i < fn->params.size(); ++i) {
            if (fn->params[i].empty()) continue;
            auto* pd = arena().make<StrictDecl>();
            pd->type = fn->params[i], pd->name = fn->vars[i]->name, pd->loc = d->loc;
            strict_.vars[fn->vars[i]] = pd, strict_.new_vars.push_back(pd);
        }
        return strict_show("function", String(interner().name(f->name)), d->loc, d);
    }
    if (!d) return;
    strict_places(*d, kind == EntryKind::Type ? 't' : 'v');
    if (kind == EntryKind::Var) {
        strict_bounds_declared(nullptr, *d, nullptr);
        StrictDecl*& slot = strict_.vars[static_cast<Var*>(p)];
        strict_redeclared(p, static_cast<Var*>(p)->ty, *d, slot, d->loc);
        strict_.annotated = static_cast<Var*>(p);
        if (slot && slot != d) StrictMerge().decl(*d, *slot);
        slot = d;
        strict_.new_vars.push_back(d);
        strict_show(static_cast<Var*>(p)->global ? "global" : "local", String(interner().name(d->name)), d->loc, d);
    } else if (kind == EntryKind::Type && value) {
        // Bits below 8 are Entry's own: see c_const_typedef.
        if (strict_.typedefs.empty()) strict_.typedefs.push_back(nullptr);
        *value |= i64(strict_.typedefs.size()) << 8;
        strict_.typedefs.push_back(d);
        strict_show("typedef", String(interner().name(d->name)), d->loc, d);
    } else {
        return;
    }
    strict_use(*d);
    strict_.pending = nullptr;
}

void Parser::strict_global_declared(const Var* g, SrcLoc loc) {
    if (exchange(strict_.annotated, nullptr) != g) {
        strict_redeclared(g, g->ty, {}, strict_ann(g), loc);
        strict_.plain.try_emplace(g, loc);
    }
    strict_own_global(g, loc);
}

// ---- Structs

// Records between 'struct' and the '{' or ';', or right after the '}'.
void Parser::strict_struct_notes(Type* st, usize from, usize to) {
    auto& recs = lx_.strict_recs;
    auto it = std::ranges::lower_bound(recs, u32(from), {}, &LexResult::StrictRec::at);
    for (; it != recs.end() && it->at <= to; ++it) {
        if (it->kind == u8(Ann::Count) && !it->args.empty() && it->args[0].kind == Tok::Ident)
            if (const StringView n = interner().name(it->args[0].sym); n.contains("warn_unused_result") || n == "nodiscard") st->sd->nodiscard = true;
        if (it->kind == u8(Ann::Count) || ann_info(Ann(it->kind)).place != AnnPlace::Rec) continue;
        if (it->kind == u8(Ann::TaggedBy) && (!st->sd->is_union || (strict_.frames.empty() && (!st->sd->name || toks_[it->at - 1].kind == Tok::RBrace)))) continue;
        it->used = true;
        StrictLevel& l = strict_.structs[st->sd];
        if (l.has(Ann(it->kind))) continue;
        StrictNote* n = strict_note(u32(it - recs.begin()));
        l.add(n);
        if (n->kind == Ann::TaggedBy && strict_.frames.empty()) continue; // see strict_field
        if (n->kind == Ann::TaggedBy) strict_.frames.back().tags.push_back({st->sd, n});
        else strict_resolve(*n);
    }
}

void Parser::strict_field(StructDef* sd, u32 name, Type* t) {
    StrictDecl* d = exchange(strict_.pending, nullptr);
    if (strict_.frames.empty() || !name) return;
    auto* v = arena().make<Var>();
    v->name = name, v->ty = t;
    strict_.field_of[v] = {sd, name};
    strict_.frames.back().names.push_back({name, v});
    // A tagged union declared by itself has its tag in each struct that has such a member.
    if (const StrictLevel* l = t->sd && t->sd->is_union ? strict_ann(t->sd) : nullptr)
        if (const StrictNote* n = l->get(Ann::TaggedBy)) {
            auto& tags = strict_.frames.back().tags;
            if (std::ranges::none_of(tags, [&](const auto& x) { return x.first == t->sd; })) {
                auto* own = arena().make<StrictNote>();
                own->args = n->args, own->text = n->text, own->loc = toks_[pos_ ? pos_ - 1 : 0].loc(), own->kind = n->kind;
                tags.push_back({t->sd, own});
            }
        }
    strict_member(sd, name, t, d);
    if (!d) return;
    strict_use(*d);
    strict_.fields[sd][name] = d;
    strict_.frames.back().decls.push_back(d);
    strict_show("field", String(interner().name(sd->name)) + "." + String(interner().name(name)), d->loc, d);
}

// Code that sets a pointer and its count looks for the count next to the pointer.
void Parser::strict_count_beside(const StructDef* sd, const StrictDecl& d) {
    const auto far = [&](auto&& self, const Expr* e) -> bool {
        if (!e) return false;
        if (e->kind == ExprKind::Var)
            if (const StructDef* in = strict_field_of(e->var).first; in && in != sd) return true;
        return self(self, e->a) || self(self, e->b) || self(self, e->third());
    };
    if (d.type.levels.empty()) return;
    for (Ann a : {Ann::CountedBy, Ann::CountedByOrNull, Ann::SizedBy, Ann::SizedByOrNull})
        if (const StrictNote* n = d.type.levels[0].get(a); n && !n->exprs.empty() && far(far, n->exprs[0]))
            return strict_error(n->loc, SafeC::LengthUnknown,
                                "the count of '{}' is in an unnamed struct or union; declare both in the same one", interner().name(d.name));
}

// The fields of an unnamed member are fields of the struct around it, so what
// they refer to may be declared further down in that one.
void Parser::strict_struct_end(Type* st, bool anon) {
    if (strict_.frames.empty()) return;
    StrictTables::Frame f = std::move(strict_.frames.back());
    strict_.frames.pop_back();
    if (anon && !strict_.frames.empty() && is(Tok::Semi)) {
        StrictTables::Frame& up = strict_.frames.back();
        up.decls.insert(up.decls.end(), f.decls.begin(), f.decls.end());
        up.names.insert(up.names.end(), f.names.begin(), f.names.end());
        up.tags.insert(up.tags.end(), f.tags.begin(), f.tags.end());
    } else {
        strict_in_scope(f.names, [&] {
            for (StrictDecl* d : f.decls) strict_resolve(*d);
            if (strict_rules && st->sd)
                for (const auto& [name, d] : strict_.fields[st->sd]) strict_count_beside(st->sd, *d);
            for (auto& [sd, n] : f.tags) strict_resolve(*n);
            strict_tags(f);
        });
    }
}

void Parser::strict_show_struct(Type* st) {
    if (!strict_dump) return;
    StructDef* sd = st->sd;
    String name(interner().name(sd->name));
    SrcLoc loc = sd->def_pos ? toks_[sd->def_pos].loc() : SrcLoc{};
    if (const StrictLevel* l = strict_ann(sd); l && !l->empty())
        strict_show(sd->is_union ? "union" : "struct", name, loc, nullptr, l);
    for (const Field& f : sd->fields)
        if (f.anon_of)
            if (const StrictDecl* d = strict_ann(sd, f))
                strict_show("field", name + "." + String(interner().name(f.name)) + " from an unnamed member", loc, d);
}

// ---- Expressions and statements

Expr* Parser::strict_value(Expr* e, usize at, SrcLoc loc) {
    auto& recs = lx_.strict_recs;
    auto it = std::ranges::lower_bound(recs, u32(at), {}, &LexResult::StrictRec::at);
    for (; it != recs.end() && it->at == at; ++it) {
        if (it->kind == u8(Ann::Count) || ann_info(Ann(it->kind)).place != AnnPlace::Value) continue;
        it->used = true;
        StrictNote* n = strict_note(u32(it - recs.begin()));
        strict_resolve(*n);
        if (n->kind == Ann::Take)
            for (usize i = at, k; i < at + 32 && i + 1 < toks_.size(); ++i)
                if (toks_[i].kind == Tok::Amp && toks_[i + 1].kind == Tok::LParen) {
                    auto open = [&](usize q) { while (toks_[q].kind == Tok::LParen) ++q; return q; };
                    k = open(i + 1);
                    n->by_address = toks_[k].kind == Tok::Star && toks_[open(k + 1)].kind == Tok::Amp;
                    break;
                }
        e = strict_own_node(e, loc);
        strict_.forges[e] = n;
        strict_forged(e, *n, at);
        if (!soft_depth) strict_show("value", String(ann_info(n->kind).text), n->loc, nullptr, nullptr, n->text);
    }
    return e;
}

// A cast that changes nothing is dropped, and its operand must not pass for the cast.
Expr* Parser::strict_own_node(Expr* e, SrcLoc loc) {
    if (!e->ty->is_ptr() || (e->kind == ExprKind::Cast && !strict_.casts.contains(e) && !strict_.forges.contains(e))) return e;
    Expr* c = mk(ExprKind::Cast, e->ty, loc);
    c->a = e, c->spelled = true;
    return c;
}

Expr* Parser::strict_cast(const StrictDecl* d, Expr* e, SrcLoc loc) {
    if (!d) return e;
    e = strict_own_node(e, loc);
    strict_.casts[e] = d;
    return e;
}

Stmt* Parser::strict_unsafe_statement() {
    usize from = pos_;
    bool block = is(Tok::LBrace), decl = !block && starts_decl();
    ++strict_.unsafe_depth;
    Stmt* s = statement_scoped();
    --strict_.unsafe_depth;
    strict_.unsafe_stmts.insert(s);
    strict_show_unsafe(block ? "block" : decl ? "declaration" : "statement", from);
    return s;
}

struct Parser::StrictWalk {
    const UnorderedSet<const Stmt*>& marked;
    UnorderedSet<const void*> seen[2]; // by whether __unsafe covers the path there
    int derefs[2] = {};

    void stmt(const Stmt* s, bool in) {
        if (!s) return;
        in = in || marked.contains(s);
        if (!seen[in].insert(s).second) return;
        expr(s->expr, in);
        stmt(s->init, in), stmt(s->body, in), stmt(s->else_stmt(), in);
        expr(s->step_expr(), in);
        for (const Stmt* x : s->list()) stmt(x, in);
    }
    void expr(const Expr* e, bool in) {
        if (!e || !seen[in].insert(e).second) return;
        derefs[in] += e->kind == ExprKind::Deref;
        expr(e->a, in), expr(e->b, in), expr(e->third(), in);
        for (const Expr* x : e->args()) expr(x, in);
        stmt(e->body_stmt(), in);
    }
};

void Parser::strict_index_unsafe(Func* f, Stmt* body) {
    strict_.unsafe_nodes.clear();
    if (!strict_.on) return;
    StrictWalk w{strict_.unsafe_stmts, {}};
    w.stmt(body, strict_unsafe(f));
    // Lowering may use one node twice. Used once outside __unsafe, it is checked.
    for (const void* n : w.seen[1])
        if (!w.seen[0].contains(n)) strict_.unsafe_nodes.insert(n);
    if (strict_dump && !w.seen[1].empty())
        strict_show("body", String(interner().name(f->name)), f->def_loc, nullptr, nullptr,
                    std::to_string(w.derefs[1]) + " reads or writes through a pointer inside __unsafe, "
                        + std::to_string(w.derefs[0]) + " outside");
}

// ---- Queries

const StrictDecl* Parser::strict_ann(const Var* v) const {
    auto it = strict_.vars.find(v);
    return it == strict_.vars.end() ? nullptr : it->second;
}
const StrictDecl* Parser::strict_ann(const Func* f) const {
    auto it = strict_.funcs.find(f);
    return it == strict_.funcs.end() ? nullptr : it->second;
}
const StrictDecl* Parser::strict_ann(const StructDef* sd, const Field& f) const {
    // The fields of an unnamed member are copied into the struct around it.
    auto it = strict_.fields.find(f.anon_of ? f.anon_of : sd);
    if (it == strict_.fields.end()) return nullptr;
    auto x = it->second.find(f.name);
    return x == it->second.end() ? nullptr : x->second;
}
const StrictLevel* Parser::strict_ann(const StructDef* sd) const {
    auto it = strict_.structs.find(sd);
    return it == strict_.structs.end() ? nullptr : &it->second;
}
const StrictType* Parser::strict_return(const Func* f) const {
    const StrictDecl* d = strict_ann(f);
    return d && d->type.fn ? &d->type.fn->ret : nullptr;
}
const StrictType* Parser::strict_param(const Func* f, usize i) const {
    const StrictDecl* d = strict_ann(f);
    return d && d->type.fn && i < d->type.fn->params.size() ? &d->type.fn->params[i] : nullptr;
}
bool Parser::strict_flag(const Func* f, Ann a) const {
    const StrictDecl* d = strict_ann(f);
    return d && d->own.has(a);
}
const StrictDecl* Parser::strict_cast_ann(const Expr* e) const {
    auto it = strict_.casts.find(e);
    return it == strict_.casts.end() ? nullptr : it->second;
}
const StrictNote* Parser::strict_forge(const Expr* e) const {
    auto it = strict_.forges.find(e);
    return it == strict_.forges.end() ? nullptr : it->second;
}
int Parser::strict_param_index(const Var* v) const {
    auto it = strict_.param_index.find(v);
    return it == strict_.param_index.end() ? -1 : it->second;
}
Pair<const StructDef*, u32> Parser::strict_field_of(const Var* v) const {
    auto it = strict_.field_of.find(v);
    return it == strict_.field_of.end() ? Pair<const StructDef*, u32>{nullptr, 0} : it->second;
}

// ---- --strict-dump

static u32 file_line(u32 line) {
    const char* file = nullptr;
    u32 at = line;
    return diag_line_file(line, &file, &at) ? at : line;
}

void Parser::strict_show(const char* kind, String name, SrcLoc loc, const StrictDecl* d, const StrictLevel* l, String text) {
    if (!strict_dump || (d && d->empty())) return;
    strict_.shown.push_back({kind, std::move(name), loc, d, l, std::move(text)});
}
void Parser::strict_show_unsafe(const char* what, usize from) {
    if (!strict_dump || soft_depth || pos_ <= from) return;
    u32 a = file_line(toks_[from].line), b = file_line(toks_[pos_ - 1].line);
    strict_show("unsafe", what, toks_[from].loc(), nullptr, nullptr,
                a == b ? "on this line" : "to line " + std::to_string(b));
}

String Parser::strict_text(const StrictLevel& l) const {
    String out;
    for (const StrictNote* n : l.notes) {
        out += out.empty() ? "" : " ";
        out += ann_info(n->kind).text;
        if (n->args.empty()) continue;
        out += "(" + n->text + ")";
        String refs;
        auto name = [&](auto& self, const Expr* e) -> void {
            if (!e) return;
            if (e->kind == ExprKind::Var) {
                const Var* v = e->var;
                String s = strict_param_index(v) >= 0 ? "param " + std::to_string(strict_param_index(v))
                    : strict_field_of(v).first ? "field " + String(interner().name(strict_field_of(v).second))
                    : (v->global ? "global " : "local ") + String(interner().name(v->name));
                if (!refs.contains(s)) refs += (refs.empty() ? "" : ", ") + s;
            }
            if (e->kind == ExprKind::Int && n->exprs.size() == 1 && n->exprs[0] == e) refs += std::to_string(e->ival);
            self(self, e->a), self(self, e->b), self(self, e->third());
            for (const Expr* x : e->args()) self(self, x);
        };
        for (const Expr* e : n->exprs) name(name, e);
        if (ann_info(n->kind).args == AnnArgs::Exprs) out += refs.empty() ? " -> constant" : " -> " + refs;
    }
    return out;
}
String Parser::strict_text(const StrictType& t) const {
    String out;
    auto part = [&](const String& s) { out += (out.empty() ? "" : "; ") + s; };
    for (usize i = 0; i < t.levels.size(); ++i)
        if (!t.levels[i].empty()) part("[" + std::to_string(i) + "] " + strict_text(t.levels[i]));
    if (!t.array.empty()) part("[array] " + strict_text(t.array));
    if (t.fn) {
        if (!t.fn->ret.empty()) part("returns {" + strict_text(t.fn->ret) + "}");
        for (usize i = 0; i < t.fn->params.size(); ++i)
            if (!t.fn->params[i].empty()) {
                u32 name = i < t.fn->vars.size() ? t.fn->vars[i]->name : 0;
                part("param " + std::to_string(i) + (name ? " " + String(interner().name(name)) : String()) + " {"
                     + strict_text(t.fn->params[i]) + "}");
            }
    }
    return out;
}
void Parser::strict_print() const {
    String out;
    for (const StrictTables::Shown& s : strict_.shown) {
        out += std::to_string(file_line(s.loc.line)) + ": " + s.kind + " " + s.name + ":";
        if (s.decl && !s.decl->own.empty()) out += " " + strict_text(s.decl->own) + (s.decl->type.empty() ? "" : ";");
        if (s.decl && !s.decl->type.empty()) out += " " + strict_text(s.decl->type);
        if (s.level) out += " " + strict_text(*s.level);
        if (!s.text.empty()) out += " " + s.text;
        out += "\n";
    }
    std::fwrite(out.data(), 1, out.size(), stdout);
}

}
