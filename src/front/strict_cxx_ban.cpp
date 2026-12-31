// MIT License, see LICENSE
// --strict on C++ input: what is refused by how it is written, and the reading
// of attributes and annotations into the tables of strict_cxx_facts.h. Both
// work on the tokens, so a template is covered once, instantiated or not.

#include "front/strict_ann.h"
#include "front/strict_cxx_facts.h"

namespace Ftl {

thread_local CxxUnit cxx_unit;

static bool cxx_one_of(StringView s, InitList<StringView> l) { return std::ranges::contains(l, s); }

// Whether a token can end an operand, so that '&', '*' or '^' after it is binary.
static bool cxx_ends_operand(const Token& t) {
    switch (t.kind) {
        case Tok::Ident: return !cxx_one_of(interner().name(t.sym), {"co_return", "co_yield", "co_await", "throw", "and", "or", "not"});
        case Tok::IntLit: case Tok::FloatLit: case Tok::CharLit: case Tok::StrLit: case Tok::RParen: case Tok::RBrack: case Tok::RBrace:
        case Tok::Gt: case Tok::PlusPlus: case Tok::MinusMinus: return true;
        default: return t.kind >= Tok::KwInt && t.kind != Tok::KwReturn && t.kind != Tok::KwCase && t.kind != Tok::KwElse
            && t.kind != Tok::KwDo && t.kind < Tok::EmbedLit;
    }
}

struct CxxTokens {
    LexResult& lx;
    const Vec<Token>& t;
    usize from;
    UnorderedMap<usize, u32> fn_of_name; // name token -> index into cxx_unit.fns

    bool is(usize i, StringView s) const { return i < t.size() && t[i].kind == Tok::Ident && interner().name(t[i].sym) == s; }
    Tok kind(usize i) const { return i < t.size() ? t[i].kind : Tok::Eof; }
    bool class_key(usize i) const { return kind(i) == Tok::KwStruct || kind(i) == Tok::KwClass || is(i, "union"); }

    usize close(usize open) const {
        usize k = open;
        for (int d = 0; k < t.size(); ++k)
            if ((d += nesting(t[k].kind)) == 0) break;
        return min(k, t.size() - 1);
    }
    usize open(usize close) const {
        usize k = close;
        for (int d = 0; k > from; --k)
            if ((d += nesting(t[k].kind)) == 0) break;
        return k;
    }
    // Past the '<...>' that starts at i, or i when it is not one.
    usize past_angles(usize i) const {
        if (kind(i) != Tok::Lt) return i;
        for (int d = 0, n = 0; i < t.size(); ++i, ++n) {
            if (opens(t[i].kind)) {
                i = close(i);
                continue;
            }
            if (t[i].kind == Tok::Semi || t[i].kind == Tok::LBrace) return i;
            if ((d += angle_nesting(t[i].kind)) <= 0) return i + 1;
        }
        return i;
    }

    struct Name {
        usize at = 0;
        char what = 0; // 'c' class, 'f' function, 'v' variable, 0 not found
    };
    // The name the declaration starting at i declares.
    Name declared(usize i) const {
        usize last = 0;
        for (; i < t.size(); ++i) {
            if (is(i, "template")  || kind(i) == Tok::KwTemplate) {
                i = past_angles(i + 1) - 1;
                continue;
            }
            if (cxx_one_of(t[i].kind == Tok::Ident ? interner().name(t[i].sym) : "", {"alignas", "decltype", "explicit", "requires"})
                && kind(i + 1) == Tok::LParen) {
                i = close(i + 1);
                continue;
            }
            if (class_key(i) || t[i].kind == Tok::KwEnum) {
                usize k = i + 1;
                while (is(k, "alignas") || class_key(k)) k = is(k, "alignas") ? close(k + 1) + 1 : k + 1;
                usize n = k;
                while (kind(n) == Tok::Ident && kind(n + 1) == Tok::ColonColon) n += 2;
                usize after = past_angles(n + 1);
                while (kind(after) == Tok::ColonColon && kind(after + 1) == Tok::Ident) n = after + 1, after = past_angles(n + 1);
                if (Tok a = kind(is(after, "final") ? after + 1 : after); kind(n) == Tok::Ident && (a == Tok::LBrace || a == Tok::Colon || a == Tok::Semi))
                    return {n, 'c'};
                last = n, i = max(after, i + 1) - 1;
                continue;
            }
            if (t[i].kind == Tok::Ident && t[i].sym == S_operator) return {i, 'f'};
            if (t[i].kind == Tok::Ident) {
                if (kind(i + 1) == Tok::LParen) return {i, 'f'};
                last = i;
                if (usize a = past_angles(i + 1); a != i + 1) {
                    if (kind(a) == Tok::LParen) return {i, 'f'};
                    i = a - 1;
                }
                continue;
            }
            if (Tok k = t[i].kind; k == Tok::Semi || k == Tok::Assign || k == Tok::LBrace || k == Tok::RBrace || k == Tok::Comma
                || k == Tok::RParen || k == Tok::Colon || k == Tok::LParen)
                break;
        }
        return {last, last ? 'v' : '\0'};
    }

    usize params_open(usize name) const {
        usize p = name + 1;
        if (t[name].kind == Tok::Ident && t[name].sym == S_operator) {
            if (kind(p) == Tok::LParen && kind(p + 1) == Tok::RParen) p += 2;
            while (p < t.size() && t[p].kind != Tok::LParen) ++p;
        }
        return past_angles(p);
    }
    // The top-level pieces of a parameter list.
    template <class F>
    void each_param(usize open, usize close, F f) const {
        usize b = open + 1;
        int i = 0;
        for (usize k = b; k <= close; ++k) {
            if (k < close && t[k].kind == Tok::Lt && k && t[k - 1].kind == Tok::Ident) {
                usize a = past_angles(k);
                k = (a <= close && a > k ? a : k + 1) - 1;
                continue;
            }
            if (k < close && opens(t[k].kind)) {
                k = this->close(k);
                continue;
            }
            if (k == close || t[k].kind == Tok::Comma) {
                if (k > b) f(i++, b, k);
                b = k + 1;
            }
        }
    }
    CxxFnFacts& fn(usize name) {
        auto [it, made] = fn_of_name.try_emplace(name, u32(cxx_unit.fns.size()));
        if (!made) return cxx_unit.fns[it->second];
        CxxFnFacts& f = cxx_unit.fns.emplace_back();
        cxx_unit.fn_at[CxxUnit::key(t[name].loc())] = it->second;
        // A function whose result is a reference is placed at the '&'.
        usize amp = name;
        while (amp > from + 2 && t[amp - 1].kind == Tok::ColonColon && t[amp - 2].kind == Tok::Ident) amp -= 2;
        while (amp > from + 1 && (t[amp - 1].kind == Tok::Amp || t[amp - 1].kind == Tok::AmpAmp || t[amp - 1].kind == Tok::Star))
            cxx_unit.fn_at[CxxUnit::key(t[--amp].loc())] = it->second;
        usize o = params_open(name);
        if (kind(o) != Tok::LParen) return f;
        usize c = close(o);
        each_param(o, c, [&](int, usize b, usize e) {
            u32 n = 0;
            SrcLoc at = t[b].loc();
            for (usize k = b; k < e && t[k].kind != Tok::Assign; ++k)
                if (t[k].kind == Tok::Ident && k > b) n = t[k].sym, at = t[k].loc();
            f.params.push_back(n);
            f.param_locs.push_back(at);
        });
        // A member function's place is the token its declarator stops at.
        for (usize k = c + 1; k < t.size() && k < c + 24; ++k) {
            cxx_unit.fn_at.try_emplace(CxxUnit::key(t[k].loc()), it->second);
            if (Tok q = t[k].kind; q == Tok::LBrace || q == Tok::Semi || q == Tok::Assign || q == Tok::Colon) break;
        }
        return f;
    }
    // The function whose parameter list i is in and which parameter, or -1.
    int param_at(usize i, usize* name) const {
        int commas = 0, angles = 0;
        for (usize k = i; k > from;) {
            --k;
            if (closes(t[k].kind)) {
                k = open(k);
                continue;
            }
            if (t[k].kind == Tok::Gt) ++angles;
            if (t[k].kind == Tok::Lt && angles) --angles;
            if (t[k].kind == Tok::Comma && !angles) ++commas;
            if (t[k].kind == Tok::Semi || t[k].kind == Tok::LBrace || t[k].kind == Tok::LBrack) return -1;
            if (t[k].kind != Tok::LParen) continue;
            usize n = k - 1;
            // 'template <> void f<int>(int *p)'
            if (t[n].kind == Tok::Gt) {
                for (int d = 0; n > from && (d -= angle_nesting(t[n].kind)) > 0;) --n;
                --n;
            }
            if (n > from && t[n].kind == Tok::RParen && n > 2 && t[n - 2].kind == Tok::Ident && t[n - 2].sym == S_operator) n -= 2;
            else
                for (usize b = 1; b < 3 && n > from; ++b)
                    if (t[n - b].kind == Tok::Ident && t[n - b].sym == S_operator) n -= b;
            if (t[n].kind != Tok::Ident && t[n].kind != Tok::RBrack) return -1;
            *name = n;
            return commas;
        }
        return -1;
    }

    // ---- What one attribute says

    static StringView attr_name(const LexResult::StrictRec& r) {
        if (r.args.empty() || r.args[0].kind != Tok::Ident) return "";
        StringView n = interner().name(r.args[0].sym);
        return n.size() > 4 && n.starts_with("__") && n.ends_with("__") ? n.substr(2, n.size() - 4) : n;
    }
    static u32 word(const Token& x) { return x.kind == Tok::Ident ? x.sym : x.kind == Tok::KwReturn ? interner().intern("return") : 0; }

    void attach(const LexResult::StrictRec& r, const String& cls, bool code) {
        const usize at = r.at;
        const Ann a = Ann(r.kind);
        const StringView n = a == Ann::Count ? attr_name(r) : StringView();
        const bool marks = a == Ann::Count || a == Ann::Unsafe;
        if (a == Ann::Pre) {
            usize b = at;
            while (b > from && !(t[b - 1].kind == Tok::Semi || t[b - 1].kind == Tok::RBrace || t[b - 1].kind == Tok::LBrace)) --b;
            Name d = declared(b);
            if (d.what != 'f') return;
            fn(d.at).pre = true;
            if (kind(b) != Tok::KwExtern && !diag_line_in_system_header(t[b].line)) cxx_error(r.loc, 231, "nothing proves a '_Pre' for C++: check the condition in the body, or take a type that cannot break it");
            return;
        }
        // On a class: between its key and its name.
        if (marks && at > from && (class_key(at - 1) || (a == Ann::Unsafe && class_key(at)))) {
            Name c = declared(class_key(at) ? at : at - 1);
            if (!c.at) return;
            CxxClassFacts& f = cxx_unit.classes[(cls.empty() ? cls : cls + "::") + String(interner().name(t[c.at].sym))];
            if (a == Ann::Unsafe) f.unsafe = true;
            if (n == "Owner") f.owner = true;
            if (n == "Pointer") f.view = true;
            if (n == "trusted_interface") f.trusted = true;
            if (n == "lifetime_params")
                for (usize k = 1; k < r.args.size(); ++k)
                    if (u32 w = word(r.args[k])) f.lifetimes.push_back(w);
            return;
        }
        usize name = 0;
        if (int p = param_at(at, &name); p >= 0) {
            if (code && t[name].kind != Tok::RBrack && a == Ann::Count) return;
            CxxFnFacts& f = fn(name);
            if (a == Ann::Nullable) f.nullable_params |= u64{2} << min(p, 62);
            if (n == "lifetimebound") f.bound |= u64{2} << min(p, 62);
            if (n == "noescape") f.noescape |= u64{1} << min(p, 63);
            if (n == "lifetime_capture_by_this") f.stores.push_back({p, u32(S_this)});
            if (n == "lifetime_capture_by")
                for (usize k = 1; k < r.args.size(); ++k)
                    if (u32 w = word(r.args[k])) f.stores.push_back({p, w});
            return;
        }
        if (n == "lifetimebound") {
            usize k = at;
            while (k > from && t[k - 1].kind != Tok::RParen && t[k - 1].kind != Tok::Semi && t[k - 1].kind != Tok::RBrace) --k;
            if (k <= from || t[k - 1].kind != Tok::RParen) return;
            usize o = open(k - 1);
            for (usize b = 1; b < 4 && o > from + b; ++b)
                if (t[o - b].kind == Tok::Ident && (b == 1 || t[o - b].sym == S_operator)) return void(fn(o - b).bound |= 1);
            return;
        }
        Name d = declared(at);
        // 'std::string_view v [[clang::lifetime(a)]];'
        if (!d.at && n == "lifetime" && at > from && t[at - 1].kind == Tok::Ident) d = {at - 1, 'v'};
        if (!d.at) return;
        if (a == Ann::Nullable || a == Ann::Nonnull) {
            if (d.what == 'f' && !code) (a == Ann::Nullable ? fn(d.at).nullable : fn(d.at).nonnull) = true;
            else if (a == Ann::Nullable && !cls.empty() && !code) cxx_unit.classes[cls].nullable_fields.insert(t[d.at].sym);
            else if (a == Ann::Nullable) cxx_unit.nullable_vars.insert(CxxUnit::key(t[d.at].loc()));
            return;
        }
        if (a == Ann::Unsafe && !cls.empty() && !code && d.what == 'v') cxx_unit.classes[cls].unsafe_fields.insert(t[d.at].sym);
        if (n == "lifetime" && r.args.size() > 2) {
            if (!cls.empty() && d.what == 'v') cxx_unit.classes[cls].field_lifetime[t[d.at].sym] = word(r.args[2]);
            return;
        }
        if (a == Ann::BoundsProven && (d.what != 'f' || code)) return cxx_error(r.loc, 0, "'__bounds_proven' goes before a function's return type");
        if (d.what != 'f' || code) return;
        if (a == Ann::BoundsProven) fn(d.at).proven = true;
        if (a == Ann::BoundsUnproven || a == Ann::NoBoundsChecks) fn(d.at).unproven = true;
        if (!marks) return;
        CxxFnFacts& f = fn(d.at);
        if (a == Ann::Unsafe) f.unsafe = true;
        if (n == "unsafe_buffer_usage") f.buffer = true;
        if (n == "trusted_interface") f.trusted = true;
        // [[clang::suppress("safe-cxx")]] is what __unsafe means, in a header that has no macro for it.
        if (n == "suppress" && r.args.size() > 2 && r.args[2].kind == Tok::StrLit && lx.strings[usize(r.args[2].ival)] == "safe-cxx") f.unsafe = true;
        if (n == "reinitializes") f.reinit = true;
        if (n == "safe_cxx_effect" && r.args.size() > 2) {
            StringView e = interner().name(word(r.args[2]));
            f.effect = e == "reads" ? CxxEffect::Reads : e == "invalidates" ? CxxEffect::Invalidates : CxxEffect::Keeps;
        }
        if (n == "lifetimes")
            for (usize k = 2; k + 2 < r.args.size(); ++k)
                if (r.args[k + 1].kind == Tok::Assign) f.binds.push_back({word(r.args[k]), word(r.args[k + 2])});
    }

    // ---- Scopes

    struct Scope {
        char kind; // 'n' namespace, 'c' class, 'x' anything else
        String path;
    };
    bool customizable(StringView n) const {
        return cxx_one_of(n, {"hash", "formatter", "tuple_size", "tuple_element", "common_type", "basic_common_reference",
                              "is_error_code_enum", "is_error_condition_enum"});
    }
    Scope scope(usize stmt, usize brace, const Scope& in) const {
        String at = in.path.empty() ? String() : in.path + "::";
        if (kind(stmt) == Tok::KwNamespace || (is(stmt, "inline") && kind(stmt + 1) == Tok::KwNamespace)
            || (kind(stmt) == Tok::KwInline && kind(stmt + 1) == Tok::KwNamespace)) {
            const bool inl = kind(stmt) != Tok::KwNamespace;
            String p = in.path;
            for (usize k = stmt; k < brace; ++k)
                if (t[k].kind == Tok::Ident && !is(k, "inline") && !(inl && is(k, "__1"))) p += (p.empty() ? "" : "::") + String(interner().name(t[k].sym));
            return {'n', cxx_plain_name(p)};
        }
        if (kind(stmt) == Tok::KwExtern && kind(stmt + 1) == Tok::StrLit && brace == stmt + 2) return {'n', in.path};
        if (Name d = declared(stmt); d.what == 'c' && d.at < brace) return {'c', at + String(interner().name(t[d.at].sym))};
        return {'x', in.path};
    }
    bool posing(const Scope& s) const {
        if (s.kind != 'n' || s.path.empty()) return false;
        if (s.path == "std" || s.path.starts_with("std::")) return true;
        for (StringView r = s.path; !r.empty();) {
            usize e = r.find("::");
            if (cxx_reserved(r.substr(0, e))) return true;
            r = e == StringView::npos ? StringView() : r.substr(e + 2);
        }
        return false;
    }

    void facts() {
        Vec<Scope> in{{'n', {}}};
        usize stmt = from, r = 0;
        while (r < lx.strict_recs.size() && lx.strict_recs[r].at < from) ++r;
        int parens = 0;
        for (usize i = from; i < t.size(); ++i) {
            for (; r < lx.strict_recs.size() && lx.strict_recs[r].at == i; ++r) {
                bool code = in.back().kind == 'x';
                if (lx.strict_recs[r].kind == u8(Ann::Unsafe)) {
                    usize e = i;
                    while (e + 1 < t.size() && t[e].kind != Tok::Semi && t[e].kind != Tok::LBrace) e = opens(t[e].kind) ? close(e) + 1 : e + 1;
                    if (t[e].kind == Tok::LBrace) e = close(e);
                    // An __unsafe class's functions are checked one by one.
                    if (!class_key(i) && !(i > from && class_key(i - 1))) cxx_unit.unsafe.push_back({CxxUnit::key(t[i].loc()), CxxUnit::key(t[e].loc())});
                }
                attach(lx.strict_recs[r], in.back().kind == 'n' || in.back().kind == 'c' ? in.back().path : String(), code);
            }
            const Tok k = t[i].kind;
            if (i == stmt && k != Tok::KwNamespace && !is(i, "inline") && k != Tok::RBrace && k != Tok::Semi && posing(in.back())
                && !diag_line_in_system_header(t[i].line) && !(k == Tok::KwExtern && kind(i + 1) == Tok::StrLit))
                if (Name d = declared(i); d.at && !customizable(interner().name(t[d.at].sym)))
                    cxx_error(t[d.at].loc(), 40, in.back().path.starts_with("std") ? "a declaration in namespace std would be trusted as the library's own: "
                                                                            "declare it in a namespace of your own"
                                                                          : "names starting with __ or _ and a capital are the library's, and calls into "
                                                                            "them are trusted: give the namespace another name");
            if (i == stmt && k == Tok::KwTemplate && !diag_line_in_system_header(t[i].line))
                if (Name d = declared(i); d.what == 'c' && d.at > 2 && t[d.at - 1].kind == Tok::ColonColon && kind(d.at + 1) == Tok::Lt) {
                    usize b = d.at;
                    while (b > 1 && t[b - 1].kind == Tok::ColonColon && t[b - 2].kind == Tok::Ident) b -= 2;
                    if (cxx_plain_name(String(interner().name(t[b].sym))) == "std" && !customizable(interner().name(t[d.at].sym)))
                        cxx_error(t[d.at].loc(), 42, "a specialization of a library class would be trusted as the library's own: write a class of your own");
                }
            if (k == Tok::LParen || k == Tok::LBrack) ++parens;
            if ((k == Tok::RParen || k == Tok::RBrack) && parens) --parens;
            if (k == Tok::LBrace) {
                in.push_back(scope(stmt, i, in.back()));
                if (const String& c = in.back().path; in.back().kind == 'c' && c.ends_with("::promise_type")) cxx_unit.coroutine_types.insert(c.substr(0, c.size() - 14));
                if (const String& c = in.back().path; in.back().kind == 'c' && c.starts_with("std::") && diag_line_in_system_header(t[i].line)) cxx_unit.own_std.insert(c.substr(5));
                stmt = i + 1;
            } else if (k == Tok::RBrace) {
                if (in.size() > 1) in.pop_back();
                stmt = i + 1;
            } else if (k == Tok::Semi && !parens) stmt = i + 1;
            else if (k == Tok::Colon && in.back().kind == 'c' && i > stmt && (is(i - 1, "public") || is(i - 1, "private") || is(i - 1, "protected")))
                stmt = i + 1;
        }
    }

    // ---- Constructs refused wherever they stand

    static CxxSays word_banned(StringView n) {
        static constexpr struct { StringView name; CxxSays says; } table[] = {
            {"__builtin_assume", {225, "'assume' can make the compiler leave out a check: remove it, or keep it in code annotated __unsafe"}},
            {"goto", {220, "'goto' is not checked: use a loop with break or continue, or return"}},
            {"_Generic", {220, "'_Generic' is not checked: use overloads or 'if constexpr'"}},
            {"__builtin_choose_expr", {220, "'__builtin_choose_expr' is not checked: use 'if constexpr'"}},
            {"typeid", {220, "'typeid' is not checked: use a virtual function"}},
            {"__builtin_offsetof", {220, "'offsetof' is not checked: name the member"}},
            {"offsetof", {220, "'offsetof' is not checked: name the member"}},
            {"__array_rank", {220, "this trait is not checked: use std::rank"}},
            {"__array_extent", {220, "this trait is not checked: use std::extent"}},
            {"__is_lvalue_expr", {220, "this trait is not checked: remove it"}},
            {"__is_rvalue_expr", {220, "this trait is not checked: remove it"}},
            {"__builtin_LINE", {220, "a source location builtin is not checked: use std::source_location"}},
            {"__builtin_COLUMN", {220, "a source location builtin is not checked: use std::source_location"}},
            {"__builtin_FILE", {220, "a source location builtin is not checked: use std::source_location"}},
            {"__builtin_FUNCTION", {220, "a source location builtin is not checked: use std::source_location"}},
            {"__builtin_shufflevector", {220, "vector builtins are not checked: use std::array"}},
            {"__builtin_convertvector", {220, "vector builtins are not checked: use std::array"}},
            {"__builtin_va_arg", {68, "nothing checks the type or number of arguments 'va_arg' reads: use a parameter pack or std::format"}},
            {"va_arg", {68, "nothing checks the type or number of arguments 'va_arg' reads: use a parameter pack or std::format"}},
            {"reinterpret_cast", {50, "'reinterpret_cast' reads memory as a type it does not hold: use std::bit_cast on values"}},
            {"const_cast", {51, "'const_cast' lets code write an object others hold as const: pass a non-const reference instead"}},
            {"new", {48, "a pointer from 'new' could be freed twice or used after it is freed: use std::make_unique, or a container"}},
            {"delete", {49, "'delete' could free an object twice or while it is in use: keep it in a std::unique_ptr"}},
            {"union", {186, "nothing records which member of a union is live: use std::variant"}},
        };
        for (auto& [name, says] : table)
            if (n == name) return says;
        if (n.starts_with("__atomic_") || n.starts_with("__c11_atomic_") || n.starts_with("__sync_"))
            return {220, "atomic builtins are not checked: use std::atomic"};
        if (n.starts_with("__builtin_") && !cxx_lib_function_listed(n.substr(10)) && n != "__builtin_trap" && n != "__builtin_unreachable" && n != "__builtin_expect" && n != "__builtin_is_constant_evaluated")
            return {28, "this compiler builtin is not on the list of functions known to be safe: use the library's function"};
        return {};
    }

    // True when the '{' at i holds statements, not an initializer list.
    bool has_statement(usize i) const {
        for (usize k = i + 1, e = close(i); k < e; ++k) {
            if (t[k].kind == Tok::Semi) return true;
            if (opens(t[k].kind)) k = close(k);
        }
        return false;
    }

    // Whether the class around i is a [[gsl::Owner]], whose __unsafe methods answer for its storage.
    bool owned_storage(usize i) const {
        while (i > from && t[i].kind != Tok::LBrace) {
            --i;
            for (int depth = t[i].kind == Tok::RBrace || t[i].kind == Tok::RParen; depth && i > from;) {
                --i;
                depth += t[i].kind == Tok::RBrace || t[i].kind == Tok::RParen;
                depth -= t[i].kind == Tok::LBrace || t[i].kind == Tok::LParen;
            }
        }
        while (i > from && t[i].kind != Tok::Semi && t[i].kind != Tok::RBrace && t[i].kind != Tok::KwClass && t[i].kind != Tok::KwStruct) --i;
        while (t[i].kind != Tok::Ident && t[i].kind != Tok::LBrace && t[i].kind != Tok::Eof) ++i;
        return owner_class(i);
    }
    bool owner_class(usize i) const {
        const String name(t[i].kind == Tok::Ident ? interner().name(t[i].sym) : StringView());
        return !name.empty() && std::ranges::any_of(cxx_unit.classes, [&](auto& c) { return c.second.owner && (c.first == name || c.first.ends_with("::" + name)); });
    }
    void bans() {
        auto covered = [&](usize i) { return strict_covered(lx, from, i); };
        u32 line = 0;
        bool system = false;
        UnorderedMap<u32, CxxSays> words;
        for (usize i = from; i < t.size(); ++i) {
            if (t[i].line != line) line = t[i].line, system = diag_line_in_system_header(line);
            if (system) continue;
            auto refuse = [&](usize at, int code, const char* text) {
                if (!covered(at)) cxx_error(t[at].loc(), code, text);
            };
            const Tok k = t[i].kind, p = i > from ? t[i - 1].kind : Tok::Semi, n = kind(i + 1);
            const bool starts = i == from || !cxx_ends_operand(t[i - 1]);
            // These run nothing.
            if (n == Tok::LParen && (k == Tok::KwSizeof || k == Tok::KwNoexcept || is(i, "decltype") || is(i, "alignof"))) {
                usize e = close(i + 1);
                bool body = false;
                for (usize j = i + 2; j < e; ++j) body |= t[j].kind == Tok::LBrace;
                if (!body) i = e;
                continue;
            }
            if (k == Tok::Ident && t[i].sym == S_requires) {
                usize b = n == Tok::LParen ? close(i + 1) + 1 : i + 1;
                if (kind(b) == Tok::LBrace) i = close(b);
                continue;
            }
            if (k == Tok::Ident) {
                auto [it, made] = words.try_emplace(t[i].sym);
                if (made) it->second = word_banned(interner().name(t[i].sym));
                if (const CxxSays banned = it->second; banned.text) {
                    const bool op = i > from && t[i - 1].kind == Tok::Ident && t[i - 1].sym == S_operator;
                    if (op) refuse(i, 167, "an allocation function of our own is trusted for memory it may not have: remove it");
                    else if (p != Tok::Dot && p != Tok::Arrow && p != Tok::ColonColon
                             && !(t[i].sym == S_delete && p == Tok::Assign) && !(t[i].sym == S_union && (n == Tok::Semi || (n == Tok::LBrace && owned_storage(i)))))
                        refuse(i, banned.code, banned.text);
                }
                // A label.
                if (n == Tok::Colon && (p == Tok::Semi || p == Tok::LBrace || p == Tok::RBrace || p == Tok::Colon)
                    && !cxx_one_of(interner().name(t[i].sym), {"public", "private", "protected", "default"}))
                    refuse(i, 220, "a label is not checked: use a loop with break or continue, or return");
                if (t[i].sym == S_mutable && p != Tok::RParen)
                    refuse(i, 188, "code that shares the object as const could see a 'mutable' field change: make the method non-const, or use std::atomic");
                if (t[i].sym == S_catch && n == Tok::LParen) {
                    usize e = close(i + 1);
                    bool cst = false, ref = false;
                    for (usize j = i + 2; j < e; ++j) cst |= t[j].kind == Tok::KwConst, ref |= t[j].kind == Tok::Amp;
                    if (ref && !cst) refuse(i + 2, 65, "the exception may still be held elsewhere: catch it by const reference");
                }
                if (n == Tok::LParen && is(i, "getenv")) environment(i, refuse);
                if (is(i, "cin") && p == Tok::ColonColon && i > from + 2 && is(i - 2, "std") && !console(i, n)) refuse(i, 45, "every thread shares this stream's settings unlocked: only read a number with >>, or a line with std::getline");
                if (cxx_plain_name(String(interner().name(t[i].sym))) == "std" && n == Tok::ColonColon && p != Tok::ColonColon) library_name(i, refuse);
            }
            if (k == Tok::LParen && n == Tok::LBrace && (starts || p == Tok::RParen) && has_statement(i + 1))
                refuse(i, 220, "a statement expression is not checked: use a lambda called in place");
            if (k == Tok::Question && n == Tok::Colon) refuse(i, 220, "'?:' without a middle operand is not checked: write 'a ? a : b'");
            if (k == Tok::Caret && starts && (n == Tok::LBrace || n == Tok::LParen)) refuse(i, 220, "a block is not checked: use a lambda");
            if (k == Tok::Caret && n == Tok::Caret) refuse(i, 220, "reflection is not checked: remove it"), ++i;
            if (k == Tok::AmpAmp && n == Tok::Ident && (starts && p != Tok::LParen && p != Tok::Comma && (p < Tok::KwInt || p == Tok::KwReturn)))
                refuse(i, 220, "the address of a label is not checked: use a switch");
            if (k == Tok::Ellipsis && n == Tok::LBrack && p == Tok::Ident && kind(i + 2) != Tok::LBrack)
                refuse(i, 220, "indexing a pack is not checked: use std::get on a tuple");
            if (k == Tok::RParen && n == Tok::LBrace) {
                usize o = this->open(i);
                if (const Tok b = o > from ? t[o - 1].kind : Tok::Semi; b == Tok::KwReturn || b == Tok::Assign)
                    if (kind(o + 1) != Tok::RParen && kind(o + 1) != Tok::LBrace) refuse(o, 220, "a compound literal is not checked: use a braced temporary, T{...}");
            }
            if (k == Tok::Dot && n == Tok::Ident && kind(i + 2) == Tok::Dot && (p == Tok::Comma || p == Tok::LBrace))
                refuse(i, 220, "a designator into a member that is already set replaces part of it: initialize each member once");
            if (k == Tok::KwGoto) refuse(i, 220, word_banned("goto").text);
            // The loop's own iterators have no name for the flow walk to report.
            if (k == Tok::KwFor && n == Tok::LParen) {
                const usize end = close(i + 1);
                bool range = false;
                for (usize j = i + 2; j < end; ++j) {
                    if (kind(j) == Tok::Question || kind(j) == Tok::Semi) range = false;
                    range |= kind(j) == Tok::Colon;
                    if (opens(kind(j))) j = close(j);
                }
                usize to = end;
                do {
                    ++to;
                    while (to < t.size() && kind(to) != Tok::Semi && kind(to) != Tok::LBrace && kind(to) != Tok::Eof) to = opens(kind(to)) ? close(to) + 1 : to + 1;
                    if (kind(to) == Tok::LBrace) to = close(to);
                } while (kind(to + 1) == Tok::KwElse);
                for (usize j = end; range && j < to; ++j)
                    if (is(j, "co_await")) {
                        refuse(i, 224, "the coroutine may go on in another thread, and this loop's iterators would go with it: loop over an index");
                        break;
                    }
            }
            // A declaration has a type before the name.
            if (k == Tok::Ident && t[i].sym == S_operator) {
                const bool called = p == Tok::Semi || p == Tok::LBrace || p == Tok::RBrace || p == Tok::LParen || p == Tok::Comma || p == Tok::Assign || p == Tok::KwReturn;
                if (n == Tok::LBrack && called) refuse(i, 150, "an operator of a base class called by name is not checked: hold the object as a member and write object[i]");
                if (n == Tok::StrLit && kind(i + 2 + (kind(i + 2) == Tok::Ident)) == Tok::LParen && (called || p == Tok::ColonColon)) refuse(i, 28, "called by name, this operator can be told a length its text does not have: write the literal with its suffix");
            }
            if (k == Tok::ColonColon && n == Tok::Star) refuse(i, 177, "nothing follows a pointer to a member: call the member by name, or use a lambda");
            if (k == Tok::KwTemplate) own_fields(i, refuse);
            if (k == Tok::KwTemplate && n == Tok::Lt && kind(i + 2) == Tok::Gt)
                for (usize j = i + 3; kind(j) != Tok::LBrace && kind(j) != Tok::Semi && kind(j) != Tok::Eof; ++j)
                    if (kind(j) == Tok::Ident && kind(past_angles(j + 1)) == Tok::ColonColon && owner_class(j)) {
                        refuse(j, 204, "written for one type outside the class, this could change what the class's __unsafe methods rely on: write it in the class for every type");
                        break;
                    }
            // 'template <class T> box<T>::box(box&&) = default;'
            if (k == Tok::Assign && n == Tok::KwDefault && p == Tok::RParen)
                if (usize c = open(i - 1); c > 3 && t[c - 2].kind == Tok::ColonColon) {
                    if (c -= 3; t[c].kind == Tok::Gt) while (c && t[c--].kind != Tok::Lt) {}
                    if (owner_class(c)) refuse(i, 193, "'= default' copies the raw storage, and both destructors would free it: write it as __unsafe code, or '= delete' it");
                }
            if ((k == Tok::Dot || k == Tok::Arrow) && n == Tok::Tilde) refuse(i, 119, "the object is destroyed again where it ends: use a block, or std::optional and reset()");
            if (k == Tok::KwTemplate && n == Tok::KwFor) refuse(i, 220, "an expansion statement is not checked: use a loop or a fold");
        }
    }

    bool console(usize i, Tok n) {
        const Tok p = t[i - 3].kind;
        if (n == Tok::Shr) return true;
        if (n == Tok::Dot) return cxx_one_of(interner().name(t[i + 2].sym), {"eof", "good", "fail", "bad"});
        return p == Tok::Bang || p == Tok::AmpAmp || p == Tok::PipePipe || p == Tok::RParen || (p == Tok::LParen && (t[i - 4].kind == Tok::KwIf || t[i - 4].kind == Tok::KwWhile || is(i - 4, "getline")));
    }
    // 'T t;' in a class template that nothing may ever name with a type.
    template <class R>
    void own_fields(usize i, R refuse) {
        if (kind(i + 1) != Tok::Lt) return;
        UnorderedSet<u32> types;
        usize k = i + 2;
        for (int depth = 1; depth && k < t.size(); ++k) {
            if (t[k].kind == Tok::Lt) ++depth;
            else if (t[k].kind == Tok::Gt) --depth;
            else if (t[k].kind == Tok::Shr) depth = max(depth - 2, 0);
            else if (depth == 1 && t[k].kind == Tok::Ident && (t[k - 1].kind == Tok::KwClass || is(k - 1, "typename"))) types.insert(t[k].sym);
        }
        if (kind(k) != Tok::KwStruct && kind(k) != Tok::KwClass) return;
        while (kind(k) != Tok::LBrace && kind(k) != Tok::Semi && kind(k) != Tok::Eof) ++k;
        if (kind(k) != Tok::LBrace) return;
        const usize end = close(k);
        // How many constructors there are, and how many of them give the field a value.
        const u32 own = [&] { usize b = k; while (b > i && t[b].kind != Tok::KwStruct && t[b].kind != Tok::KwClass) --b; while (b < k && t[b].kind != Tok::Ident) ++b; return t[b].sym; }();
        const auto count = [&](u32 name, auto... before) {
            int c = 0;
            for (usize j = k + 1; j < end; ++j) c += t[j].kind == Tok::Ident && t[j].sym == name && (kind(j + 1) == Tok::LParen || kind(j + 1) == Tok::LBrace) && ((t[j - 1].kind == before) || ...);
            return c;
        };
        const int constructors = count(own, Tok::LBrace, Tok::Semi, Tok::RBrace, Tok::Colon, Tok::Ident);
        const auto given = [&, at = k](u32 name) { return constructors && count(name, Tok::Colon, Tok::Comma) >= constructors && at; };
        for (++k; k < end; ++k) {
            if (t[k].kind == Tok::LBrace || t[k].kind == Tok::LParen) k = close(k);
            else if (t[k].kind == Tok::Ident && types.contains(t[k].sym) && kind(k + 1) == Tok::Ident && (kind(k + 2) == Tok::Semi || kind(k + 2) == Tok::Comma)
                     && (t[k - 1].kind == Tok::Semi || t[k - 1].kind == Tok::LBrace || t[k - 1].kind == Tok::RBrace || t[k - 1].kind == Tok::Colon))
                if (!given(t[k + 1].sym)) refuse(k + 1, 16, "this field has no value until something sets it when T is a number: give it one, as in 'T t{};'");
        }
    }
    // The text can go when anything calls setenv, and there may be none: 'if (const char *h = std::getenv("HOME"))' alone keeps it to where it is known to be there.
    template <class R>
    void environment(usize i, R refuse) {
        usize b = i, e = close(i + 1);
        if (b >= from + 1 && t[b - 1].kind == Tok::ColonColon) --b, b -= b > from && is(b - 1, "std");
        bool ok = b >= from + 6 && t[b - 1].kind == Tok::Assign && t[b - 2].kind == Tok::Ident && t[b - 3].kind == Tok::Star && kind(e + 1) == Tok::RParen;
        const u32 var = ok ? t[b - 2].sym : 0;
        usize o = b - 4;
        while (ok && o > from && (t[o].kind == Tok::KwConst || t[o].kind == Tok::KwChar || t[o].kind == Tok::KwAuto)) --o;
        ok = ok && t[o].kind == Tok::LParen && t[o - 1].kind == Tok::KwIf;
        // Not in the other branch.
        if (ok) {
            usize then = e + 2;
            if (kind(then) == Tok::LBrace) then = close(then);
            else while (kind(then) != Tok::Semi && kind(then) != Tok::Eof) ++then;
            if (kind(then + 1) == Tok::KwElse) {
                usize last = then + 2;
                if (kind(last) == Tok::LBrace) last = close(last);
                else while (kind(last) != Tok::Semi && kind(last) != Tok::Eof) ++last;
                for (usize k = then + 2; k < last; ++k) ok &= !(t[k].kind == Tok::Ident && t[k].sym == var);
            }
        }
        if (!ok) refuse(i, 154, "the variable may not be there, and a later setenv can free its text: name it in a condition, 'if (const char *v = std::getenv(...))', and use it only there");
    }
    // std::ranges::f(...) is an object whose operator() runs, so the call itself names nothing.
    template <class R>
    void library_name(usize i, R refuse) {
        usize k = i + 2;
        bool ranges = false;
        while (kind(k) == Tok::Ident && kind(k + 1) == Tok::ColonColon) ranges |= is(k, "ranges"), k += 2;
        if (kind(k) != Tok::Ident) return;
        StringView n = interner().name(t[k].sym);
        if (ranges && kind(k + 1) == Tok::LParen && !cxx_lib_function_listed(n) && !cxx_one_of(n, {"advance", "distance", "next", "prev"}))
            refuse(i, 28, "this library algorithm is not on the list of ones known to be safe: use a loop, or a listed algorithm");
        // An awaited suspend_always hands nothing to anyone.
        if (const bool awaited = i > from && is(i - 1, "co_await"); k == i + 2 && !awaited && n != "byte"
            && ((cxx_unit.own_std.contains(String(n)) && !cxx_lib_class(n) && !cxx_lib_type_listed(n) && !cxx_lib_function_listed(n) && !customizable(n)) || cxx_one_of(n, {"coroutine_handle", "suspend_always", "suspend_never", "noop_coroutine", "move_only_function", "copyable_function"})))
            refuse(i, 28, "this library class is not on the list of ones known to be safe: use a listed class, or one of your own");
        if (is(i + 2, "execution") && cxx_one_of(n, {"seq", "par", "par_unseq", "unseq"}))
            refuse(i, 120, "a parallel algorithm runs the callable on several threads at once: leave out the execution policy");
    }
};

static bool cxx_sign(Tok k) {
    return k == Tok::Plus || k == Tok::Minus || k == Tok::PlusEq || k == Tok::MinusEq || k == Tok::PlusPlus || k == Tok::MinusMinus;
}

// What an API notes file says of a library's classes and functions, in the part of YAML that such files use: a key to a
// line, nested by indentation, lists whose items start with '-', and '{Name: f, SafeCXXEffect: reads}'. A key or value that
// has no meaning here is an error: whoever wrote it relies on it.
struct CxxNotes {
    const String& path;
    SrcLoc at; // in the header the notes are for: the file itself has no place in the unit
    struct Node {
        String key, value; // the key of an item of a list is '-'
        usize line;
        Vec<Node> in;
    };

    void read() {
        FILE* f = std::fopen(path.c_str(), "rb");
        if (!f) return;
        String text;
        char buf[4096];
        for (usize n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) text.append(buf, n);
        std::fclose(f);
        const Node top = parse(text);
        for (const Node& n : top.in)
            if (n.key != "Name") section(n, {});
        if (!wrong.empty()) cxx_error(at, 0, wrong);
    }
    String wrong; // all in one error, as one place gets only one
    void refuse(const Node& n, const String& what) { wrong += (wrong.empty() ? "" : "; ") + path + ":" + std::to_string(n.line) + ": " + what; }

    // ---- The text

    static StringView trim(StringView s) {
        while (!s.empty() && (s.front() == ' ' || s.front() == '\r')) s.remove_prefix(1);
        while (!s.empty() && (s.back() == ' ' || s.back() == '\r')) s.remove_suffix(1);
        return s;
    }
    static String unquoted(StringView s) {
        s = trim(s);
        return String(s.size() > 1 && (s[0] == '\'' || s[0] == '"') && s.back() == s[0] ? s.substr(1, s.size() - 2) : s);
    }
    // Adds 'key: value' to n, and gives back what it added.
    Node* pair(Node& n, StringView s, usize line) {
        const usize colon = s.find(": ") != StringView::npos ? s.find(": ") : s.ends_with(':') ? s.size() - 1 : StringView::npos;
        if (colon == StringView::npos) return refuse({{}, {}, line, {}}, "'" + String(s) + "' is not 'key: value'"), nullptr;
        n.in.push_back({unquoted(s.substr(0, colon)), unquoted(s.substr(colon + 1)), line, {}});
        return &n.in.back();
    }
    Node parse(StringView text) {
        Node top{};
        struct Open { usize indent; Node* node; };
        Vec<Open> open{{0, &top}};
        usize line = 0;
        while (!text.empty()) {
            const usize end = min(text.find('\n'), text.size());
            StringView s = text.substr(0, end);
            text.remove_prefix(min(end + 1, text.size()));
            ++line;
            for (usize k = 0; k < s.size(); ++k)
                if (s[k] == '#' && (!k || s[k - 1] == ' ')) s = s.substr(0, k);
            usize at_col = 0;
            while (at_col < s.size() && s[at_col] == ' ') ++at_col;
            s = trim(s);
            if (s.empty() || s == "---" || s == "...") continue;
            bool item = true;
            while (item) {
                item = s.starts_with("- ");
                // A list may stand as far in as the key it belongs to.
                while (open.size() > 1 && (open.back().indent > at_col || (open.back().indent == at_col && !(item && open.back().node->key != "-")))) open.pop_back();
                Node& in = *open.back().node;
                if (item) {
                    in.in.push_back({"-", {}, line, {}});
                    open.push_back({at_col, &in.in.back()});
                    const usize skip = s.find_first_not_of(' ', 1);
                    at_col += skip, s.remove_prefix(skip);
                } else if (s.starts_with("{") && s.ends_with("}")) {
                    s = s.substr(1, s.size() - 2);
                    while (!s.empty()) {
                        const usize comma = min(s.find(','), s.size());
                        pair(in, trim(s.substr(0, comma)), line);
                        s.remove_prefix(min(comma + 1, s.size()));
                    }
                } else if (Node* n = pair(in, s, line)) open.push_back({at_col, n});
            }
        }
        return top;
    }

    // ---- What it says

    void section(const Node& s, const String& scope) {
        const StringView k = s.key;
        if (k == "Namespaces" || k == "Tags" || k == "Methods" || k == "Functions")
            for (const Node& x : s.in) named(x, k, scope);
        else refuse(s, "'" + s.key + "' has no meaning for --strict here: say what it says in the header, or leave it out");
    }
    static const String* value(const Node& item, StringView key) {
        for (const Node& x : item.in)
            if (x.key == key) return &x.value;
        return nullptr;
    }
    void named(const Node& item, StringView kind, const String& scope) {
        const String* name = value(item, "Name");
        if (!name || name->empty()) return refuse(item, "this entry has no 'Name'");
        const String full = scope.empty() ? *name : scope + "::" + *name;
        // The table in strict_cxx_lib.cpp says what the standard library does.
        if (full == "std") return;
        if (kind == "Tags") cxx_unit.classes[full].noted = true;
        for (const Node& x : item.in) {
            if (x.key == "Name") continue;
            if (kind == "Tags" ? of_class(x, cxx_unit.classes[full]) : kind != "Namespaces" && of_function(x, cxx_unit.noted[full])) continue;
            if (x.key == "Parameters" && kind != "Namespaces" && kind != "Tags")
                for (const Node& p : x.in) parameter(p, cxx_unit.noted[full]);
            else section(x, full);
        }
    }
    bool of_class(const Node& x, CxxClassFacts& k) {
        if (x.key == "SafeCXXKind") one_of(x, {{"owner", &k.owner}, {"view", &k.view}});
        else if (x.key == "TrustedInterface") one_of(x, {{"true", &k.trusted}, {"false", nullptr}});
        // One that shares its object can move when that is shareable, which is not worked out here.
        else if (x.key == "ThreadAccess") one_of(x, {{"shareable", &k.shareable}, {"one_thread", &k.one_thread}, {"shared_owner", &k.one_thread}, {"movable", nullptr}});
        else return false;
        return true;
    }
    bool of_function(const Node& x, CxxFnFacts& f) {
        if (x.key == "SafeCXXEffect") {
            f.effect = x.value == "reads" ? CxxEffect::Reads : x.value == "keeps-elements" ? CxxEffect::Keeps : CxxEffect::Invalidates;
            one_of(x, {{"reads", nullptr}, {"keeps-elements", nullptr}, {"invalidates", nullptr}});
        } else if (x.key == "TrustedInterface") one_of(x, {{"true", &f.trusted}, {"false", nullptr}});
        else if (x.key == "UnsafeBufferUsage") one_of(x, {{"true", &f.buffer}, {"false", nullptr}});
        else if (x.key == "NullabilityOfRet") one_of(x, {{"O", &f.nullable}, {"Optional", &f.nullable}, {"N", &f.nonnull}, {"Nonnull", &f.nonnull}});
        else return false;
        return true;
    }
    void parameter(const Node& p, CxxFnFacts& f) {
        const String* position = value(p, "Position");
        const int i = !position ? -2 : *position == "-1" ? -1 : !position->empty() && position->find_first_not_of("0123456789") == String::npos ? std::atoi(position->c_str()) : -2;
        if (i < -1) return refuse(p, "this parameter has no 'Position': 0 is the first, and -1 the object");
        const u64 bit = u64{1} << min(i + 1, 63);
        for (const Node& x : p.in) {
            bool yes = false;
            if (x.key == "Position") continue;
            if (x.key == "Lifetimebound") {
                one_of(x, {{"true", &yes}, {"false", nullptr}});
                if (yes) f.bound |= bit;
            } else if (x.key == "Nullability" && i >= 0) {
                one_of(x, {{"O", &yes}, {"Optional", &yes}, {"N", nullptr}, {"Nonnull", nullptr}});
                if (yes) f.nullable_params |= bit;
            } else section(x, {});
        }
    }
    void one_of(const Node& x, InitList<Pair<StringView, bool*>> values) {
        for (auto& [v, set] : values)
            if (x.value == v) {
                if (set) *set = true;
                return;
            }
        refuse(x, "'" + x.value + "' is no value that --strict follows for '" + x.key + "'");
    }
};

void strict_cxx_facts(LexResult& lx, usize from) {
    cxx_unit = {};
    for (usize i = from; i < lx.tokens.size(); ++i) {
        const u64 k = CxxUnit::key(lx.tokens[i].loc());
        cxx_unit.sites.insert(k);
        if (lx.tokens[i].kind == Tok::Ident) cxx_unit.names[k] = lx.tokens[i].sym;
        // '-1' stands where the library's own arithmetic can seem to.
        if (cxx_sign(lx.tokens[i].kind) && (i == from || cxx_ends_operand(lx.tokens[i - 1]))) cxx_unit.signs.insert(k);
    }
    if (strict_apinotes) {
        UnorderedSet<String> dirs;
        const char* last = nullptr;
        for (usize i = from; i < lx.tokens.size(); ++i) {
            const char* f;
            u32 l;
            map_line(lx.tokens[i].line, &f, &l, false);
            if (f == last) continue;
            last = f;
            const String dir = String(f).substr(0, String(f).rfind('/') + 1);
            // Notes on code that is checked itself say nothing: its body does.
            if (const String path = dir + "APINotes.apinotes"; diag_line_in_system_header(lx.tokens[i].line) && dirs.insert(dir).second) CxxNotes{path, lx.tokens[i].loc()}.read();
        }
    }
    CxxTokens{lx, lx.tokens, from, {}}.facts();
}

void strict_cxx_tokens(LexResult& lx, usize from) { CxxTokens{lx, lx.tokens, from, {}}.bans(); }

}
