// MIT License, see LICENSE
// --strict: constructs with no safe use (inline assembly, casts that read memory as
// another type, unions that mix pointers). They are errors wherever they appear
// outside __unsafe.
//
// Much of this is gone by the time there is an AST: attributes and asm labels
// are taken out of the tokens, and a cast between two pointers may leave no
// node behind. Those rules run while the program is parsed, so whether code is
// inside __unsafe is read off the tokens there (covered_by_unsafe).

#include "front/parser_impl.h"
#include "front/strict_own.h"
#include "front/strict_cxx_facts.h"

namespace Ftl {

bool strict_check_only = false;

static bool one_of(StringView s, InitList<StringView> l) { return std::ranges::contains(l, s); }

// ---- Where a token stands

static bool closes_type(const Vec<Token>& t, usize from, usize close, usize* open) {
    usize k = close;
    for (int d = 0; k > from; --k) {
        if (t[k].kind == Tok::RBrace) ++d;
        if (t[k].kind == Tok::LBrace && --d == 0) break;
    }
    *open = k;
    for (usize j = k, n = 0; j-- > from && n < 4; ++n) {
        if (t[j].kind == Tok::KwStruct || t[j].kind == Tok::KwEnum || (t[j].kind == Tok::Ident && t[j].sym == S_union)) return true;
        if (t[j].kind != Tok::Ident) return false;
    }
    return false;
}

// The first token of the declaration or statement that tokens before `at` belong to.
static usize decl_start(const Vec<Token>& t, usize from, usize at) {
    usize k = at;
    for (int d = 0; k > from; --k) {
        Tok p = t[k - 1].kind;
        if (p == Tok::RParen || p == Tok::RBrack) ++d;
        else if (p == Tok::LParen || p == Tok::LBrack) {
            if (d-- == 0) break;
        } else if (d == 0 && (p == Tok::Semi || p == Tok::LBrace)) break;
        else if (d == 0 && p == Tok::RBrace) {
            usize open;
            if (!closes_type(t, from, k - 1, &open)) break;
            k = open + 1;
        }
    }
    return k;
}

static bool unsafe_at(const Vec<LexResult::StrictRec>& recs, usize at) {
    auto it = std::ranges::lower_bound(recs, u32(at), {}, &LexResult::StrictRec::at);
    for (; it != recs.end() && it->at == at; ++it)
        if (it->kind == u8(Ann::Unsafe)) return true;
    return false;
}

// Whether the code that ends just before tokens[at] is inside __unsafe: walks
// back over the statement it is in, then over each statement around that one.
// inside: tokens[at - 1] belongs to that code, so a '}' there does not end the statement before it.
// An 'else' leads back to its 'if': what stands between them is the other branch, whose __unsafe says nothing of this one.
// For tokens that are still being read; covered_by_unsafe is the same for a whole file.
static bool covered_so_far(const Vec<Token>& t, const Vec<LexResult::StrictRec>& recs, usize from, usize at, bool inside) {
    const auto first_unsafe = std::ranges::find_if(recs, [](const LexResult::StrictRec& r) { return Ann(r.kind) == Ann::Unsafe; });
    if (first_unsafe == recs.end()) return false;
    const usize lowest = max(from, usize(first_unsafe->at));
    bool here = true; // still in the statement (or an enclosing one), not in one before it
    usize k = at;
    if (inside && k > from && t[k - 1].kind == Tok::Semi) --k;
    auto open_of = [&](usize close) {
        usize k = close;
        for (int d = 0; k > from; --k) {
            if (closes(t[k].kind)) ++d;
            if (opens(t[k].kind) && --d == 0) break;
        }
        return k;
    };
    bool first = inside;
    int elses = 0; // those passed whose 'if' is still ahead
    while (k > lowest) {
        --k;
        Tok kd = t[k].kind;
        if (here && kd == Tok::KwElse) ++elses;
        if (here && kd == Tok::KwIf && elses) --elses;
        if (closes(kd)) {
            // 'else' continues the statement the block before it belongs to.
            if (kd == Tok::RBrace && !first && t[k + 1].kind != Tok::KwElse) {
                usize open;
                if (!closes_type(t, from, k, &open)) here = false;
            }
            k = open_of(k);
        } else if (opens(kd)) {
            here = true, elses = 0;
        } else if (kd == Tok::Semi && t[k + 1].kind != Tok::KwElse) {
            here = false;
        }
        first = false;
        if (here && !elses && unsafe_at(recs, k)) return true;
    }
    return false;
}

// The last token of the statement or declaration that starts at tokens[at], or at - 1 if there is none.
static usize unsafe_end(const Vec<Token>& t, usize at) {
    int ifs = 0; // those of the statement that may still get an 'else'
    for (usize i = at; i < t.size(); ++i) {
        const Tok k = t[i].kind;
        if (closes(k) || k == Tok::Eof) return i - 1;
        ifs += (k == Tok::KwIf) - (k == Tok::KwElse);
        const auto goes_on = [&] { return ifs && i + 1 < t.size() && t[i + 1].kind == Tok::KwElse; };
        if (k == Tok::Semi) {
            if (i == at) return at - 1;
            if (!goes_on()) return i;
        }
        if (!opens(k)) continue;
        const usize open = i;
        for (int d = 0; i < t.size() && (d += nesting(t[i].kind)) > 0;) ++i;
        if (i >= t.size()) return t.size() - 1;
        usize of;
        if (k != Tok::LBrace || goes_on() || closes_type(t, open > 4 ? open - 4 : 0, i, &of)) continue;
        return i + 1 < t.size() && t[i + 1].kind == Tok::Semi ? i + 1 : i;
    }
    return t.size() - 1;
}

// Whether tokens[at - 1] is code inside __unsafe. Asked for every cast and call of a file, so where each __unsafe ends is
// found once. Of two, one is inside the other or after it: the furthest end so far says whether any reaches this far.
static bool covered_by_unsafe(const Vec<Token>& t, const LexResult& lx, usize from, usize at) {
    Vec<LexResult::UnsafeCode>& code = lx.unsafe_code;
    for (; lx.strict_seen < lx.strict_recs.size(); ++lx.strict_seen) {
        const LexResult::StrictRec& r = lx.strict_recs[lx.strict_seen];
        if (Ann(r.kind) != Ann::Unsafe || r.at < from) continue;
        code.push_back({r.at, max(u32(unsafe_end(t, r.at)), code.empty() ? 0 : code.back().end)});
    }
    const auto after = std::ranges::lower_bound(code, u32(at), {}, &LexResult::UnsafeCode::at);
    return after != code.begin() && at <= usize{(after - 1)->end} + 1;
}

bool strict_covered(const LexResult& lx, usize from, usize at) {
    return covered_so_far(lx.tokens, lx.strict_recs, from, at, false) || unsafe_at(lx.strict_recs, at);
}

// Whether the parser's current code is checked: written by the user, not in a
// system header, not tried speculatively, and not inside __unsafe.
bool Parser::strict_refuses(SrcLoc loc) const {
    return (strict_rules || strict_cxx) && !soft_depth && !in_runtime() && (!strict_cxx || (cxx_unit.sites.contains(CxxUnit::key(loc)) && !strict_cxx_library())) && !diag_line_in_system_header(loc.line)
        && !covered_by_unsafe(toks_, lx_, user_start_, pos_);
}

// ---- Attributes, asm labels, macros

static StringView plain(StringView n) {
    return n.size() > 4 && n.starts_with("__") && n.ends_with("__") ? n.substr(2, n.size() - 4) : n;
}

// Attributes Safe C checks itself, or that promise nothing about memory. Any other one is refused, and __unsafe allows it.
static constexpr StringView c_rule[] = {
    "annotate", "annotate_type", "unused", "maybe_unused", "used", "retain", "deprecated", "unavailable", "availability", "format", "nonnull",
    "noreturn", "_Noreturn", "analyzer_noreturn", "pure", "const", "nodiscard", "warn_unused_result", "malloc", "alloc_size", "ownership_returns",
    "ownership_takes", "ownership_holds", "lifetimebound", "noescape", "capability", "lockable", "scoped_lockable", "guarded_by", "pt_guarded_by",
    "acquire_capability", "acquire_shared_capability", "exclusive_lock_function", "shared_lock_function", "release_capability",
    "release_shared_capability", "release_generic_capability", "unlock_function", "try_acquire_capability", "try_acquire_shared_capability",
    "exclusive_trylock_function", "shared_trylock_function", "requires_capability", "requires_shared_capability", "exclusive_locks_required",
    "shared_locks_required", "locks_excluded", "acquired_before", "acquired_after", "cleanup", "aligned", "packed", "visibility", "always_inline",
    "noinline", "cold", "hot", "gnu_inline", "flatten", "minsize", "leaf", "nothrow", "nodebug", "enum_extensibility", "flag_enum", "overloadable",
    "suppress", "fallthrough", "vector_size", "ext_vector_type", "mode", "counted_by", "counted_by_or_null", "sized_by", "sized_by_or_null",
    "cdecl", "error", "warning", "nonstring", "optimize", "no_instrument_function", "no_profile_instrument_function", "patchable_function_entry", "callback",
    // GCC's own, which Clang ignores: hints for warnings or for where code goes.
    "noipa", "noclone", "no_icf", "noplt", "no_reorder", "externally_visible", "access", "fd_arg", "fd_arg_read", "fd_arg_write",
    "null_terminated_string_arg", "designated_init", "warn_if_not_aligned", "expected_throw", "unsequenced", "reproducible",
};

// The declaration an attribute stands in may say __unsafe after it.
// Attributes Safe C++ checks itself, or that promise nothing about memory. It refuses any other one, and __unsafe allows it.
static constexpr StringView cxx_rule[] = {
    "Owner", "Pointer", "lifetime", "lifetimes", "lifetime_params", "lifetimebound", "lifetime_capture_by", "lifetime_capture_by_this",
    "reinitializes", "unsafe_buffer_usage", "trusted_interface", "safe_cxx_effect", "thread_access", "noreturn", "_Noreturn",
    "no_unique_address", "require_constant_initialization", "constinit", "annotate", "annotate_type", "unused", "maybe_unused", "used", "retain", "deprecated",
    "unavailable", "availability", "format", "analyzer_noreturn", "nodiscard", "warn_unused_result", "alloc_size", "ownership_returns",
    "ownership_takes", "ownership_holds", "noescape", "capability", "lockable", "scoped_lockable", "guarded_by", "pt_guarded_by",
    "acquire_capability", "acquire_shared_capability", "release_capability", "release_shared_capability", "release_generic_capability",
    "try_acquire_capability", "try_acquire_shared_capability", "requires_capability", "requires_shared_capability",
    "exclusive_locks_required", "shared_locks_required", "exclusive_lock_function", "shared_lock_function", "unlock_function",
    "exclusive_trylock_function", "shared_trylock_function", "locks_excluded", "acquired_before", "acquired_after", "cleanup", "aligned", "packed", "visibility",
    "always_inline", "noinline", "cold", "hot", "gnu_inline", "flatten", "minsize", "nothrow", "nodebug", "enum_extensibility",
    "flag_enum", "overloadable", "suppress", "fallthrough", "likely", "unlikely", "assume", "mode", "counted_by", "counted_by_or_null",
    "sized_by", "sized_by_or_null", "cdecl", "error", "warning", "nonstring", "optimize", "no_instrument_function", "no_profile_instrument_function",
    "patchable_function_entry", "callback", "carries_dependency", "indeterminate", "NSObject", "type_visibility", "internal_linkage",
};

bool strict_cxx_reads(StringView attribute) { return std::ranges::contains(cxx_rule, attribute); }

static bool unsafe_ahead(const Vec<Token>& t, usize k) {
    for (; k + 1 < t.size(); ++k) {
        Tok kd = t[k].kind;
        if (kd == Tok::Ident && ann_token(t[k].sym) == Ann::Unsafe) return true;
        if (kd == Tok::Ident && t[k + 1].kind == Tok::LParen && plain(interner().name(t[k].sym)) == "attribute") {
            int d = 0;
            for (++k; k + 1 < t.size() && (d += (t[k].kind == Tok::LParen) - (t[k].kind == Tok::RParen)) > 0;) ++k;
            continue;
        }
        return false;
    }
    return false;
}

void strict_attributes(LexResult& lx, usize from, usize w, usize a, usize b, usize next) {
    const Vec<Token>& t = lx.tokens;
    // Safe C++ believes what a trusted header's attributes say, so they are kept too.
    const bool system = diag_line_in_system_header(t[a].line);
    for (usize k = a; k < b;) {
        usize e = k;
        for (int d = 0; e < b && !(d == 0 && t[e].kind == Tok::Comma); ++e) d += nesting(t[e].kind);
        usize name = k;
        if (name + 2 < e && t[name + 1].kind == Tok::ColonColon) name += 2; // [[gnu::pure]]
        usize at = name;
        k = e + 1;
        if (at >= e || (t[at].kind != Tok::Ident && t[at].kind != Tok::KwConst)) continue;
        StringView written = t[at].kind == Tok::KwConst ? StringView("const") : interner().name(t[at].sym), n = plain(written);
        SrcLoc loc = t[at].loc();
        // Without --strict what follows the name is skipped, whatever it is; Clang takes one argument list and nothing after it.
        if (!strict_cxx && !system && at + 1 < e) {
            usize close = at + 1;
            for (int d = 0; close < e && (d += nesting(t[close].kind)) > 0;) ++close;
            if (t[at + 1].kind != Tok::LParen || close != e - 1) error(t[at + 1].loc(), "expected ',' or ')' after the attribute '{}'", written);
        }
        auto unsafe = [&] { return unsafe_ahead(t, next) || covered_so_far(t, lx.strict_recs, from, w, false) || unsafe_at(lx.strict_recs, w); };

        // Of the library's, only what says who frees what a function makes or takes.
        if (system && !strict_cxx && n != "malloc" && !n.starts_with("ownership_") && n != "callback") continue;
        // Kept for the rules on whole declarations, next to the annotations.
        LexResult::StrictRec rec;
        rec.at = u32(w), rec.kind = u8(Ann::Count), rec.used = true, rec.loc = loc;
        rec.args.insert(rec.args.end(), t.begin() + isize(at), t.begin() + isize(e));
        lx.strict_recs.push_back(std::move(rec));
        if (system) continue;

        // Another way to write __unsafe.
        if (n == "suppress" && at + 2 < e && t[at + 2].kind == Tok::StrLit && lx.strings[usize(t[at + 2].ival)].starts_with("safe-c")) {
            LexResult::StrictRec u;
            u.at = u32(w), u.kind = u8(Ann::Unsafe), u.loc = loc;
            lx.strict_recs.push_back(std::move(u));
        }
        if (n == "uninitialized") {
            strict_error(loc, SafeC::TurnsOffChecks,
                         "'{}' leaves a variable with whatever was in memory: remove it, every variable needs a value before it is read", written);
        } else if (n == "returns_nonnull") {
            strict_error(loc, SafeC::TurnsOffChecks,
                         "'{}' is believed wherever the function is called and nothing checks it, so '__unsafe' does not allow it: "
                       "write '_Nonnull' on the return type instead", written);
        } else if (n == "assert_capability" || n == "assert_exclusive_lock" || n == "assert_shared_capability") {
            strict_error(loc, SafeC::TurnsOffChecks,
                         "'{}' claims a lock is held and nothing checks it: remove it, and take the lock where it is needed", written);
        } else if (n == "naked") {
            strict_error(loc, SafeC::TurnsOffChecks,
                         "'{}' leaves the function without the code every check relies on: write it in an assembly file", written);
        } else if (one_of(n, {"weak", "weakref", "weak_import", "alias", "ifunc"})) {
            strict_error(loc, SafeC::TurnsOffChecks,
                         "'{}' lets another definition stand in for this one, and that one is not checked: remove it", written);
        } else if (n.starts_with("no_sanitize") || n == "no_address_safety_analysis"
                   || one_of(n, {"no_thread_safety_analysis", "target", "section", "assume_aligned", "alloc_align",
                                 "no_stack_protector", "constructor", "destructor"})) {
            if (!unsafe())
                strict_error(loc, SafeC::TurnsOffChecks,
                             "'{}' can switch off a check or break what the checks rely on: remove it, or annotate the declaration "
                           "'__unsafe' if you have checked it yourself", written);
        } else if (strict_cxx && one_of(n, {"nonnull", "pure", "const", "malloc", "leaf"})) {
            if (!unsafe()) error(loc, "'{}' is believed by the optimizer and nothing checks it: remove it", written);
        } else if (strict_cxx && one_of(n, {"trusted_interface", "safe_cxx_effect"})) {
            if (!unsafe()) error(loc, "'{}' is a claim about a library and checked code may not make it: remove it", written);
        } else if (strict_cxx && n == "lifetimes" && at + 2 < e && t[at + 2].kind != Tok::Ident && t[at + 2].kind != Tok::KwReturn) {
            error(loc, "'lifetimes' takes 'name = parameter'");
        } else if (strict_cxx ? !std::ranges::contains(cxx_rule, n) : !std::ranges::contains(c_rule, n)) {
            if (!unsafe()) strict_error(loc, SafeC::TurnsOffChecks, "--strict has no rules for the attribute '{}': remove it", written);
        } else if (n == "aligned") {
            usize s = decl_start(t, from, w);
            bool on_type = w > from && (t[w - 1].kind == Tok::RBrace || t[w - 1].kind == Tok::KwStruct || t[w - 1].kind == Tok::KwEnum
                                        || (t[w - 1].kind == Tok::Ident && t[w - 1].sym == S_union));
            if (s < w ? t[s].kind == Tok::KwTypedef && !on_type : false)
                strict_error(loc, SafeC::Misaligned,
                             "a typedef that raises the alignment changes what a pointer to it promises: put the alignment on the "
                           "variable, or on a struct");
        }
    }
}

void strict_asm_label(LexResult& lx, usize from, usize w, usize at, usize next, bool names_register) {
    const Vec<Token>& t = lx.tokens;
    SrcLoc loc = t[at].loc();
    if (diag_line_in_system_header(loc.line)) return;
    if (!names_register)
        strict_error(loc, SafeC::TurnsOffChecks, "an asm label can make this name stand for any other symbol, and nothing checks that they agree: "
                   "use the symbol's own name");
    else if (!unsafe_ahead(t, next) && !covered_so_far(t, lx.strict_recs, from, w, false) && !unsafe_at(lx.strict_recs, w))
        strict_error(loc, SafeC::TurnsOffChecks,
                     "'{}' is a CPU register, which compiled code uses for its own purposes: annotate its declaration and each use of "
                   "it '__unsafe'", String(interner().name(t[w - 1].sym)));
}

void strict_undef(u32 name, SrcLoc loc, const Vec<Token>& body) {
    if (diag_line_in_system_header(loc.line)) return;
    const bool own = interner().name(name) == "__SAFE_C__";
    if (own || std::ranges::any_of(body, [](const Token& t) { return t.kind == Tok::Ident && ann_token(t.sym) != Ann::Count; }))
        strict_error(loc, SafeC::TurnsOffChecks, "undefining '{}' changes what every later use of it says, or silences it: remove the #undef",
                     String(interner().name(name)));
}

// The rules believe what a system header's macros and safec.h's expand to.
void strict_macro_changed(u32 name, SrcLoc loc, bool undef) {
    if (!strict_macros) return;
    strict_error(loc, SafeC::TurnsOffChecks,
                 "{} '{}' changes what a system header, the compiler or safec.h defined, and nothing checks the new meaning: "
               "use a name of your own", undef ? "undefining" : "redefining", String(interner().name(name)));
}

// What a C++ library reads to know how much it is to check. The compiler says that, not the program.
void strict_cxx_macro(u32 name, SrcLoc loc, bool undef) {
    const StringView n = interner().name(name);
    const char* file;
    u32 line;
    if (!n.starts_with("_LIBCPP_") && !n.starts_with("_GLIBCXX_") && n != "__SAFE_CXX__") return;
    if (map_line(loc.line, &file, &line, false); StringView(file) != "<command line>" && !diag_line_in_system_header(loc.line)) strict_macro_changed(name, loc, undef);
}

// ---- Inline assembly

bool Parser::strict_register(const Var* v) const {
    return !lx_.asm_regs.empty() && lx_.asm_regs.contains(u64{v->name} << 32 | v->loc.line);
}

bool Parser::strict_file_asm() {
    SrcLoc loc = peek().loc();
    usize sv = pos_;
    ++pos_;
    bool refused = strict_refuses(loc);
    pos_ = sv;
    if (!refused && !(strict_check_only && !target_is_x64)) return false;
    if (refused) strict_error(loc, SafeC::TurnsOffChecks,
                              "inline assembly outside a function can define or replace any function, and nothing checks it: move it to an "
               "assembly file, or write '__unsafe' before it if you have checked it yourself");
    pos_ = closer(pos_ + 1) + 1;
    accept(Tok::Semi);
    return true;
}

// Inline assembly that only computes integers from integers is allowed, as is
// a statement with no instructions, which only orders what is around it.
// Anything not recognized is refused: an instruction missing from the table, a
// register written by name, a memory operand, a label, a directive.
namespace {

// Per operand: D a register written in full, M read and written, R read, B and
// H read but only the low 8 or 16 bits, I a constant, E a register or a
// constant, S an optional shift at the end. vec: the operands are vector
// registers ("w"), not general ones ("r").
//
// An instruction belongs here only if it cannot access memory, branch, change
// the stack pointer, set or read the condition flags, or write a register that
// is not one of its operands.
struct A64Op {
    StringView names, ops;
    bool vec = false;
};
constexpr A64Op a64_ops[] = {
    {" add sub and orr eor ", "DRES"},
    {" bic orn eon ", "DRRS"},
    {" neg mvn ", "DRS"},
    {" mov ", "DE"},
    {" movz movn ", "DIS"},
    {" movk ", "MIS"},
    {" lsl lsr asr ror ", "DRE"},
    {" mul mneg smull umull smulh umulh sdiv udiv ", "DRR"},
    {" madd msub smaddl umaddl smsubl umsubl ", "DRRR"},
    {" ubfx sbfx ubfiz sbfiz ", "DRII"},
    {" bfi bfxil ", "MRII"},
    {" extr ", "DRRI"},
    {" sxtb uxtb ", "DB"},
    {" sxth uxth ", "DH"},
    {" sxtw rev rev16 rev32 rbit clz cls ", "DR"},
    {" crc32b crc32cb ", "DRB"},
    {" crc32h crc32ch ", "DRH"},
    {" crc32w crc32cw crc32x crc32cx ", "DRR"},
    {" pmull ", "DRR", true},
    {" cnt addv ", "DR", true},
    {" nop yield isb ", ""},
};

StringView trimmed(StringView s) {
    while (!s.empty() && StringView(" \t\n\r").contains(s.front())) s.remove_prefix(1);
    while (!s.empty() && StringView(" \t\n\r").contains(s.back())) s.remove_suffix(1);
    return s;
}
bool take(StringView& s, StringView prefix) {
    if (!s.starts_with(prefix)) return false;
    s.remove_prefix(prefix.size());
    return true;
}
bool digits(StringView& s, u32* v) {
    usize n = 0;
    for (*v = 0; n < s.size() && s[n] >= '0' && s[n] <= '9' && n < 6; ++n) *v = *v * 10 + u32(s[n] - '0');
    s.remove_prefix(n);
    return n > 0;
}
bool is_constant(StringView s) {
    take(s, "#"), take(s, "-");
    if (s.empty() || s[0] < '0' || s[0] > '9') return false;
    bool hex = s.starts_with("0x") && s.size() > 2;
    if (hex) s.remove_prefix(2);
    return std::ranges::all_of(s, [&](char c) {
        return (c >= '0' && c <= '9') || (hex && ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')));
    });
}

struct AsmReg {
    String name;
    bool out = false, vec = false, early = false;
    u32 size = 0; // bits of its C type
    u32 set = 0;  // low bits known to hold a value the program computed
};

struct AsmText64 {
    Vec<AsmReg> regs;
    String why;
    bool wrote_shared = false; // an output that may share an input's register

    bool no(String s) {
        if (why.empty()) why = std::move(s);
        return false;
    }

    // '%w0', '%x[name]', '%1.8b'
    bool reg(StringView s, bool vec, bool dest, AsmReg*& o, u32& bits) {
        String whole(s);
        if (!take(s, "%")) return no("'" + whole + "' is not an operand of the statement");
        char mod = 0;
        if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') mod = s[0], s.remove_prefix(1);
        u32 n = ~0u;
        if (take(s, "[")) {
            usize e = min(s.find(']'), s.size());
            for (usize i = 0; i < regs.size(); ++i)
                if (!regs[i].name.empty() && regs[i].name == s.substr(0, e)) n = u32(i);
            s.remove_prefix(min(e + 1, s.size()));
        } else if (!digits(s, &n)) {
            n = ~0u;
        }
        if (n >= regs.size()) return no("'" + whole + "' is not an operand of the statement");
        o = &regs[n];
        if (o->vec != vec) return no("'" + whole + "' is in the wrong kind of register");
        if (!vec) {
            if (!s.empty() || (mod && mod != 'w' && mod != 'x')) return no("'" + whole + "' is not supported");
            bits = mod == 'w' ? 32 : 64;
            return true;
        }
        // Nothing may read past bit 64: the variable has no more, and the rest of its register can hold anything.
        bits = 0;
        if (mod) bits = !s.empty() ? 0 : mod == 'b' ? 8 : mod == 'h' ? 16 : mod == 's' ? 32 : mod == 'd' ? 64 : 0;
        else if (one_of(s, {".8b", ".4h", ".2s", ".1d"})) bits = 64;
        else if (s == ".1q" && dest) bits = 128;
        return bits || no("'" + whole + "' is not supported");
    }
    bool read(StringView s, bool vec, u32 limit) {
        if (!vec && (s == "wzr" || s == "xzr")) return true;
        AsmReg* o;
        u32 bits;
        if (!reg(s, vec, false, o, bits)) return false;
        bits = min(bits, limit);
        if (o->set < bits)
            return no(o->set ? "'" + String(s) + "' reads " + std::to_string(bits) + " bits of a value that has " + std::to_string(o->set)
                             : "'" + String(s) + "' is read before it is set");
        if (!o->out && wrote_shared)
            return no("input '" + String(s) + "' is read after the output is written and may share its register; add '&' to the output's constraint");
        return true;
    }
    bool line(StringView s) {
        usize end = min(s.find_first_of(" \t"), s.size());
        String name(s.substr(0, end));
        const A64Op* op = nullptr;
        for (const A64Op& x : a64_ops)
            if (x.names.contains(" " + name + " ")) op = &x;
        if (!op) return no("'" + name + "' is not on the list of instructions known to only compute a value");
        Vec<StringView> args;
        StringView rest = trimmed(s.substr(end));
        while (!rest.empty()) {
            usize c = min(rest.find(','), rest.size());
            args.push_back(trimmed(rest.substr(0, c)));
            rest.remove_prefix(min(c + 1, rest.size()));
        }
        StringView ops = op->ops;
        if (ops.ends_with('S')) {
            ops.remove_suffix(1);
            if (args.size() == ops.size() + 1) {
                StringView sh = args.back();
                args.pop_back();
                if (!(take(sh, "lsl") || take(sh, "lsr") || take(sh, "asr") || take(sh, "ror")) || sh.empty()
                    || !StringView(" \t#").contains(sh[0]) || !is_constant(trimmed(sh)))
                    return no("the last operand of '" + name + "' is not a shift");
            }
        }
        if (args.size() != ops.size()) return no("'" + name + "' has the wrong number of operands");
        AsmReg* dest = nullptr;
        for (usize i = 0; i < ops.size(); ++i) {
            StringView arg = args[i];
            char k = ops[i];
            if (k == 'D' || k == 'M') {
                u32 bits;
                if (k == 'M' && !read(arg, op->vec, 64)) return false;
                if (!reg(arg, op->vec, true, dest, bits)) return false;
                if (!dest->out) return no("it writes to '" + String(arg) + "', which is an input");
            } else if (k == 'I' || (k == 'E' && is_constant(arg))) {
                if (!is_constant(arg)) return no("'" + String(arg) + "' is not a constant");
            } else if (!read(arg, op->vec, k == 'B' ? 8 : k == 'H' ? 16 : 64)) {
                return false;
            }
        }
        if (dest) dest->set = 64, wrote_shared |= !dest->early; // a narrower write clears the bits above it
        return true;
    }
};

}

// Why the statement is refused, or "" when it is fine. The operands' tokens end just before pos_.
String Parser::strict_asm_refused(StringView tmpl, const Vec<AsmOperand>& outs, const Vec<AsmOperand>& ins,
                                  const Vec<String>& clobbers, bool jumps) {
    if (jumps) return "it can jump to a label";
    // '*&x' may have become plain 'x' by now, so what an operand names is read off its tokens.
    Vec<bool> bare;
    usize end = pos_ - 1;
    while (toks_[end].kind != Tok::RParen) --end;
    usize open = end;
    for (int d = 0;; --open) {
        if (toks_[open].kind == Tok::RParen) ++d;
        if (toks_[open].kind == Tok::LParen && --d == 0) break;
    }
    bool after_colon = false;
    for (usize k = open + 1; k < end; ++k) {
        if (toks_[k].kind == Tok::Colon || toks_[k].kind == Tok::ColonColon) after_colon = true;
        if (!after_colon || toks_[k].kind != Tok::LParen) continue;
        usize c = closer(k), i = k, e = c;
        while (toks_[i].kind == Tok::LParen && toks_[e].kind == Tok::RParen) ++i, --e;
        bare.push_back(i == e && toks_[i].kind == Tok::Ident);
        k = c;
    }
    auto operand = [&](usize i) -> const AsmOperand& { return i < outs.size() ? outs[i] : ins[i - outs.size()]; };
    const usize count = outs.size() + ins.size();
    if (bare.size() != count) return "its operands could not be read";
    auto local = [&](usize i) -> const Var* {
        const Expr* e = operand(i).e;
        while (e->kind == ExprKind::Cast && e->a && bare[i]) e = e->a;
        const Var* v = bare[i] && e->kind == ExprKind::Var ? e->var : nullptr;
        return v && !v->global && !v->tls && v->ty->kind != TypeKind::Ref && !strict_register(v) ? v : nullptr;
    };
    auto plain_clobbers = [&] { return std::ranges::all_of(clobbers, [](const String& c) { return c == "memory" || c == "cc"; }); };

    if (tmpl.empty()) {
        if (outs.size() > 1) return "it has more than one output";
        for (usize i = 0; i < count; ++i) {
            bool out = i < outs.size();
            // "=r" would store a register's old contents, and a tied input would be an assignment no check sees.
            if (operand(i).con != (out ? "+r" : "r")) return "constraint '" + operand(i).con + "' is not \"+r\" for an output or \"r\" for an input";
            const Var* v = local(i);
            if (!v) return "an operand is not a local variable";
            if (!v->ty->is_integer() && (out || !(v->ty->is_ptr() || v->ty->kind == TypeKind::Array))) return "an operand is not an integer";
        }
        return plain_clobbers() ? "" : "it names a register";
    }

    // A local integer variable, a constant, or an integer cast of one: the other checks do not look inside asm operands.
    auto simple = [&](usize i, bool out) {
        const Expr* e = operand(i).e;
        const Type* t = e->ty;
        if (!t->is_integer() || t->bitw || t->atomic || t->size > 8) return false;
        if (local(i)) return true;
        if (out) return false;
        while (e->kind == ExprKind::Cast && e->a && e->a->ty->is_integer()) e = e->a;
        return e->kind == ExprKind::Int || (e->kind == ExprKind::Var && !e->var->global && !e->var->tls && !strict_register(e->var));
    };
    static constexpr StringView bad_out = "an output is not a local integer variable; write to one, then assign from it";
    static constexpr StringView bad_in = "an input is not a local integer variable or a constant; copy it to a local variable first";

    // x86-64: one 'cpuid' or 'xgetbv'. Both use registers they do not name, so each one read needs an input and each one
    // written an output or a clobber: the compiler may be keeping a pointer in one that is left out. AArch64 has neither
    // name, so there the assembler refuses them.
    StringView insn = trimmed(tmpl);
    const bool keeps_rbx = insn == "xchg{q|}  {%%|}rbx,%q1\n  cpuid\n  xchg{q|}  {%%|}rbx,%q1"; // <cpuid.h>
    if (keeps_rbx) insn = "cpuid";
    if (insn == "cpuid" || insn == "xgetbv") {
        const StringView regs = "abcd", reads = insn == "cpuid" ? "ac" : "c", writes = insn == "cpuid" ? "abcd" : "ad";
        auto shown = [&](usize n) { return String("'e") + regs[n] + "x'"; };
        bool in[4] = {}, set[4] = {};
        Vec<usize> out_reg;
        Vec<const Var*> out_vars;
        for (usize i = 0; i < count; ++i) {
            const bool out = i < outs.size();
            StringView c = operand(i).con;
            const String text(c);
            const bool rw = out && take(c, "+");
            usize n = StringView::npos;
            if (!out || rw || take(c, "=")) {
                StringView num = c;
                u32 tied;
                if (!out && digits(num, &tied) && num.empty()) n = tied < out_reg.size() ? out_reg[tied] : StringView::npos;
                else if (keeps_rbx && (i == 1 || c == "b")) n = i == 1 && text == "=r" ? 1 : StringView::npos;
                else if (c.size() == 1) n = regs.find(c[0]);
            }
            if (n == StringView::npos) return "constraint '" + text + "' does not name one of the registers a, b, c, d";
            if (!simple(i, out)) return String(out ? bad_out : bad_in);
            const Type* t = operand(i).e->ty;
            if (out) {
                if (t->kind == TypeKind::Bool || t->is_enum) return "an output is a bool or an enum; use an integer variable";
                if (std::ranges::contains(out_vars, local(i))) return "two of its outputs are the same variable";
                out_vars.push_back(local(i)), out_reg.push_back(n);
                if (!writes.contains(regs[n])) return "'" + String(insn) + "' does not set " + shown(n);
                if (exchange(set[n], true)) return shown(n) + " is an output twice";
            }
            if (!out || rw) {
                if (!reads.contains(regs[n])) return "'" + String(insn) + "' does not read " + shown(n);
                if (exchange(in[n], true)) return shown(n) + " is an input twice";
                if (t->size < 4) return "the input in " + shown(n) + " has fewer than 32 bits";
            }
        }
        for (const String& text : clobbers) {
            StringView c = text;
            if (c == "memory" || c == "cc") continue;
            take(c, "%");
            usize n = c.size() == 3 && (c[0] == 'e' || c[0] == 'r') && c[2] == 'x' ? regs.find(c[1]) : StringView::npos;
            if (n == StringView::npos || !writes.contains(regs[n]) || (keeps_rbx && n == 1)) return "it names the register '" + text + "'";
            set[n] = true;
        }
        for (usize n = 0; n < regs.size(); ++n) {
            if (reads.contains(regs[n]) && !in[n]) return "'" + String(insn) + "' reads " + shown(n) + ", which has no input";
            if (writes.contains(regs[n]) && !set[n])
                return "'" + String(insn) + "' changes " + shown(n) + ", which is not an output or a clobber";
        }
        return "";
    }
    if (target_is_x64) return "on x86-64 only a single 'cpuid' or 'xgetbv' is allowed";

    if (outs.size() > 1) return "it has more than one output";
    AsmText64 a;
    for (usize i = 0; i < count; ++i) {
        AsmReg r;
        r.name = operand(i).name, r.out = i < outs.size();
        StringView c = operand(i).con;
        const String bad = "constraint '" + String(c) + "' is not supported; use \"r\" or \"w\" for an input, \"=r\", \"+r\", \"=w\" or \"+w\" for an output";
        const bool rw = r.out && take(c, "+");
        if (r.out && !rw && !take(c, "=")) return bad;
        r.early = r.out && take(c, "&");
        if (c != "r" && c != "w") return bad;
        r.vec = c == "w";
        if (!simple(i, r.out)) return String(r.out ? bad_out : bad_in);
        const Type* t = operand(i).e->ty;
        if (r.out && (t->kind == TypeKind::Bool || t->is_enum)) return "its output is a bool or an enum; use an integer variable";
        r.size = t->size * 8, r.set = !r.out || rw ? r.size : 0;
        a.regs.push_back(r);
    }
    if (!plain_clobbers()) return "it names a register";
    // Neither ';' (a comment in some assemblers, a separator in others) nor '$', '{' and '|' are allowed.
    for (char c : tmpl)
        if (!(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') && !StringView("% \t\n,.#[]_-").contains(c))
            return String("'") + c + "' is not supported in it" + (c == ';' ? "; separate instructions with '\\n'" : "");
    for (StringView rest = tmpl; !rest.empty();) {
        usize e = min(rest.find('\n'), rest.size());
        StringView l = trimmed(rest.substr(0, e));
        rest.remove_prefix(min(e + 1, rest.size()));
        if (!l.empty() && !a.line(l)) return a.why;
    }
    for (const AsmReg& r : a.regs)
        if (r.out && r.set < r.size) return "it does not set its output";
    return "";
}

// False when the statement was refused.
bool Parser::strict_asm(String& tmpl, const Vec<AsmOperand>& outs, const Vec<AsmOperand>& ins, Vec<String>& clobbers,
                        const Vec<u32>& labels, SrcLoc loc) {
    if (in_runtime()) return true;
    if (strict_refuses(loc))
        if (String why = strict_asm_refused(tmpl, outs, ins, clobbers, !labels.empty()); !why.empty()) {
            strict_error(loc, SafeC::TurnsOffChecks,
                         "inline assembly can read or write any memory and nothing checks it; this one is refused because {}: write it "
                       "in C, or put it inside '__unsafe' if you have checked it yourself", why);
            return false;
        }
    for (const AsmOperand& o : outs)
        if (o.con.starts_with('+')) strict_.asm_reads.insert(o.e);
    // This target may have no assembler for it. When only checking, a statement
    // that may change its operands and any memory stands for it.
    if (strict_check_only && !target_is_x64) tmpl.clear(), clobbers.push_back("memory");
    return true;
}

// ---- Declarations

struct Parser::StrictBan {
    struct Promises {
        u32 bits = 0;
        String alloc; // alloc_size's arguments
        int align_param = 0; // alloc_align's, counted from 1
        SrcLoc def{};
        bool defined = false;
    };
    UnorderedMap<const Func*, Promises> promises;
    Vec<Pair<const StrictNote*, SrcLoc>> owners; // _Owned_by names, which may be declared further down
    struct Tag {
        const StructDef* in;
        u32 field;
        const StructDef* members;
        Vec<Pair<i64, u32>> values; // of a _When, and the member it is on
    };
    Vec<Tag> tags;
    // An array of no length at the end of a struct, and the field that counts it (0: none does, ~0: an expression does).
    struct Flexible {
        u32 array = 0, count = 0;
    };
    UnorderedMap<const StructDef*, Flexible> flexible;
    struct UnionOwner {
        u32 members = 0;
        SrcLoc owner{};
    };
    UnorderedMap<const StructDef*, UnionOwner> union_owners;
    Vec<u32> nocopy; // tags of structs annotated annotate("safec_nocopy")
    bool nocopy_read = false;
    Vec<u32> noreturn; // typedefs of functions that never return
    bool noreturn_read = false;
    UnorderedSet<const Expr*> lists; // initializers already checked
};

Parser::StrictBan& Parser::strict_ban() {
    if (!strict_ban_) strict_ban_ = arena().make<StrictBan>();
    return *strict_ban_;
}

enum : u32 {
    PromNoreturn = 1, PromPure = 2, PromConst = 4, PromMalloc = 8, PromNonnull = 16, PromReturnsNonnull = 32,
    PromAssumeAligned = 64, PromAllocAlign = 128, PromAllocSize = 256,
    PromUnavailable = 512,
    PromEnd, // one past the last bit
};
static u32 promise_bit(StringView n) {
    return n == "noreturn" || n == "_Noreturn" ? u32(PromNoreturn) : n == "pure" ? u32(PromPure) : n == "const" ? u32(PromConst)
        : n == "malloc" ? u32(PromMalloc) : n == "nonnull" ? u32(PromNonnull) : n == "returns_nonnull" ? u32(PromReturnsNonnull)
        : n == "assume_aligned" ? u32(PromAssumeAligned) : n == "alloc_align" ? u32(PromAllocAlign)
        : n == "alloc_size" ? u32(PromAllocSize) : n == "unavailable" ? u32(PromUnavailable) : 0;
}

// Which arguments alloc_size multiplies to get the bytes returned, counted from 1; 0 for none.
Pair<int, int> Parser::strict_alloc_size(const Func* f) {
    const auto it = strict_ban().promises.find(f);
    int n[2] = {0, 0}, k = 0;
    bool digit = false;
    if (it != strict_ban().promises.end())
        for (char c : it->second.alloc) {
            const bool now = c >= '0' && c <= '9';
            if (digit && !now) ++k;
            if (now && k < 2) n[k] = n[k] * 10 + (c - '0');
            digit = now;
        }
    return {n[0], n[1]};
}

// Checks call these by name, so a definition here would replace part of a check.
static bool compiler_calls(StringView n) {
    return n.starts_with("__safec_")
        || one_of(n, {"memcpy", "memmove", "memset", "memcmp", "bcmp", "bzero", "memchr", "strlen", "strcpy", "stpcpy", "strncpy",
                      "strcat", "strchr", "strcmp", "strncmp", "fflush", "dprintf"});
}

// The condition of a _Pre: comparisons joined by '&&', each relating at most
// two integer parameters. The key is the same for two ways to write one condition.
struct PreReader {
    const UnorderedMap<const Var*, i32>& index;
    i64 coef[2] = {}, sum = 0;
    int param[2] = {-1, -1};
    bool too_many = false;
    String key;

    bool side(const Expr* e, i64 sign) {
        while (e->kind == ExprKind::Cast && e->a->ty->is_integer() && e->ty->is_integer() && e->ty->size >= e->a->ty->size) e = e->a;
        if (e->kind == ExprKind::Int) return sum += sign * e->ival, true;
        if (e->kind == ExprKind::Add) return side(e->a, sign) && side(e->b, sign);
        if (e->kind == ExprKind::Sub) return side(e->a, sign) && side(e->b, -sign);
        auto it = e->kind == ExprKind::Var && e->ty->is_integer() ? index.find(e->var) : index.end();
        if (it == index.end()) return false;
        const int n = it->second;
        for (int k = 0; k < 2; ++k)
            if (param[k] == n || param[k] < 0) return param[k] = n, coef[k] += sign, true;
        return too_many = true, false;
    }
    void put(i64 c, StringView op) {
        bool swap = param[1] >= 0 && param[1] < param[0];
        for (int k : {int(swap), int(!swap)})
            if (param[k] >= 0 && coef[k]) key += (coef[k] < 0 ? "-p" : "+p") + std::to_string(param[k]);
        key += String(op) + std::to_string(c) + ";";
    }
    void negate() { coef[0] = -coef[0], coef[1] = -coef[1], sum = -sum; }
    // Null when it can be read, else the part that can't.
    const Expr* read(const Expr* e) {
        while (e->kind == ExprKind::Cast && e->a->ty->is_integer()) e = e->a;
        if (e->kind == ExprKind::LogAnd) {
            const Expr* bad = read(e->a);
            return bad ? bad : read(e->b);
        }
        if (e->kind < ExprKind::Eq || e->kind > ExprKind::Ge) return e;
        coef[0] = coef[1] = sum = 0, param[0] = param[1] = -1;
        if (!side(e->a, 1) || !side(e->b, -1)) return e;
        if (param[0] < 0 || (!coef[0] && !coef[1])) return e;
        if (coef[0] * coef[0] > 1 || coef[1] * coef[1] > 1 || (coef[0] && coef[0] == coef[1])) return too_many = true, e;
        // Everything as 'params <= constant'.
        if (e->kind == ExprKind::Eq) put(-sum, "<="), negate(), put(-sum, "<=");
        else if (e->kind == ExprKind::Ne) put(-sum, "!=");
        else {
            if (e->kind == ExprKind::Gt || e->kind == ExprKind::Ge) negate();
            put(-sum - (e->kind == ExprKind::Lt || e->kind == ExprKind::Gt), "<=");
        }
        return nullptr;
    }
};

// A struct whose last array has no length of its own, here or in the struct at its end. The struct's size leaves the elements
// out, so a copy has the count and not what it counts: such a struct is never a value, only what a pointer points to.
static bool open_ended(const Type* t) {
    while (t->kind == TypeKind::Struct && t->sd && !t->sd->fields.empty()) t = t->sd->fields.back().ty;
    return t->kind == TypeKind::Array && t->count == Type::unknown_count;
}
static void refuse_open_value(SrcLoc loc, const Type* t) {
    if (t->kind == TypeKind::Struct && open_ended(t))
        strict_error(loc, SafeC::LengthUnknown,
                     "'{}' ends in an array whose elements a copy would leave out, so it can't be assigned, passed or returned: use a pointer to it",
                     Types::display(t));
}

// Called for each declaration of f, before it is merged with the ones before.
void Parser::strict_function(Func* f, usize from) {
    if (in_runtime() || soft_depth) return;
    const StrictDecl* d = strict_.pending;
    SrcLoc loc = d ? d->loc : f->loc;
    for (usize k = from; k < pos_ && !d; ++k)
        if (toks_[k].kind == Tok::Ident && toks_[k].sym == f->name) {
            loc = toks_[k].loc();
            break;
        }
    strict_own().declare(f, from, d);
    if (diag_line_in_system_header(loc.line)) return;
    if (strict_rules) {
        refuse_open_value(loc, f->ty->base);
        for (const Type* t : f->ty->params) refuse_open_value(loc, t->kind == TypeKind::Ref ? t->base : t); // how a large struct is passed
    }
    const String name(interner().name(f->name));
    const bool body = is(Tok::LBrace), in_unsafe = unsafe_at(lx_.strict_recs, from);

    StrictBan::Promises now, &was = strict_ban().promises[f];
    SrcLoc at[std::bit_width(u32(PromEnd) - 1)]{};
    auto promise = [&](StringView n, SrcLoc l) {
        u32 b = promise_bit(n);
        now.bits |= b;
        if (b) at[__builtin_ctz(b)] = l;
    };
    for (usize k = from; k < pos_; ++k)
        if (toks_[k].kind == Tok::Ident && interner().name(toks_[k].sym) == "_Noreturn") promise("noreturn", toks_[k].loc());
    bool malloc_frees = false;
    auto it = std::ranges::lower_bound(lx_.strict_recs, u32(from), {}, &LexResult::StrictRec::at);
    for (; it != lx_.strict_recs.end() && it->at <= pos_; ++it) {
        if (it->kind != u8(Ann::Count) || it->args.empty()) continue;
        const Token& t = it->args[0];
        StringView n = t.kind == Tok::KwConst ? StringView("const") : plain(interner().name(t.sym));
        promise(n, it->loc);
        if (n == "malloc") malloc_frees |= it->args.size() > 1;
        if (n == "alloc_align" && it->args.size() > 2) now.align_param = int(it->args[2].ival);
        if (n == "alloc_size")
            for (usize k = 1; k < it->args.size(); ++k) now.alloc += spell_token(lx_, it->args[k]);
    }

    // A library function's first declaration is in its header, or built in.
    if (f->runtime)
        was.bits |= (f->attrs & FnAttr::NoReturn || Libc::has(name, Libc::Ends) ? PromNoreturn : 0) | (f->attrs & FnAttr::Pure ? PromPure : 0) | (f->attrs & FnAttr::Const ? PromConst : 0);
    const bool again = was.def.line != 0 || f->runtime;
    // Added after the body, these would be believed without the body having been checked. As in Clang, they don't count.
    if (again && was.defined && !body) {
        now.bits &= ~u32(PromPure | PromConst);
        for (LexResult::AttrRec& a : lx_.attrs)
            if (a.at >= from && a.at <= pos_) a.fn &= u16(~(FnAttr::Pure | FnAttr::Const));
    }
    if (again && !in_unsafe) {
        constexpr u32 believed = PromAllocSize - 1;
        if (u32 gained = now.bits & ~was.bits & believed)
            strict_error(at[__builtin_ctz(gained)], SafeC::TrustedPromise,
                         "'{}' gains a promise its earlier declaration does not make, so callers and the body before "
                         "this line were not checked against it: put it on the first declaration", name);
        if (!now.alloc.empty() && ((!was.alloc.empty() && was.alloc != now.alloc) || (was.alloc.empty() && was.defined && !body)))
            strict_error(loc, SafeC::TrustedPromise,
                         "'alloc_size' on this declaration of '{}' differs from the declaration before it: write the same one on both", name);
        const StrictDecl* old = strict_ann(f);
        for (Ann a : {Ann::Requires, Ann::Acquires, Ann::Releases})
            if (d && d->own.has(a) && !(old && old->own.has(a))) {
                strict_error(loc, SafeC::LockUnknown,
                             "'{}' gains a lock annotation its earlier declaration does not have, and a pointer taken before this line "
                           "would not carry it: put '{}' on the first declaration", name, ann_info(a).text);
                break;
            }
    }
    const bool owned = d && d->type.fn && !d->type.fn->ret.levels.empty()
        && (d->type.fn->ret.levels[0].has(Ann::Owned) || d->type.fn->ret.levels[0].has(Ann::OwnedBy));
    if ((now.bits & PromMalloc) && !(now.bits & PromAllocSize) && !malloc_frees && !owned && !in_unsafe)
        strict_error(at[3], SafeC::TrustedPromise,
                     "'malloc' promises fresh memory and nothing checks it: use 'alloc_size', whose body is checked, or make the result "
                     "'_Owned'");
    if (body && !in_unsafe && compiler_calls(name))
        strict_error(loc, SafeC::TrustedPromise,
                     "the compiler calls '{}' itself, so this definition would replace part of its checks: give the function another name", name);
    else if (body && !in_unsafe)
        strict_library_definition(f, loc);

    was.bits |= now.bits, was.defined |= body;
    if (!was.def.line) was.def = loc;
    if (was.alloc.empty()) was.alloc = now.alloc;
    if (!was.align_param) was.align_param = now.align_param;

    if (!d) return;
    strict_places(*d, 'f');
    // How a function's bounds are checked has one answer. __unsafe does not say which was meant.
    const StrictDecl* old = strict_ann(f);
    const Ann modes[] = {Ann::NoBoundsChecks, Ann::BoundsUnproven, Ann::BoundsProven};
    const Ann* used = nullptr;
    for (const Ann& a : modes) {
        if (!d->own.has(a) && !(old && old->own.has(a))) continue;
        if (used) {
            strict_error(loc, SafeC::TrustedPromise,
                         "'{}' has two bounds annotations, '{}' and '{}': keep one", name, ann_info(a).text, ann_info(*used).text);
            break;
        }
        used = &a;
    }
    String key;
    for (const StrictNote* n : d->own.notes) {
        if (n->kind != Ann::Pre) continue;
        for (const Expr* e : n->exprs) {
            PreReader r{strict_.param_index, {}, 0, {-1, -1}, false, {}};
            const Expr* bad = r.read(e);
            if (bad && r.too_many)
                strict_error(n->loc, SafeC::NotProven,
                             "each comparison in a '_Pre' may relate at most two parameters, one on each side: split the condition with '&&'");
            else if (bad)
                strict_error(n->loc, SafeC::NotProven,
                             "'_Pre({})' cannot be proven by callers: compare integer parameters and constants with <, <=, >, >=, == or "
                             "!=, joined by '&&'", n->text);
            else key += r.key;
        }
        if (name == "main") strict_error(n->loc, SafeC::NotProven,
                                         "'main' has no caller that could prove a '_Pre': check the condition in the body instead");
    }
    if (again && !key.empty()) {
        String first;
        for (const StrictNote* n : old ? old->own.notes : Vec<StrictNote*>())
            for (const Expr* e : n->kind == Ann::Pre ? n->exprs : Vec<Expr*>()) {
                PreReader r{strict_.param_index, {}, 0, {-1, -1}, false, {}};
                if (!r.read(e)) first += r.key;
            }
        if (first != key)
            strict_error(d->own.get(Ann::Pre)->loc, SafeC::NotProven,
                         "this '_Pre' differs from the first declaration of '{}', which callers before this line "
                         "were checked against: write the same condition on both", name);
    }
}

// Annotations written where nothing reads them. where: a function, variable, field, typedef, or parameter.
void Parser::strict_places(const StrictDecl& d, char where) {
    if (!strict_rules) return;
    if (soft_depth || diag_line_in_system_header(d.loc.line)) return;
    auto nothing = [&](const StrictNote* n, const char* goes) {
        strict_error(n->loc, SafeC::TrustedPromise, "'{}' does nothing here: it goes on {}", ann_info(n->kind).text, goes);
    };
    auto type = [&](auto& self, const StrictType& t, char at) -> void {
        for (usize i = 0; i < t.levels.size(); ++i) {
            const StrictNote* kind = nullptr;
            for (const StrictNote* n : t.levels[i].notes) {
                const bool top = i == 0;
                switch (n->kind) {
                    case Ann::Empties:
                    case Ann::ResetsPool:
                        if (!top || at != 'p') nothing(n, "a parameter");
                        [[fallthrough]];
                    case Ann::Owned:
                    case Ann::OwnedBy:
                    case Ann::Static:
                    case Ann::Unchecked:
                    case Ann::InPool:
                    case Ann::InPoolOf:
                        if (kind) {
                            const int before = diag_errors();
                            strict_error(n->loc, SafeC::TrustedPromise,
                                         "this pointer is already '{}', so '{}' does nothing: keep one", ann_info(kind->kind).text,
                                         ann_info(n->kind).text);
                            strict_told_early(before);
                        } else {
                            kind = n;
                        }
                        if (n->kind == Ann::OwnedBy) strict_ban().owners.push_back({n, n->loc});
                        break;
                    case Ann::UntilNextCall:
                    case Ann::Zeroed:
                        if (!top || at != 'r') nothing(n, "a function that returns a pointer");
                        break;
                    case Ann::Send:
                        if (!top || at != 'p') nothing(n, "an '_Owned' parameter");
                        break;
                    default: break;
                }
            }
        }
        if (!t.fn) return;
        self(self, t.fn->ret, 'r');
        for (const StrictType& x : t.fn->params) self(self, x, 'p');
    };
    type(type, d.type, where);
}

void Parser::strict_member(StructDef* sd, u32 name, Type* t, const StrictDecl* d) {
    if (!strict_rules) return;
    if (soft_depth || in_runtime()) return;
    SrcLoc loc = toks_[pos_].loc();
    for (usize k = pos_ + 1; k-- > sd->def_pos;)
        if (toks_[k].kind == Tok::Ident && toks_[k].sym == name) {
            loc = toks_[k].loc();
            break;
        }
    strict_.frames.back().names.back().second->loc = loc;
    if (diag_line_in_system_header(loc.line)) return;
    strict_own().members_.push_back({sd, name, loc});
    const Type* in = t;
    while (in->kind == TypeKind::Array) in = in->base;
    if (in->is_struct())
        if (auto it = strict_ban().flexible.find(in->sd); it != strict_ban().flexible.end() && it->second.count)
            strict_error(loc, SafeC::LengthUnknown,
                         "'{}' ends in an array whose length is a field, and inside another struct that length is not checked: keep a pointer to it",
                         Types::display(in));
    if (d) strict_places(*d, 'm');
    if (sd->is_union) {
        // Freed through one member, it is still an owner through the other.
        auto& u = strict_ban().union_owners[sd];
        const char* text = "an '_Owned' member of a union can be read as another member, and both would free it: use a struct, or a "
                           "'_Tagged_by' union";
        const bool owned = d && !d->own.has(Ann::When) && !d->type.levels.empty() && d->type.levels[0].has(Ann::Owned);
        ++u.members;
        if (u.members == 2 && u.owner.line) strict_error(u.owner, SafeC::UnionDeclaration, text);
        if (owned && u.members > 1) strict_error(loc, SafeC::UnionDeclaration, text);
        else if (owned) u.owner = loc;
    }
    if (t->kind == TypeKind::Array && t->count == Type::unknown_count) {
        u32 count = 0;
        for (Ann a : {Ann::CountedBy, Ann::CountedByOrNull, Ann::SizedBy, Ann::SizedByOrNull})
            for (const StrictLevel* l : {d ? &d->type.array : nullptr, d && !d->type.levels.empty() ? &d->type.levels[0] : nullptr})
                if (const StrictNote* n = l ? l->get(a) : nullptr)
                    count = n->args.size() == 1 && n->args[0].kind == Tok::Ident ? n->args[0].sym : ~0u;
        for (const LexResult::StrictRec& r : lx_.strict_recs)
            if (r.at + 8 > pos_ && r.at <= pos_ + 1 && r.args.size() > 2 && r.args[0].kind == Tok::Ident
                && plain(interner().name(r.args[0].sym)) == "counted_by" && r.args[2].kind == Tok::Ident)
                count = r.args[2].sym;
        strict_ban().flexible[sd] = {name, count};
    }
    const StrictLevel* on = strict_ann(sd);
    const bool tagged = sd->is_union && on && on->has(Ann::TaggedBy);
    const StrictNote* when = d ? d->own.get(Ann::When) : nullptr;
    if (when && !tagged)
        strict_error(when->loc, SafeC::TrustedPromise, "'_When' does nothing here: it goes on a member of a '_Tagged_by' union");
    if (!when && tagged)
        strict_error(loc, SafeC::UnionDeclaration,
                     "member '{}' of a tagged union does not say when it is live: add '_When(VALUE)' with the tag values for which it "
                   "holds data", String(interner().name(name)));
}

// Once a struct is complete, the tags of the unions in it.
void Parser::strict_tags(const StrictTables::Frame& f) {
    if (!strict_rules) return;
    if (soft_depth) return;
    for (auto& [members, note] : f.tags) {
        // At the member of this type, or at the tag of a union with no name.
        auto member = find_if(f.names, [&](const auto& x) { return x.second->ty->sd == members; });
        const SrcLoc at = member == f.names.end() ? note->loc : member->second->loc;
        if (!diag_line_in_system_header(at.line) && !strict_plain(members))
            strict_error(at, SafeC::UnionDeclaration,
                         "this union holds pointers or a bool, and following its tag is not checked: use a struct with one field per member and "
                         "leave the others null");
        if (note->exprs.empty() || note->exprs[0]->kind != ExprKind::Var) continue; // reported already
        const Var* tag = note->exprs[0]->var;
        const auto [in, field] = strict_field_of(tag);
        const String name(interner().name(tag->name));
        if (!in) {
            strict_error(note->loc, SafeC::UnionDeclaration, "the struct has no field '{}' for the union's tag: name the field that holds it", name);
            continue;
        }
        if (!tag->ty->is_integer())
            strict_error(tag->loc, SafeC::UnionDeclaration,
                         "the tag '{}' must be an integer or enum field, so its value can say which member is live", name);
        StrictBan::Tag t{in, field, members, {}};
        auto fs = strict_.fields.find(members);
        if (fs != strict_.fields.end())
            for (const Field& m : members->fields) {
                auto it = fs->second.find(m.name);
                const StrictNote* when = it == fs->second.end() ? nullptr : it->second->own.get(Ann::When);
                for (const Expr* e : when ? when->exprs : Vec<Expr*>()) {
                    i64 v;
                    if (!constant_int(const_cast<Expr*>(e), &v)) continue;
                    for (auto& [w, other] : t.values)
                        if (w == v && other != m.name)
                            strict_error(when->loc, SafeC::UnionDeclaration,
                                         "tag value {} is claimed by both '{}' and '{}': each value must name one live member",
                                         v, String(interner().name(other)), String(interner().name(m.name)));
                    t.values.push_back({v, m.name});
                }
            }
        strict_ban().tags.push_back(std::move(t));
    }
}

// A switch on a union's tag handles every value the tag can have.
void Parser::strict_switch(const Stmt* s) {
    const Expr* e = s->expr;
    while (e && e->kind == ExprKind::Cast) e = e->a;
    if (!strict_ban_ || !e || e->kind != ExprKind::Member || !e->a->ty->is_struct()) return;
    for (const StrictBan::Tag& t : strict_ban_->tags) {
        if (t.in != e->a->ty->sd) continue;
        const Field* tag = nullptr;
        for (const Field& f : t.in->fields)
            if (f.name == t.field && f.offset == u32(e->ival)) tag = &f;
        if (!tag) continue;
        Vec<Pair<i64, String>> need;
        if (const Vec<Pair<u32, i64>>* all = enum_scope(Types::unqual(tag->ty)))
            for (auto [sym, v] : *all) need.push_back({v, String(interner().name(sym))});
        for (auto [v, m] : t.values)
            if (std::ranges::none_of(need, [&](const auto& n) { return n.first == v; })) need.push_back({v, std::to_string(v)});
        for (const Stmt* c : s->list())
            if (c->is_default) return;
        for (auto& [v, name] : need)
            if (std::ranges::none_of(s->list(), [&](const Stmt* c) { return c->case_value <= v && v <= c->case_hi(); }))
                strict_error(s->loc, SafeC::UnionMember,
                             "this switch on '{}' does not handle {}, a tag value of the union it describes: add 'case {}:' or 'default:'",
                             String(interner().name(t.field)), name, name);
    }
}

void Parser::strict_ban_end() {
    if (!strict_rules) return;
    strict_builtins();
    if (!strict_ban_) return;
    for (auto& [n, loc] : strict_ban_->owners) {
        const Entry* e = n->args.empty() ? nullptr : lookup(n->args[0].sym);
        if (!e || e->kind != EntryKind::Func)
            strict_error(loc, SafeC::TrustedPromise,
                         "'_Owned_by({})' names a function that is not declared: name the function that frees this", n->text);
    }
}

// ---- Conversions between pointers

// Whether values of this type hold no pointers and no other type whose bytes
// can't be just anything, at any depth.
bool Parser::strict_plain(const StructDef* sd, bool void_is) const {
    return none_of(sd->fields, [&](const Field& f) { return !strict_plain(f.ty, void_is) || strict_terminated(sd, f); });
}
// Whether one of the elements of this array is its terminator, so they can't be just anything.
bool Parser::strict_terminated(const StructDef* sd, const Field& f) const {
    const StrictDecl* d = f.ty->kind == TypeKind::Array ? strict_ann(sd, f) : nullptr;
    return d && (d->type.array.has(Ann::NullTerminated) || d->type.array.has(Ann::TerminatedBy));
}
bool Parser::strict_plain(const Type* t, bool void_is) const {
    switch (t->kind) {
        case TypeKind::Void: return void_is;
        case TypeKind::Bool: return false;
        case TypeKind::Array: return strict_plain(t->base, void_is);
        case TypeKind::Struct: return t->sd && t->sd->complete && strict_plain(t->sd, void_is);
        default: return t->is_arith() && (!t->bitw || t->bitw % 8 == 0);
    }
}

// The types memory of type t is read as, for C's aliasing rule (C23 6.5.1p7):
// scalars with the sign dropped, and structs, since two structs with the same
// fields also count as different memory. Characters may read anything, so they
// are left out.
void Parser::strict_reads(const Type* t, Vec<const void*>& out) const {
    while (t->kind == TypeKind::Array) t = t->base;
    auto add = [&](const void* k) {
        if (!contains(out, k)) out.push_back(k);
    };
    if (t->kind == TypeKind::Struct && t->sd) {
        Vec<const void*> fields;
        for (const Field& f : t->sd->fields) strict_reads(f.ty, fields);
        for (const void* k : fields) add(k);
        if (!fields.empty() && !t->sd->is_union) add(t->sd);
        return;
    }
    if (t->is_integer() && t->size == 1 && t->kind != TypeKind::Bool) return;
    if (t->is_arith()) {
        const u32 kind = t->is_integer() && t->kind != TypeKind::Bool ? (u32(t->kind) | 1) : u32(t->kind);
        static_assert(u32(TypeKind::Int) % 2 == 0 && u32(TypeKind::UInt) == u32(TypeKind::Int) + 1);
        const bool long_long = t->alt && (t->kind == TypeKind::Long || t->kind == TypeKind::ULong);
        static const char keys[64][2] = {};
        return add(&keys[kind][long_long]);
    }
    add(Types::unqual(const_cast<Type*>(t)));
}

// Whether memory used as 'from' may also be used as 'to'. A struct can be read as the one type all its fields have.
bool Parser::strict_may_alias(const Type* from, const Type* to) const {
    Vec<const void*> a, b;
    strict_reads(from, a), strict_reads(to, b);
    if (b.empty()) return true;
    while (from->kind == TypeKind::Array) from = from->base;
    if (from->sd) std::erase(a, static_cast<const void*>(from->sd));
    return a.size() == b.size() && std::ranges::all_of(a, [&](const void* k) { return contains(b, k); });
}

// C23: a struct defined again with the same contents is the same type. Only when every field is annotated the same too.
bool Parser::strict_same_struct(const Type* a, const Type* b) {
    // Two unnamed structs written alike are two types.
    if (a->sd && interner().name(a->sd->name).starts_with("__anon")) return false;
    if (c_before_c23 || a->kind != TypeKind::Struct || b->kind != TypeKind::Struct || !a->sd || !b->sd) return false;
    const usize x = a->sd->def_pos, y = b->sd->def_pos;
    if (!a->sd->name || a->sd->name != b->sd->name || a->sd->is_union != b->sd->is_union || !x || !y) return false;
    return closer(x) - x == closer(y) - y && tu_first_difference(x, y) == SIZE_MAX && strict_same_body(min(x, y), max(x, y));
}

// The type of the union member e is, or is inside of ('u.a.x', 'u.a[1]'), when
// another member of that union has a type C doesn't let read the same memory.
const Type* Parser::strict_union_member(const Expr* e, const StructDef** in) const {
    for (;;) {
        if (e->kind == ExprKind::Deref) {
            // An index into an array member: the array decayed to its address.
            const Expr* p = e->a;
            while (p->kind == ExprKind::Cast || p->kind == ExprKind::Add || p->kind == ExprKind::Sub) p = p->a;
            if (p->kind != ExprKind::AddrOf || p->a->ty->kind != TypeKind::Array) return nullptr;
            e = p->a;
            continue;
        }
        if (e->kind != ExprKind::Member) return nullptr;
        if (const StructDef* u = e->a->ty->is_struct() ? e->a->ty->sd : nullptr) {
            // The fields of an unnamed union are listed in the struct around it, each at its own offset.
            const Field* f = nullptr;
            for (const Field& x : u->fields)
                if ((u->is_union || x.in_union) && x.offset == u32(e->ival) && x.ty == Types::unqual(e->ty)) f = &x;
            for (const Field& o : u->fields)
                if (f && (u->is_union || (o.in_union && o.anon_of == f->anon_of)) && !same_type(o.ty, f->ty)
                    && !strict_may_alias(o.ty, f->ty) && !strict_may_alias(f->ty, o.ty)) {
                    *in = u;
                    return f->ty;
                }
        }
        e = e->a;
    }
}

// A function's address is a number in the tree.
const Func* Parser::strict_named(const Expr* e) const {
    while (e->kind == ExprKind::Cast && e->a->ty->is_ptr()) e = e->a;
    if (e->kind == ExprKind::FuncRef) return e->fn;
    if (e->kind != ExprKind::Int || e->ty->kind != TypeKind::Ptr || e->ty->base->kind != TypeKind::Func) return nullptr;
    const u64 k = u64(e->ival) - u64(first_func_id);
    return k < func_by_id_.size() ? func_by_id_[usize(k)] : nullptr;
}

Parser::StrictPlace Parser::strict_place(const Expr* e) const {
    int shift = 0;
    for (;;) {
        const StrictType* t = nullptr;
        if (auto it = strict_.casts.find(e); it != strict_.casts.end()) t = &it->second->type;
        else switch (e->kind) {
            case ExprKind::Var:
                if (const StrictDecl* d = strict_ann(e->var)) t = &d->type;
                break;
            case ExprKind::FuncRef:
            case ExprKind::Int:
                if (const Func* f = strict_named(e))
                    if (const StrictDecl* d = strict_ann(f)) t = &d->type;
                break;
            case ExprKind::Member:
                if (const StructDef* sd = e->a->ty->is_struct() ? e->a->ty->sd : nullptr)
                    for (const Field& f : sd->fields)
                        if (f.offset == u32(e->ival) && f.ty == Types::unqual(e->ty))
                            if (const StrictDecl* d = strict_ann(sd, f)) t = &d->type;
                break;
            case ExprKind::Call:
                if (e->fn) t = strict_return(e->fn);
                else if (e->a)
                    if (StrictPlace p = strict_place(e->a); p.t && p.t->fn) t = &p.t->fn->ret;
                break;
            case ExprKind::Deref: ++shift, e = e->a; continue;
            case ExprKind::AddrOf: --shift, e = e->a; continue;
            case ExprKind::Cast:
            case ExprKind::Add:
            case ExprKind::Sub:
            case ExprKind::Assign:
                if (!e->a || (e->kind == ExprKind::Cast && !e->a->ty->is_ptr() && e->a->ty->kind != TypeKind::Array && e->a->ty->kind != TypeKind::Func))
                    return {};
                e = e->a;
                continue;
            // The second side of a conditional has to say what the first says: check() compares them.
            case ExprKind::Cond: e = null_ptr_const(e->b) ? e->c : e->b; continue;
            case ExprKind::Comma: e = e->b; continue;
            case ExprKind::StmtExpr: e = e->a; continue;
            default: break;
        }
        return {t, shift};
    }
}
void Parser::strict_temp(const Var* t, const Expr* from) {
    const StrictPlace p = strict_place(from);
    if (!p.t || p.level < 0 || usize(p.level) > p.t->levels.size()) return;
    auto* d = arena().make<StrictDecl>();
    d->type = *p.t, d->name = t->name, d->loc = t->loc;
    d->type.levels.erase(d->type.levels.begin(), d->type.levels.begin() + p.level);
    strict_.vars[t] = d;
}
const StrictFn* Parser::strict_called(const Expr* call) const {
    if (!call->fn) return nullptr;
    if (call->fn->dispatcher) {
        const StrictPlace p = strict_place(call->args()[call->fn->fp_id]);
        return p.t ? p.t->fn : nullptr;
    }
    const StrictDecl* d = strict_ann(call->fn);
    return d ? d->type.fn : nullptr;
}

// Whether this pointer is only known to point at one element: a parameter, field, global or result with no bounds written.
// A local variable carries the bounds of what it was set from.
bool Parser::strict_single(const Expr* e) const {
    while (e->kind == ExprKind::Cast) e = e->a;
    if (!e->ty->is_ptr()) return false;
    bool holds = e->kind == ExprKind::Member || e->kind == ExprKind::Call
        || (e->kind == ExprKind::Var && (e->var->global || strict_param_index(e->var) >= 0 || (fn_ && contains(fn_->params, e->var))));
    if (!holds) return false;
    StrictPlace p = strict_place(e);
    if (!p.t || p.level < 0 || usize(p.level) >= p.t->levels.size()) return true;
    const StrictLevel& l = p.t->levels[usize(p.level)];
    for (Ann a : {Ann::Indexable, Ann::BidiIndexable, Ann::UnsafeIndexable, Ann::CountedBy, Ann::CountedByOrNull, Ann::SizedBy,
                  Ann::SizedByOrNull, Ann::EndedBy, Ann::NullTerminated, Ann::TerminatedBy})
        if (l.has(a)) return false;
    return true;
}

static StringView name_of(const Func* f) { return interner().name(f->name); }

// What the pointer an argument was made from points to; an array counts as its elements.
static Type* original_pointee(const Expr* e) {
    while (e->kind == ExprKind::Cast && (e->a->ty->is_ptr() || e->a->ty->kind == TypeKind::Array)) e = e->a;
    if (!e->ty->is_ptr() && e->ty->kind != TypeKind::Array) return nullptr;
    Type* t = Types::unqual(e->ty->base);
    while (t->kind == TypeKind::Array) t = Types::unqual(t->base);
    return t;
}

static bool writes_void(const Type* t) {
    return t->kind == TypeKind::Ptr && t->base->kind == TypeKind::Void && !t->const_pointee && !(t->pcv & Type::cv_const);
}

// Whether 'to' is a pointer to a plain object where this one's is '_Atomic', so accesses through it race with the others.
static bool strict_drops_atomic(const Expr* e, const Type* to) {
    auto element = [](const Type* t) {
        for (t = t->base; t->kind == TypeKind::Array;) t = t->base;
        return t;
    };
    if (!to->is_ptr() || (!e->ty->is_ptr() && e->ty->kind != TypeKind::Array)) return false;
    const Type *from = element(e->ty), *now = element(to);
    return from->atomic && !now->atomic;
}
static const char* const strict_atomic_text = "a pointer to an '_Atomic' object used as a plain pointer makes accesses other threads race with: keep "
                                              "the '_Atomic' type, and assign it";

static bool is_volatile(const Expr* e) { return obj_vol(e) || e->ty->vol || (e->ty->cv & Type::cv_volatile); }

// An atomic operation reads and writes this argument as a plain variable.
void Parser::strict_plain_argument(const Expr* e, SrcLoc loc) {
    if (in_runtime() || soft_depth || !e->ty->is_ptr() || !strict_drops_atomic(e, e->ty->atomic ? e->ty : ptr(void_type)) || !strict_refuses(loc)) return;
    strict_error(loc, SafeC::AtomicBypassed, strict_atomic_text);
}

// Whether what a library function returns points to memory that must not change, which C's headers can't say of 'strchr' and
// don't say of 'getenv'. Such a call has a pointer to 'const' as its type.
bool Parser::strict_returns_const(const Func* f, const Vec<Expr*>& args) {
    if (cxx() || in_runtime() || !f->ty->base->is_ptr() || strict_own().mine(f)) return false;
    const Libc::Fn* k = Libc::find(name_of(f));
    if (k && (k->facts & Libc::SharedText)) return true;
    // What these find is in what they were given to search.
    const usize i = !k ? args.size() : k->own == OwnLib::InsideFirst ? 0 : k->own == OwnLib::InsideSecond ? 1 : args.size();
    if (i >= args.size()) return false;
    const Expr* a = args[i];
    const Type* last = nullptr;
    for (;; a = a->a) {
        if (a->ty->is_ptr()) last = a->ty;
        if (a->kind != ExprKind::Cast || !(a->a->ty->is_ptr() || a->a->ty->kind == TypeKind::Array)) break;
    }
    if (a->kind == ExprKind::Str || string_literal_type(a)) return true;
    if (a->kind == ExprKind::AddrOf || a->ty->kind == TypeKind::Array) return c_const_obj(a->kind == ExprKind::AddrOf ? a->a : a);
    return last && (last->const_pointee || (last->pcv & Type::cv_const));
}

bool Parser::strict_convert(Expr* e, Type* to, SrcLoc loc, bool written) {
    if (e->ty->is_float() && to->is_integer()) {
        const Expr* c = e;
        f64 sign = 1;
        for (; c->kind == ExprKind::Neg || (c->kind == ExprKind::Cast && c->a->ty->is_float()); c = c->a)
            if (c->kind == ExprKind::Neg) sign = -sign;
        if (!written && c->kind == ExprKind::Float && to->kind != TypeKind::Bool && to->size <= 8) {
            const int bits = int(to->size) * 8;
            const f64 v = std::trunc(sign * c->fval), top = std::ldexp(1.0, to->is_unsigned() ? bits : bits - 1);
            if (!(v < top && v >= (to->is_unsigned() ? 0 : -top)))
                strict_refuse(loc, SafeC::UndefinedArithmetic,
                              "this constant is outside the range of the integer type it is converted to, which is undefined: use a constant that fits");
        }
        return true;
    }
    if (soft_depth || in_runtime() || to->kind != TypeKind::Ptr || to->mem_of || to->nullp || e->kind == ExprKind::InitList) return false;
    const Expr* src = e;
    while (src->kind == ExprKind::Cast && src->ty == e->ty && src->a->ty == e->ty) src = src->a;
    Type* from = e->ty;
    if (e->kind == ExprKind::FuncRef) from = ptr(visible_func_type(e->fn));
    else if (from->kind == TypeKind::Func || from->kind == TypeKind::Array) from = ptr(from->kind == TypeKind::Func ? from : from->base);
    auto refuse = [&](SafeC code, const String& text) {
        if (strict_refuses(loc)) strict_error(loc, code, "{}", text);
        return true;
    };
    Type* tb = Types::unqual(to->base);
    if (from->is_integer()) {
        i64 v;
        if (!written || tb->kind == TypeKind::Void || (constant_int(e, &v) && v == 0)) return false;
        return refuse(SafeC::PointerCast,
                      "converting '" + Types::display(from) + "' to '" + Types::display(to) + "' makes up an address, and nothing checks what is "
                      "there: keep the pointer the address came from");
    }
    if (from->kind != TypeKind::Ptr || from->nullp || from->mem_of) return false;
    Type* fb = Types::unqual(from->base);

    // An address the target type's reads and writes can't use.
    const Expr* p = src;
    while ((p->kind == ExprKind::Add || p->kind == ExprKind::Sub || p->kind == ExprKind::Cast) && p->a->ty->is_ptr()) p = p->a;
    const Expr* at = p->kind == ExprKind::AddrOf ? p->a : p->ty->kind == TypeKind::Array ? p : nullptr;
    if (at && at->kind == ExprKind::Member) {
        const StructDef* packed = nullptr;
        for (const Expr* m = at; m->kind == ExprKind::Member; m = m->a) {
            const StructDef* sd = m->a->ty->is_struct() ? m->a->ty->sd : nullptr;
            if (!sd) break;
            bool own = false;
            for (const Field& f : sd->fields) own |= f.offset == u32(m->ival) && f.packed_align;
            if (sd->packed_layout || sd->pragma_pack || own) packed = sd;
        }
        if (packed && tb->kind != TypeKind::Void && tb->kind != TypeKind::Func && tb->align > 1)
            return refuse(SafeC::Misaligned,
                          "the address of a field of the packed '" + String(interner().name(packed->name)) + "' may not be aligned for '"
                          + Types::display(to) + "': copy the field to a variable and pass that one's address");
        const StructDef* u = nullptr;
        if (const Type* m = tb->kind != TypeKind::Void ? strict_union_member(at, &u) : nullptr)
            return refuse(SafeC::PointerCast,
                          "this address is of a member ('" + Types::display(m) + "') of a union whose members have different types, and the "
                          "compiler takes pointers to them as never pointing at the same memory: copy the member to a variable");
    }

    const bool string = !cxx() && string_literal_type(src);
    const bool from_const = from->const_pointee || (from->pcv & Type::cv_const) || string || (at && c_const_obj(at));
    if (from_const && !(to->const_pointee || (to->pcv & Type::cv_const)) && tb->kind != TypeKind::Func)
        return refuse(SafeC::ConstRemoved,
                      "this removes 'const' from the memory pointed to, which must not change: make the new pointer point to const, or "
                      "copy the data");

    const Expr* bare = src;
    while (bare->kind == ExprKind::Cast && bare->a->ty->is_ptr()) bare = bare->a;
    if (const Func* named = strict_named(bare))
        if (const StrictDecl* d = strict_ann(named); d && d->own.has(Ann::Pre))
            return refuse(SafeC::NotProven,
                          "'" + String(name_of(named)) + "' has a '_Pre', which a call through a pointer would not prove: point to a "
                          "function without one that checks the condition itself");

    // In a body, StrictBody knows where an unwritten 'void *' goes: 'free' may be given one.
    if ((tb->kind != TypeKind::Void || written || !fn_) && strict_drops_atomic(src, to) && !strict_.forges.contains(src))
        return refuse(SafeC::AtomicBypassed, strict_atomic_text);
    if (tb->kind == TypeKind::Void) {
        // In a body, StrictBody knows whether it is only for one call.
        if (!fn_ && !(to->const_pointee || (to->pcv & Type::cv_const)) && fb->kind != TypeKind::Func && !strict_plain(fb, true)
            && !null_ptr_const(src))
            return refuse(SafeC::PointerCast,
                          "'" + Types::display(fb) + "' holds pointers, and as a 'void *' kept here nothing would stop its bytes from being "
                          "overwritten: keep the typed pointer, or use 'const void *'");
        return false;
    }
    if (null_ptr_const(src)) return false;
    // FTLC's own headers define FILE. A header that declares it another way, as an incomplete struct, means the same one.
    auto library = [](const Type* a, const Type* b) {
        return a->kind == TypeKind::Struct && b->kind == TypeKind::Struct && interner().name(a->sd->name) == "__ftl_FILE"
            && (!b->sd->complete || interner().name(b->sd->name) == "FILE");
    };
    if (library(fb, tb) || library(tb, fb)) return true;
    // In a body, StrictBody has the annotations of what is set.
    if (!written && (!fn_ || static_init_) && fb->kind == TypeKind::Func && tb->kind == TypeKind::Func && strict_.last_var
        && same_type(strict_.last_var->ty, to) && strict_refuses(loc))
        strict_fn_convert(strict_ann(strict_.last_var) ? &strict_ann(strict_.last_var)->type : nullptr, src);
    const String how = "converting '" + Types::display(from) + "' to '" + Types::display(to) + "'";
    if (fb->kind == TypeKind::Func && tb->kind == TypeKind::Func) {
        // A cast is the only way past the compiler's own check of the two types.
        if (written && !c_types_compatible(fb, tb))
            return refuse(SafeC::PointerCast,
                          how + " can treat memory as the wrong type: write the function with the parameters and result the pointer's type has");
        if (written && !cxx() && strict_cast_to_noreturn(loc))
            if (const Func* g = strict_named(bare); !g || !(g->attrs & FnAttr::NoReturn))
                return refuse(SafeC::FunctionType,
                              "this function may return, and code that calls it through a 'noreturn' type would run on into whatever comes next: "
                              "point to a function declared 'noreturn'");
        return false;
    }

    if (fb->kind == TypeKind::Void) {
        SafeC rule = SafeC::PointerCast;
        const String wrong = how + " can treat memory as the wrong type: keep the typed pointer instead of 'void *'";
        const bool plain_to = strict_plain(tb);
        String why;
        // Fresh memory has no type yet. It is zeroed, so pointers in it are null, except where the library function doesn't do that.
        auto fresh = [&](auto& self, const Expr* x) -> bool {
            while (x->kind == ExprKind::Cast && x->a->ty->is_ptr()) x = x->a;
            if (null_ptr_const(x) || strict_.forges.contains(x)) return true;
            if (x->kind == ExprKind::Cond) return self(self, x->b) && self(self, x->c);
            if (x->kind == ExprKind::Comma) return self(self, x->b);
            if (x->kind != ExprKind::Call || !x->fn) return false;
            StringView n = name_of(x->fn);
            const StrictBan::Promises* pr = nullptr;
            if (strict_ban_)
                if (auto it = strict_ban_->promises.find(x->fn); it != strict_ban_->promises.end()) pr = &it->second;
            if (pr && (pr->bits & PromAllocAlign)) {
                // The block is only as aligned as the call asks.
                i64 v = 0;
                usize k = usize(max(pr->align_param, 1)) - 1;
                if (k >= x->args().size() || !constant_int(x->args()[k], &v) || v < i64(tb->align))
                    return rule = SafeC::Misaligned, why = "this memory may not be aligned for '" + Types::display(tb) + "', which needs " + std::to_string(tb->align)
                               + " bytes: pass '_Alignof(" + Types::display(tb) + ")' as the alignment",
                           false;
            }
            if (tb->align > 16 && !(pr && (pr->bits & PromAllocAlign)) && n != "aligned_alloc")
                return rule = SafeC::Misaligned, why = "'" + Types::display(tb) + "' needs more alignment than 'malloc' gives, so this pointer may be misaligned: use "
                             "'aligned_alloc'", false;
            const bool holds = !plain_to;
            if (n == "malloc" || n == "calloc") return true;
            if (n == "aligned_alloc" || n == "realloc" || n == "reallocarray") {
                if (n != "aligned_alloc" && !x->args().empty() && !null_ptr_const(x->args()[0])) {
                    const Expr* old = x->args()[0];
                    while (old->kind == ExprKind::Cast && old->a->ty->is_ptr()) old = old->a;
                    Type* ob = old->ty->is_ptr() ? Types::unqual(old->ty->base) : nullptr;
                    if (!ob || !same_type(ob, tb)) return false;
                }
                if (holds)
                    rule = SafeC::NotZeroed, why = "'" + Types::display(tb) + "' holds pointers, and the memory '" + String(n) + "' " + (n == "aligned_alloc" ? "returns" : "adds")
                        + " is not zeroed: use 'calloc', and copy the elements one by one";
                return !holds;
            }
            return pr && (pr->bits & PromAllocSize);
        };
        if (fresh(fresh, src)) return true;
        if (why.empty() && strict_callback_cast(bare, to, loc, wrong)) return true;
        return refuse(rule, why.empty() ? wrong : why);
    }

    // Identical types, with nullability counted at every pointer inside.
    auto same = [&](auto& self, Type* a, Type* b) -> bool {
        a = Types::unqual(a), b = Types::unqual(b);
        if (a == b) return true;
        if (a->kind == TypeKind::Ptr && b->kind == TypeKind::Ptr)
            return a->pcv == b->pcv && a->const_pointee == b->const_pointee && self(self, a->base, b->base);
        return c_types_compatible(a, b) || strict_same_struct(a, b);
    };
    if (same(same, fb, tb)) {
        if (written && fb->kind == TypeKind::Ptr) {
            const StrictPlace was = strict_place(src);
            const StrictType* now = strict_.last_cast ? &strict_.last_cast->type : nullptr;
            auto nullable = [](const StrictType* t, int k) { return t && k >= 0 && usize(k) < t->levels.size() && t->levels[usize(k)].has(Ann::Nullable); };
            int depth = 1;
            for (Type* t = fb; t->kind == TypeKind::Ptr; t = t->base, ++depth)
                if (nullable(was.t, was.level + depth) != nullable(now, depth))
                    return refuse(SafeC::PointerCast,
                                  how + " can treat memory as the wrong type, since only one of them says the pointer inside may be null: use "
                                  "the same nullability on both");
        }
        return !cxx() && fb != tb;
    }
    if (!strict_plain(fb) || !strict_plain(tb))
        return refuse(SafeC::PointerCast,
                      how + " can treat memory as the wrong type: use the type the memory was made with, or copy the fields you need");
    if (tb->align > fb->align || (tb->size > fb->size && strict_single(src)))
        return refuse(SafeC::Misaligned,
                      how + " can treat memory as the wrong type, because the new type is larger or needs stricter alignment: copy the bytes "
                      "with memcpy into a variable of the new type");
    if (!strict_may_alias(fb, tb)) {
        // The C library's functions are compiled apart from the caller, so nothing is assumed about their accesses:
        // 'bind(s, (struct sockaddr *)&in, sizeof in)'.
        if (written && loc.line == toks_[pos_ - 1].line)
            for (usize k = pos_, d = 0; k-- > user_start_ + 1;) {
                Tok kd = toks_[k].kind;
                if (closes(kd)) ++d;
                else if (opens(kd) && d) --d;
                else if (kd == Tok::Semi || kd == Tok::LBrace) break;
                else if (kd == Tok::LParen && toks_[k - 1].kind == Tok::Ident) {
                    const Entry* f = lookup(toks_[k - 1].sym);
                    if (f && f->kind == EntryKind::Func && diag_line_in_system_header(static_cast<Func*>(f->p)->loc.line)) return true;
                    break;
                }
            }
        return refuse(SafeC::PointerCast,
                      "the compiler takes '" + Types::display(fb) + "' and '" + Types::display(tb) + "' pointers as never pointing to the same "
                      "memory, so a read through one can miss a write through the other: copy the value into a variable of the new type");
    }
    return false;
}

bool Parser::strict_mentions_field(const Expr* e, u32 field) const {
    if (!e) return false;
    if (e->kind == ExprKind::Var) return strict_field_of(e->var).second == field;
    return strict_mentions_field(e->a, field) || strict_mentions_field(e->b, field);
}

// Whether the cast whose '(' is at loc names a typedef declared 'noreturn'.
bool Parser::strict_cast_to_noreturn(SrcLoc loc) {
    StrictBan& ban = strict_ban();
    if (!exchange(ban.noreturn_read, true))
        for (const LexResult::StrictRec& r : lx_.strict_recs) {
            if (r.args.empty() || r.args[0].kind != Tok::Ident || plain(interner().name(r.args[0].sym)) != "noreturn") continue;
            usize k = min<usize>(r.at, toks_.size());
            u32 name = 0;
            while (k-- > user_start_ && toks_[k].kind != Tok::Semi && toks_[k].kind != Tok::RBrace) {
                if (toks_[k].kind == Tok::Ident && (toks_[k + 1].kind == Tok::LParen || (toks_[k + 1].kind == Tok::RParen && toks_[k - 1].kind == Tok::Star)))
                    name = toks_[k].sym;
                if (toks_[k].kind == Tok::KwTypedef && name) ban.noreturn.push_back(name);
            }
        }
    if (ban.noreturn.empty()) return false;
    usize k = pos_;
    while (k-- > user_start_)
        if (toks_[k].line == loc.line && toks_[k].col == loc.col) break;
    for (int d = 0; ++k < pos_ && d >= 0;) {
        if (toks_[k].kind == Tok::Ident && contains(ban.noreturn, toks_[k].sym)) return true;
        d += (toks_[k].kind == Tok::LParen) - (toks_[k].kind == Tok::RParen);
    }
    return false;
}

// A call through a pointer knows only the pointer's type, so a function may be
// stored only in one that makes the same promises.
void Parser::strict_fn_convert(const StrictType* to, const Expr* e) {
    while (e->kind == ExprKind::Cast && !strict_.casts.contains(e)) e = e->a;
    if (e->kind == ExprKind::Cond) return strict_fn_convert(to, e->b), strict_fn_convert(to, e->c);
    if (e->kind == ExprKind::Comma) return strict_fn_convert(to, e->b);
    if (e->kind == ExprKind::StmtExpr) return strict_fn_convert(to, e->a);
    const Type* t = e->kind == ExprKind::FuncRef ? e->fn->ty : e->ty->kind == TypeKind::Ptr ? e->ty->base : e->ty;
    if (t->kind != TypeKind::Func || null_ptr_const(e)) return;
    if (const Func* f = cxx() ? nullptr : strict_named(e)) {
        const StrictDecl* d = strict_ann(f);
        const StringView n = name_of(f);
        bool named = d && (d->own.has(Ann::Requires) || d->own.has(Ann::Acquires) || d->own.has(Ann::Releases));
        if ((f->runtime || diag_line_in_system_header(f->loc.line)) && !one_of(n, {"malloc", "calloc", "free", "realloc"}))
            named |= t->variadic || one_of(n, {"longjmp", "_longjmp", "siglongjmp", "setjmp", "_setjmp"})
                || std::ranges::any_of(t->params, [](const Type* p) { return p->is_ptr(); });
        if (named)
            return strict_error(e->loc, SafeC::UncheckedCall,
                                "'{}' is checked only when it is called by name: call it inside a function of your own and use that one's "
                                "address", String(n));
    }
    const StrictPlace p = strict_place(e);
    static const StrictFn none;
    const StrictFn &src = p.t && p.t->fn ? *p.t->fn : none, &dst = to && to->fn ? *to->fn : none;
    static const StrictType bare;
    auto nullable = [](const StrictType& x) { return !x.levels.empty() && x.levels[0].has(Ann::Nullable); };
    auto kinds = [](const StrictType& x, usize k) {
        u64 set = 0;
        for (Ann a : {Ann::Owned, Ann::OwnedBy, Ann::Static, Ann::Unchecked, Ann::Empties, Ann::InPool, Ann::InPoolOf, Ann::ResetsPool,
                      Ann::CountedBy, Ann::CountedByOrNull, Ann::SizedBy, Ann::SizedByOrNull, Ann::EndedBy, Ann::Indexable, Ann::BidiIndexable,
                      Ann::UnsafeIndexable, Ann::TerminatedBy})
            if (k < x.levels.size()) set |= x.levels[k].set & u64{1} << u32(a);
        return set;
    };
    auto differ = [&](const StrictType& a, const StrictType& b) {
        for (usize k = 0; k < max(a.levels.size(), b.levels.size()); ++k)
            if (kinds(a, k) != kinds(b, k)) return true;
        return false;
    };
    for (usize i = 0; i < t->params.size(); ++i) {
        const StrictType &s = i < src.params.size() ? src.params[i] : bare, &d = i < dst.params.size() ? dst.params[i] : bare;
        if (differ(s, d))
            return strict_error(e->loc, SafeC::FunctionType,
                                "parameter {} of this function has different ownership or bounds annotations than the pointer's type: write the "
                                "same ones on both", i + 1);
        if (t->params[i]->is_ptr() && nullable(d) && !nullable(s))
            return strict_error(e->loc, SafeC::FunctionType,
                                "parameter {} of this function can't be null, but the pointer's type lets a caller pass null: write "
                                "'_Nullable' on the parameter and test it, or remove it from the pointer's type", i + 1);
    }
    if (differ(src.ret, dst.ret))
        return strict_error(e->loc, SafeC::FunctionType,
                            "the result of this function has different ownership or bounds annotations than the pointer's type: write the same "
                            "ones on both");
    if (t->base->is_ptr() && nullable(src.ret) && !nullable(dst.ret))
        strict_error(e->loc, SafeC::FunctionType,
                     "this function may return null, but the pointer's type says its result is never null: write '_Nullable' on the "
                     "result in the pointer's type");
}

void Parser::strict_refuse(SrcLoc loc, SafeC code, const char* text) const {
    if (strict_refuses(loc)) strict_error(loc, code, text);
}

// A value of another type goes somewhere it is kept as a 'void *'.
void Parser::strict_keeps_void(const Type* to, const Expr* v) {
    if (to->kind != TypeKind::Ptr || to->base->kind != TypeKind::Void) return;
    const Expr* top = v;
    while (v->kind == ExprKind::Cast && v->a->ty->is_ptr() && v->ty->base->kind == TypeKind::Void) v = v->a;
    if (v->kind == ExprKind::Cond) return strict_keeps_void(to, v->b), strict_keeps_void(to, v->c);
    if (v->kind == ExprKind::Comma) return strict_keeps_void(to, v->b);
    if (strict_drops_atomic(v, to)) return strict_error(top->loc, SafeC::AtomicBypassed, strict_atomic_text);
    if (!writes_void(to) || !v->ty->is_ptr() || null_ptr_const(v)) return;
    const Type* b = v->ty->base;
    if (b->kind == TypeKind::Void || b->kind == TypeKind::Func || strict_plain(b, true)) return;
    strict_error(top->loc, SafeC::PointerCast,
                 "'{}' holds pointers, and as a 'void *' kept here nothing would stop its bytes from being overwritten: keep the "
                 "typed pointer, use 'const void *', or convert it in the call that needs it", Types::display(b));
}

// Whether two copies of this struct would share state that only its library may free.
bool Parser::strict_nocopy(const Type* t) {
    if (t->kind == TypeKind::Array) return strict_nocopy(t->base);
    if (t->kind != TypeKind::Struct || !t->sd) return false;
    StrictBan& ban = strict_ban();
    if (!exchange(ban.nocopy_read, true))
        for (const LexResult::StrictRec& r : lx_.strict_recs)
            if (r.args.size() > 2 && r.args[0].kind == Tok::Ident && plain(interner().name(r.args[0].sym)) == "annotate"
                && r.args[2].kind == Tok::StrLit && lx_.strings[usize(r.args[2].ival)].starts_with("safec_nocopy")
                && r.at < toks_.size() && toks_[r.at].kind == Tok::Ident)
                ban.nocopy.push_back(toks_[r.at].sym);
    if (t->sd->name && contains(ban.nocopy, t->sd->name)) return true;
    for (const Field& f : t->sd->fields) {
        const StrictDecl* d = strict_ann(t->sd, f);
        if (d && std::ranges::any_of(d->type.levels, [](const StrictLevel& l) { return l.has(Ann::Unchecked); })) return true;
        if (strict_nocopy(f.ty)) return true;
    }
    return false;
}

// ---- Calls

// A struct whose last array is as long as a field of it says.
bool Parser::strict_counts_itself(const Type* t) {
    const auto it = strict_ban().flexible.find(t->sd);
    return it != strict_ban().flexible.end() && it->second.count;
}


void Parser::strict_call(const Func* f, const Vec<Expr*>& args, SrcLoc loc) {
    if (soft_depth || in_runtime() || f->cls) return;
    const StringView n = interner().name(f->name);
    if (n.starts_with("__ftl") || n.find('<') != StringView::npos) return;
    strict_library_call(f, args, loc);
    // Reading the tokens for __unsafe costs more than the rules, so it is asked last.
    auto refuse = [&](const Expr* at, SafeC code, const String& text) {
        const SrcLoc l = at && at->loc.line ? at->loc : loc;
        if (strict_refuses(l)) strict_error(l, code, "{}", text);
    };
    const String name(n);
    // For the program's own functions this runs where the arguments are converted.
    for (usize i = 0; f->runtime && i < args.size() && i < f->ty->params.size(); ++i)
        strict_convert(args[i], f->ty->params[i], args[i]->loc.line ? args[i]->loc : loc, false);
    if (f->ty->noproto && !args.empty())
        return refuse(nullptr, SafeC::FunctionType,
                      "'" + name + "' is declared without its parameters, so nothing checks these arguments: declare it with a prototype");
    if (one_of(n, {"wprintf", "fwprintf", "swprintf", "vwprintf", "vfwprintf", "vswprintf", "wscanf", "fwscanf", "swscanf", "vwscanf",
                   "vfwscanf", "vswscanf"}))
        return refuse(nullptr, SafeC::FormatString,
                      "nothing checks the format of '" + name + "' against its arguments: format into chars with the narrow function");

    if (one_of(n, {"free", "realloc", "reallocf"}) && !args.empty()) {
        const Expr* p = args[0];
        while (p->kind == ExprKind::Cast && p->a->ty->is_ptr()) p = p->a;
        if (p->kind == ExprKind::AddrOf || p->ty->kind == TypeKind::Array || string_literal_type(p))
            return refuse(args[0], SafeC::NotTheOwner,
                          "'" + name + "' is given the address of a variable, which the allocator didn't make: free only what it returned");
    }
    strict_own().any_decl(f, [&](const OwnFnDecl& d) {
        if (d.takes.empty() || usize(d.takes_arg) >= args.size()) return false;
        const Expr* given = args[usize(d.takes_arg)];
        const Expr* p = given;
        while (p->kind == ExprKind::Cast && p->a->ty->is_ptr()) p = p->a;
        if (p->kind != ExprKind::AddrOf && p->ty->kind != TypeKind::Array && !string_literal_type(p)) return false;
        refuse(given, SafeC::NotTheOwner, "'" + name + "' frees what it is given, and this is the address of a variable, which no allocator made");
        return true;
    });
    const auto ps = std::span(f->ty->params).subspan(f->hidden && !f->ty->params.empty()); // no argument is written for a struct result
    for (usize i = 0; n != "free" && i < args.size() && i < ps.size(); ++i)
        if (ps[i]->is_ptr() && ps[i]->base->kind == TypeKind::Void && strict_drops_atomic(args[i], ps[i]))
            refuse(args[i], SafeC::AtomicBypassed, strict_atomic_text);
    // Its count says how long its own array is, so other bytes there would let accesses past the end.
    for (usize i = 0; !one_of(n, {"free", "realloc", "reallocf"}) && i < args.size() && i < ps.size(); ++i) {
        Type* t = ps[i]->is_ptr() && !ps[i]->const_pointee && !(ps[i]->pcv & Type::cv_const) ? original_pointee(args[i]) : nullptr;
        if (t && t->sd && !null_ptr_const(args[i]) && strict_counts_itself(t) && !same_type(Types::unqual(ps[i]->base), t))
            refuse(args[i], SafeC::CountChanged,
                   "'" + Types::display(t) + "' keeps the length of its own array, which '" + name + "' could change: set the length only "
                   "right after the memory is allocated, and copy into the array");
    }
    auto holds = [&](const Expr* e) -> Type* {
        Type* t = original_pointee(e);
        return t && !strict_plain(t, true) && !(t->kind == TypeKind::Struct && !t->sd->complete) ? t : nullptr;
    };
    if (one_of(n, {"qsort", "qsort_r", "qsort_b", "mergesort", "heapsort"}) && args.size() > 2) {
        Type* t = original_pointee(args[0]);
        i64 v;
        if (t && t->kind != TypeKind::Void && t->size && !(constant_int(args[2], &v) && v == i64(t->size)))
            refuse(args[2], SafeC::LengthUnknown,
                   "the element size must be the size of '" + Types::display(t) + "', or the sort mixes or overruns its elements: "
                   "write 'sizeof(" + Types::display(t) + ")'");
    }
    // These free or move whole elements and write no bytes of their own.
    const bool moves = one_of(n, {"free", "realloc", "reallocf", "qsort", "qsort_r", "qsort_b", "mergesort", "heapsort"});
    const bool copies = one_of(n, {"memcpy", "memmove", "mempcpy"}), fills = one_of(n, {"memset", "bzero", "explicit_bzero"});
    // The 'void *' of a function that also takes a callback is what the callback gets.
    const bool callback = strict_own().callback(f)
        || (n != "memcpy" && !strict_own().mine(f)
            && std::ranges::any_of(ps, [](const Type* t) { return t->is_ptr() && t->base->kind == TypeKind::Func; }));
    const bool frees = strict_own().any_decl(f, [](const OwnFnDecl& d) { return !d.takes.empty(); });
    for (usize i = 0; !moves && !frees && !callback && i < args.size() && i < ps.size(); ++i) {
        if (!writes_void(ps[i])) continue;
        Type* t = holds(args[i]);
        if (!t || null_ptr_const(args[i])) continue;
        if (const StrictType* a = strict_param(f, i); a && !a->levels.empty() && a->levels[0].has(Ann::Owned)) continue;
        const String what = "'" + Types::display(t) + "'";
        const usize size_at = n.ends_with("bzero") ? 1 : 2;
        if ((copies || fills) && size_at < args.size() && t->size) {
            auto whole = [&](auto& self, Expr* e) -> bool {
                i64 v;
                if (constant_int(e, &v)) return v % i64(t->size) == 0;
                while (e->kind == ExprKind::Cast && e->a->ty->is_integer()) e = e->a;
                return e->kind == ExprKind::Mul && (self(self, e->a) || self(self, e->b));
            };
            if (!whole(whole, args[size_at])) {
                refuse(args[size_at], SafeC::PointerCast,
                       what + " holds pointers or a bool, so it is copied or cleared only whole: write the size as "
                       "'sizeof(" + Types::display(t) + ")', times a count for an array");
                continue;
            }
        }
        i64 v;
        if (copies && i == 0 && args.size() > 1) {
            Type* from = original_pointee(args[1]);
            if (from && c_types_compatible(from, t)) continue;
            refuse(args[1], SafeC::PointerCast, "copying '" + (from ? Types::display(from) : String("void")) + "' into " + what
                            + ", which holds pointers, can make up a pointer: copy from the same type");
        } else if (fills) {
            if (n != "memset" || (args.size() > 1 && constant_int(args[1], &v) && v == 0)) continue;
            refuse(args[i], SafeC::PointerCast, "filling " + what + ", which holds pointers, can make up a pointer: fill it with 0");
        } else {
            refuse(args[i], SafeC::PointerCast,
                   "'" + name + "' can write any bytes into " + what + ", which holds pointers, and make one up: pass a struct "
                   "without pointers, or give the parameter its real type");
        }
    }

    for (usize i = 0; !moves && i < args.size() && i < ps.size(); ++i) {
        const StrictType* a = ps[i]->is_ptr() ? strict_param(f, i) : nullptr;
        if (!a || a->levels.empty() || !a->levels[0].has(Ann::UnsafeIndexable) || null_ptr_const(args[i])) continue;
        const Expr* e = args[i];
        while (e->kind == ExprKind::Cast && e->a->ty->is_ptr()) e = e->a;
        const StrictPlace from = strict_place(e);
        auto is = [&](Ann x) {
            return from.t && from.level >= 0 && usize(from.level) < from.t->levels.size() && from.t->levels[usize(from.level)].has(x);
        };
        if (is(Ann::UnsafeIndexable)) continue;
        // A C string function stops at the terminator.
        if (n.starts_with("str") && (ps[i]->const_pointee || (ps[i]->pcv & Type::cv_const)) && ps[i]->base->size == 1
            && (is(Ann::NullTerminated) || is(Ann::TerminatedBy) || string_literal_type(e)))
            continue;
        refuse(args[i], SafeC::UncheckedCall,
               "passing this pointer to '" + name + "' drops its bounds, since the parameter is '__unsafe_indexable' and its accesses "
               "are not checked: call a function that takes the length");
    }
}

void Parser::strict_call_pointer(const Expr* fp, const Type* fty, const Vec<Expr*>& args, SrcLoc loc) {
    if (!strict_refuses(loc)) return;
    const StrictPlace callee = strict_place(fp);
    for (usize i = 0; i < args.size() && i < fty->params.size(); ++i) {
        const Type* to = fty->params[i];
        strict_keeps_void(to, args[i]);
        if (to->is_ptr() && to->base->kind == TypeKind::Func)
            strict_fn_convert(callee.t && callee.t->fn && i < callee.t->fn->params.size() ? &callee.t->fn->params[i] : nullptr, args[i]);
    }
}

// Whether a 'va_list' goes on from a function whose callers' arguments were checked, once and unchanged.
bool Parser::strict_va_list(const Expr* fmt) {
    auto own = fn_ ? format_attr_.find(fn_) : format_attr_.end();
    const usize k = own == format_attr_.end() || !(own->second & 0xff) ? 0 : own->second >> 8 & 0xff;
    while (fmt->kind == ExprKind::Cast) fmt = fmt->a;
    if (!k || k > fn_->params.size() || fmt->kind != ExprKind::Var || fmt->var != fn_->params[k - 1]) return false;
    usize open = pos_;
    for (usize j = pos_, d = 0; j-- > user_start_;) {
        const Tok t = toks_[j].kind;
        if (closes(t)) {
            if (t == Tok::RBrace && !d) {
                const usize o = opener(j, user_start_);
                if (o == SIZE_MAX) break;
                j = o;
            }
        } else if (t == Tok::LBrace) open = j;
        else if (t == Tok::Semi && open < pos_ && toks_[j].line < fn_->loc.line) break;
        if (toks_[j].line < fn_->loc.line) break;
    }
    u32 uses = 0;
    for (usize j = open, end = closer(open); j < end; ++j) {
        const Token& t = toks_[j];
        if (t.kind == Tok::KwFor || t.kind == Tok::KwWhile || t.kind == Tok::KwDo || t.kind == Tok::KwGoto) return false;
        if (t.kind != Tok::Ident) continue;
        const StringView n = interner().name(t.sym);
        if ((n.contains("va_end") || n.contains("va_copy")) && j < pos_) return false;
        uses += one_of(n, {"vprintf", "vfprintf", "vsprintf", "vsnprintf", "vdprintf", "vasprintf", "vsyslog"});
        const bool step = toks_[j + 1].kind == Tok::PlusPlus || toks_[j + 1].kind == Tok::MinusMinus || toks_[j - 1].kind == Tok::PlusPlus
            || toks_[j - 1].kind == Tok::MinusMinus || toks_[j + 1].kind == Tok::Assign;
        if (t.sym == fmt->var->name && step) return false;
    }
    return uses <= 1;
}

const char* const Parser::strict_star_text = "'%.*s' reads as many characters as its number says, and nothing checks that this buffer has them: print "
                                     "a string, or write the characters with 'fwrite'";

void Parser::strict_format(const Vec<Expr*>& args, usize fmt, usize first, bool scan, SrcLoc loc) {
    if (fmt >= args.size() || !strict_refuses(loc)) return;
    if (first == SIZE_MAX && !scan && !cxx() && !strict_va_list(args[fmt]))
        return strict_error(loc, SafeC::FormatString,
                            "{}", "nothing checks these arguments against the format: pass them on once, outside any loop and before 'va_end', from a "
                            "function annotated '__attribute__((format(printf, n, m)))' that gives its own format unchanged");
    const Expr* lit = args[fmt];
    auto strip = [](const Expr* e) {
        while (e->a && (e->kind == ExprKind::Cast || (e->kind == ExprKind::AddrOf && e->a->ty->kind == TypeKind::Array))) e = e->a;
        return e;
    };
    auto literal = [&](const Expr* e) {
        e = strip(e);
        if (e->kind == ExprKind::Str) return true;
        // A function annotated with 'format' may pass its own format on: its callers were checked.
        auto own = fn_ ? format_attr_.find(fn_) : format_attr_.end();
        const usize k = own == format_attr_.end() ? 0 : own->second >> 8 & 0xff;
        return k && k <= fn_->params.size() && e->kind == ExprKind::Var && e->var == fn_->params[k - 1] && !e->var->written;
    };
    if (!literal(lit))
        return strict_error(lit->loc.line ? lit->loc : loc, SafeC::FormatString,
                            "{}", "this format is not a string literal, so its conversions can't be checked against the "
                            "arguments: write the format as a literal, and pass text with \"%s\"");
    lit = strip(lit);
    {
        const String code = with_code("", SafeC::FormatString);
        Override forced(diag_forced, Warn::Format);
        Override coded(diag_forced_code, strict_cxx ? nullptr : code.c_str());
        check_format(args, fmt, first, scan);
    }
    if (lit->kind != ExprKind::Str) return;
    const String& f = lx_.strings[usize(lit->ival)];
    usize next = first;
    for (usize i = 0; i < f.size(); ++i) {
        if (f[i] != '%') continue;
        if (++i < f.size() && f[i] == '%') continue;
        if (!scan) {
            bool star = false;
            for (; i < f.size() && !(std::isalpha(u8(f[i])) && !std::strchr("hlLqjzt", f[i])); ++i)
                if (f[i] == '*') star = f[i - 1] == '.', ++next;
            // Its terminator is a whole wide character, which no annotation here describes.
            if (i > 0 && i < f.size() && (f[i] == 'S' || (f[i] == 's' && f[i - 1] == 'l')) && next < args.size() && !as_wide_string_var(const_cast<Expr*>(strip(args[next]))))
                strict_error(args[next]->loc.line ? args[next]->loc : loc, SafeC::FormatString,
                             "{}", "'%ls' reads wide characters until a terminator, and nothing shows this has one: "
                             "convert the text to 'char' first, or write its characters with 'fputwc'");
            if (i < f.size() && f[i] == 's' && next < args.size()) strict_.texts.insert(strip(args[next]));
            const Expr* text = star && i < f.size() && f[i] == 's' && next < args.size() ? args[next] : nullptr;
            ++next;
            if (text && strip(text)->kind != ExprKind::Str) {
                const Expr* from = strip(text);
                const Var* v = from->kind == ExprKind::Var && from->ty->kind == TypeKind::Array ? from->var : nullptr;
                const StrictDecl* d = v ? strict_ann(v) : nullptr;
                if (v && !(d && (d->type.array.has(Ann::NullTerminated) || (!d->type.levels.empty() && d->type.levels[0].has(Ann::NullTerminated)))))
                    strict_error(text->loc.line ? text->loc : loc, SafeC::Terminator, "{}", strict_star_text);
                else strict_.star_texts.insert(from);
            }
            if (i < f.size() && f[i] == 'n')
                strict_error(loc, SafeC::FormatString,
                             "{}", "'%n' writes through an argument and nothing checks where: use the function's result, which is the same count");
            continue;
        }
        const bool skip = i < f.size() && f[i] == '*';
        i += skip;
        i64 width = -1;
        for (; i < f.size() && std::isdigit(u8(f[i])); ++i) width = (width < 0 ? 0 : min<i64>(width, 1 << 24) * 10) + (f[i] - '0');
        while (i < f.size() && std::strchr("hlLqjzt", f[i])) ++i;
        if (i >= f.size()) break;
        const char c = f[i];
        if (c == '[') {
            i += i + 1 < f.size() && f[i + 1] == '^';
            i += i + 1 < f.size() && f[i + 1] == ']';
            while (i + 1 < f.size() && f[i + 1] != ']') ++i;
            ++i;
        }
        if (skip) continue;
        const Expr* a = next < args.size() ? args[next] : nullptr;
        ++next;
        if (c == 'p') strict_error(loc, SafeC::FormatString, "{}", "'%p' makes up a pointer from text: read a number and look the object up");
        const String spec = String("%") + c;
        const bool text = c == 's' || c == 'S' || c == '[';
        if (text && width < 0) {
            strict_error(loc, SafeC::FormatString,
                         "'{}' without a field width writes until the input ends, past the end of the buffer: write the width, one less "
                       "than the buffer's size", spec);
        } else if (a && (text || c == 'c' || c == 'C')) {
            const Expr* to = strip(a);
            const i64 have = to->ty->kind == TypeKind::Array ? to->ty->count : a->kind == ExprKind::AddrOf ? 1 : 0;
            const i64 need = max<i64>(width, 1) + text;
            if (have < need)
                strict_error(a->loc.line ? a->loc : loc, SafeC::FormatString,
                             "'{}' can write {} elements here, and this argument does not show it has them: pass an "
                             "array of at least {}", spec, need, need);
        }
        if (!a || c == 'p') continue;
        const Expr* to = a->kind == ExprKind::AddrOf ? a->a : a;
        const Var* v = to->kind == ExprKind::Var && !to->var->global ? to->var : nullptr;
        const StrictDecl* d = v ? strict_ann(v) : nullptr;
        const bool array = v && v->ty->kind == TypeKind::Array && v->ty->count >= 0 && !(d && !d->type.array.empty());
        if (!array && !(v && a->kind == ExprKind::AddrOf && v->ty->is_arith()))
            strict_error(a->loc.line ? a->loc : loc, SafeC::FormatString,
                         "scanf writes through this pointer unchecked: pass '&variable' of a local number, or the name of a "
                         "local array, and copy it where it belongs after the call");
    }
}

// ---- Values

// A finished list of initializers for one struct, one entry per field.
void Parser::strict_init(const Type* ty, const Expr* list) {
    if (soft_depth || in_runtime()) return;
    auto written = [](const Expr* e) { return e && !(e->kind == ExprKind::InitList && (e->ty == void_type || e->args().empty())); };
    if (const Var* v = strict_.last_var; ty->kind == TypeKind::Array && ty->base->is_ptr() && ty->base->base->kind == TypeKind::Func && v
        && v->ty->kind == TypeKind::Array && same_type(v->ty->base, ty->base) && strict_refuses(list->loc))
        for (const Expr* e : list->args())
            if (written(e)) strict_fn_convert(strict_ann(v) ? &strict_ann(v)->type : nullptr, e);
    if (!ty->is_struct() || !ty->sd) return;
    auto at = [&](const Expr* e) {
        while (e && !e->loc.line && e->kind == ExprKind::InitList && !e->args().empty()) e = e->args()[0];
        return e && e->loc.line ? e->loc : list->loc;
    };
    const StrictLevel* on = strict_ann(ty->sd);
    const auto& fs = ty->sd->fields;
    const auto& as = list->args();
    for (usize i = 0; i < as.size() && i < fs.size(); ++i) {
        const Type* t = fs[i].ty;
        const bool many = t->kind == TypeKind::Array;
        while (t->kind == TypeKind::Array) t = t->base;
        if (!written(as[i]) || !t->is_ptr() || !strict_refuses(at(as[i]))) continue;
        const StrictDecl* d = strict_ann(ty->sd, fs[i]);
        auto set = [&](const Expr* e) {
            if (t->base->kind == TypeKind::Func) strict_fn_convert(d ? &d->type : nullptr, e);
            else strict_keeps_void(t, e);
        };
        if (!many) set(as[i]);
        else
            for (const Expr* e : as[i]->args())
                if (written(e)) set(e);
    }
    if (on && on->has(Ann::Private))
        for (usize i = 0; i < as.size() && i < fs.size(); ++i)
            if (written(as[i]) && strict_refuses(at(as[i])) && strict_ban().lists.insert(list).second)
                return strict_error(at(as[i]), SafeC::PrivateField,
                                    "'{}' is a field of '{}', which is '_Private', so it is set only inside '__unsafe': call the function "
                                    "that makes one", String(interner().name(fs[i].name)), String(interner().name(ty->sd->name)));
    auto flex = strict_ban_ ? strict_ban_->flexible.find(ty->sd) : UnorderedMap<const StructDef*, StrictBan::Flexible>::iterator{};
    if (!strict_ban_ || flex == strict_ban_->flexible.end()) return;
    i64 elements = 0, count = 0;
    bool known = true, given = false;
    for (usize i = 0; i < as.size() && i < fs.size(); ++i) {
        if (!written(as[i])) continue;
        if (fs[i].name == flex->second.array) given = true, elements = i64(as[i]->kind == ExprKind::InitList ? as[i]->args().size() : 1);
        else if (fs[i].name == flex->second.count) known = constant_int(as[i], &count);
    }
    if (!known || flex->second.count == ~0u || (!given && !flex->second.count) || (elements == count && flex->second.count) || !strict_refuses(list->loc)) return;
    if (!strict_ban().lists.insert(list).second) return;
    if (!flex->second.count)
        strict_error(list->loc, SafeC::LengthUnknown,
                     "this fills '{}', whose length no field holds, so no access to it could be checked: add '__counted_by(field)' to it",
                     String(interner().name(flex->second.array)));
    else
        strict_error(list->loc, SafeC::OutOfBounds, "'{}' has {} elements here, but its count '{}' is set to {}: make them the same",
                     String(interner().name(flex->second.array)), elements, String(interner().name(flex->second.count)), count);
}

// A value that __unsafe_... or _Take makes.
void Parser::strict_forged(const Expr* e, const StrictNote& n, usize at) {
    if (soft_depth || in_runtime()) return;
    if (n.kind != Ann::Take) {
        if (!one_of(ann_info(n.kind).text, {"__unsafe_forge_single", "__unsafe_forge_bidi_indexable", "__unsafe_forge_null_terminated",
                                            "__unsafe_null_terminated_to_indexable", "__unsafe_null_terminated_from_indexable"}))
            return;
        // Read only, the terminator can't be erased.
        if (ann_info(n.kind).text == "__unsafe_null_terminated_to_indexable" && (e->ty->const_pointee || (e->ty->pcv & Type::cv_const))) return;
        if (strict_refuses(n.loc))
            strict_error(n.loc, SafeC::TurnsOffChecks,
                         "'{}' makes up bounds or a terminator that nothing checks: keep the pointer that has them, or put this inside "
                         "'__unsafe' if you have checked it yourself", String(ann_info(n.kind).text));
        return;
    }
    // _Take(place) is ({ T *p = &(place); ... }): the place is what the first pointer is set to.
    const Expr* from = nullptr;
    auto find = [&](auto& self, const Stmt* s) -> void {
        if (!s || from) return;
        if (s->expr && s->expr->kind == ExprKind::Assign) from = s->expr->b;
        for (const Stmt* x : s->list()) self(self, x);
    };
    while (e->kind == ExprKind::Cast) e = e->a;
    find(find, e->body_stmt());
    while (from && from->kind == ExprKind::Cast) from = from->a;
    if (!from) return;
    const StrictPlace p = strict_place(from);
    const usize level = usize(p.level + 1);
    const StrictLevel* l = p.t && level < p.t->levels.size() ? &p.t->levels[level] : nullptr;
    const bool nullable = l && l->has(Ann::Nullable);
    // In '__unsafe' code too: code after it may rely on the pointer never being null.
    if (!strict_refuses(n.loc) && (nullable || !p.t || soft_depth || in_runtime() || diag_line_in_system_header(n.loc.line))) return;
    if (!nullable)
        return strict_error(n.loc, SafeC::MayBeNull, "'_Take' leaves null behind, so what it takes from must be declared '_Nullable'");
    const StrictNote* count = nullptr;
    for (Ann a : {Ann::CountedBy, Ann::CountedByOrNull, Ann::SizedBy, Ann::SizedByOrNull})
        if (!count) count = l->get(a);
    if (!count || from->kind != ExprKind::AddrOf || from->a->kind != ExprKind::Member) return;
    const Expr* by = count->exprs.empty() ? nullptr : count->exprs[0];
    while (by && by->kind == ExprKind::Cast) by = by->a;
    const auto [counted_in, count_name] = by && by->kind == ExprKind::Var ? strict_field_of(by->var) : decltype(strict_field_of(by->var)){};
    // The count becomes 0, which is the smallest of '__counted_by(n)' and not of '__counted_by(4 - n)'.
    for (usize i = 0; counted_in && i < counted_in->fields.size(); ++i) {
        const StrictDecl* d = counted_in->fields[i].name ? strict_ann(counted_in, counted_in->fields[i]) : nullptr;
        for (Ann a : {Ann::CountedBy, Ann::CountedByOrNull, Ann::SizedBy, Ann::SizedByOrNull})
            if (const StrictNote* c = d && !d->type.levels.empty() ? d->type.levels[0].get(a) : nullptr; c && !c->exprs.empty()) {
                const Expr* x = c->exprs[0];
                while (x->kind == ExprKind::Cast) x = x->a;
                if (x->kind != ExprKind::Var && strict_mentions_field(x, count_name))
                    return strict_error(n.loc, SafeC::CountChanged,
                                        "'_Take' sets the count to 0, and '{}' is also counted by it: take both pointers out before the count changes",
                                        interner().name(counted_in->fields[i].name));
            }
    }
    // '*(&s->p)' doesn't name the field that the count is beside.
    usize k = at;
    while (k < toks_.size() && !(toks_[k].kind == Tok::Ident && toks_[k].sym == interner().intern("__typeof__")) && k < at + 8) ++k;
    for (++k; k < toks_.size() && toks_[k].kind == Tok::LParen;) ++k;
    if (!by || (by->kind != ExprKind::Var && by->kind != ExprKind::Int) || toks_[k].kind == Tok::Star)
        strict_error(n.loc, SafeC::CountChanged,
                     "'_Take' of this field would lose its bounds, because its count is not one field beside it or a constant: count it by "
                     "one field, and name the field in '_Take'");
}

// An atomic operation reads and writes with no check of its own, so it takes the
// address of a variable or field, or a pointer to one object.
void Parser::strict_atomic_pointer(const Expr* e, SrcLoc loc) {
    if (!strict_refuses(loc)) return;
    while (e->kind == ExprKind::Cast && e->a) e = e->a;
    if (!e->ty->is_ptr() && e->ty->kind != TypeKind::Array) return;
    bool wide = e->ty->kind == TypeKind::Array || e->kind == ExprKind::Add || e->kind == ExprKind::Sub;
    if (e->kind == ExprKind::AddrOf) wide = e->a->kind != ExprKind::Var && e->a->kind != ExprKind::Member;
    if (const StrictPlace at = e->kind == ExprKind::Var || e->kind == ExprKind::Member ? strict_place(e) : StrictPlace{}; at.t && !at.t->levels.empty())
        for (Ann a : {Ann::CountedBy, Ann::CountedByOrNull, Ann::SizedBy, Ann::SizedByOrNull, Ann::EndedBy, Ann::Indexable, Ann::BidiIndexable})
            wide |= at.t->levels[0].has(a);
    // A local keeps bounds beside its pointer unless it says otherwise.
    if (e->kind == ExprKind::Var && e->ty->is_ptr() && !e->var->global && fn_ && !contains(fn_->params, e->var)) {
        const StrictDecl* d = strict_ann(e->var);
        wide |= !d || d->type.levels.empty() || !d->type.levels[0].has(Ann::Single);
    }
    if (wide)
        strict_error(e->loc.line ? e->loc : loc, SafeC::AtomicBypassed,
                     "{}", "this pointer's bounds are not checked by an atomic operation: pass '&variable', '&s->field', or a "
                     "pointer to one object");
}

// Compiler builtins that take a pointer and carry no bounds, and va_arg. Read off the tokens, since most leave no call behind.
bool Parser::strict_lowers() const {
    if (cxx() || !fn_ || ice_ || strict_.lowered_at == pos_ || peek(1).kind != Tok::LParen || in_runtime()) return false;
    const StringView n = interner().name(peek().sym);
    // The prover sees the call itself, or it is none to Safe C.
    if (const Builtin::Kind k = Builtin::kind(n); k == Builtin::Kind::First || k == Builtin::Kind::Syntax || n.starts_with("atomic_") || n == "__builtin_safec_take") return false;
    if (Libc::has(n, Libc::WritesNothing | Libc::WritesArguments)) return false;
    return n.starts_with("__builtin_") || builtin_name(peek().sym);
}
Expr* Parser::strict_lowered() {
    strict_.lowered_at = pos_;
    Expr* e = primary();
    return e->kind == ExprKind::FuncRef || e->kind == ExprKind::Var ? e : strict_was_call(e); // for a name the call itself comes after
}
Expr* Parser::strict_was_call(Expr* e) {
    if (e->kind == ExprKind::Int || e->kind == ExprKind::Float) {
        // A cast to its own type is not folded into the numbers around it, so the prover meets it.
        Expr* c = mk(ExprKind::Cast, e->ty, e->loc);
        c->a = e, e = c;
    }
    strict_.lowered_calls.insert(e);
    return e;
}

void Parser::strict_builtins() {
    for (usize k = user_start_; k + 1 < toks_.size(); ++k) {
        const Token& t = toks_[k];
        if (t.kind != Tok::Ident || toks_[k + 1].kind != Tok::LParen || runtime_c_pos(k)) continue;
        const StringView n = interner().name(t.sym);
        if (!n.starts_with("__") && n != "va_arg" && n != "atomic_init") continue;
        const bool sync = n.starts_with("__atomic_") || n == "__sync_synchronize"
            || (n.starts_with("__sync_") && (n.contains("_and_") || n.contains("compare_and_swap") || n == "__sync_lock_release" || n == "__sync_swap"));
        String why;
        SafeC code = SafeC::UncheckedCall;
        if (n == "atomic_init") {
            code = SafeC::AtomicBypassed, why = "it is not an atomic operation, so another thread's access races with it: assign the variable, or use 'atomic_store'";
        } else if (n == "va_arg" || n == "__builtin_va_arg") {
            code = SafeC::TurnsOffChecks, why = "nothing checks how many arguments there are or their types: pass an array and its length";
        } else if (sync && n.find("fence") == StringView::npos) {
            why = "it accesses memory without any check: use the '_Atomic' type and the functions of <stdatomic.h>";
        } else if (n.starts_with("__builtin_") && Builtin::kind(n) == Builtin::Kind::Refused) {
            why = "it takes a pointer without its bounds, or Clang does not have it: call the C library's function";
        }
        if (why.empty() || diag_line_in_system_header(t.line) || covered_by_unsafe(toks_, lx_, user_start_, k)) continue;
        strict_error(t.loc(), code, "'{}' is refused, because {}", String(n), why);
    }
}

// ---- Function bodies

// Calls fn on every expression below, each one once.
template <class F, class G = void (*)(const Stmt*)>
struct EachExpr {
    F fn;
    UnorderedSet<const void*> seen;
    G on_stmt = [](const Stmt*) {};
    void stmt(const Stmt* s) {
        if (!s || !seen.insert(s).second) return;
        on_stmt(s);
        expr(s->expr), stmt(s->init), stmt(s->body), stmt(s->else_stmt()), expr(s->step_expr());
        for (const Stmt* x : s->list()) stmt(x);
    }
    void expr(const Expr* e) {
        if (!e || !seen.insert(e).second) return;
        fn(e);
        expr(e->a), expr(e->b), expr(e->third());
        for (const Expr* x : e->args()) expr(x);
        stmt(e->body_stmt());
    }
};

// Storage that ends with this call: a local or a part of one, never reached through a pointer.
static bool own_object(const Expr* e) {
    for (;;) {
        while (e->kind == ExprKind::Cast || e->kind == ExprKind::Member) e = e->a;
        if (e->kind == ExprKind::Comma) e = e->b;
        else if (e->kind == ExprKind::Deref) {
            const Expr* p = e->a;
            while (p->kind == ExprKind::Cast || p->kind == ExprKind::Add || p->kind == ExprKind::Sub) p = p->a;
            // A struct passed by value may arrive as a reference to the caller's copy.
            if (p->kind == ExprKind::Var && p->var->ty->kind == TypeKind::Ref) return true;
            if (p->kind != ExprKind::AddrOf || p->a->ty->kind != TypeKind::Array) return false;
            e = p->a;
        } else {
            return e->kind == ExprKind::Var && !e->var->global;
        }
    }
}

static bool through_pointer_type(StringView n) { return n.starts_with("__ftl_fnptr_call<"); }

// 'pure', 'const' and 'alloc_size' are believed at every call, so the body has to keep them.
void Parser::strict_promise_body(const Func* f, const Stmt* body) {
    auto pr = strict_ban_ ? strict_ban_->promises.find(f) : UnorderedMap<const Func*, StrictBan::Promises>::iterator{};
    if (!strict_ban_ || pr == strict_ban_->promises.end()) return;
    const u32 bits = pr->second.bits;
    const String name(name_of(f));
    if (bits & (PromPure | PromConst)) {
        const bool konst = bits & PromConst;
        const char* kind = konst ? "const" : "pure";
        auto bad = [&](const Expr* e, const String& what) {
            if (!strict_in_unsafe(e))
                strict_error(e->loc, SafeC::TrustedPromise,
                             "'{}' function '{}' {}, but the compiler may merge or drop calls to it: remove the attribute, or the access", kind, name, what);
        };
        EachExpr each{[&](const Expr* e) {
            const bool object = e->kind == ExprKind::Var || e->kind == ExprKind::Deref || e->kind == ExprKind::Member;
            if (object && is_volatile(e))
                return bad(e, "accesses volatile memory");
            if ((e->kind == ExprKind::Assign || e->kind == ExprKind::PreInc || e->kind == ExprKind::PostInc) && !own_object(e->a))
                return bad(e, "writes memory other than its own local variables");
            if (konst && e->kind == ExprKind::Deref && !own_object(e)) return bad(e, "reads memory through a pointer");
            if (konst && e->kind == ExprKind::Var && e->var->global && !e->var->is_const && !(e->ty->cv & Type::cv_const))
                return bad(e, "reads the global variable '" + String(interner().name(e->var->name)) + "', which can change");
            if (e->kind != ExprKind::Call || !e->fn || e->fn == f) return;
            const StringView n = name_of(e->fn);
            if (through_pointer_type(n)) return bad(e, "calls through a function pointer");
            auto it = strict_ban_->promises.find(e->fn);
            u32 has = it == strict_ban_->promises.end() ? 0 : it->second.bits;
            if (e->fn->attrs & FnAttr::NoReturn) has |= PromNoreturn;
            const bool ok = (has & (PromConst | PromNoreturn)) || (!konst && (has & PromPure))
                || one_of(n, {"abs", "labs", "llabs", "fabs", "fabsf", "fabsl", "floor", "floorf", "ceil", "ceilf", "trunc", "truncf",
                              "round", "roundf", "copysign", "copysignf", "fmax", "fmaxf", "fmin", "fminf"})
                || (!konst && one_of(n, {"strlen", "strnlen", "strcmp", "strncmp", "strchr", "strrchr", "strstr", "memcmp", "memchr"}));
            if (!ok) bad(e, "calls '" + String(n) + "', which is not annotated " + (konst ? "'const'" : "'pure' or 'const'"));
        }, {}};
        each.stmt(body);
    }
    if (!(bits & PromAllocSize)) return;
    int size_at = 0, count_at = 0;
    {
        usize k = 0;
        const String& a = pr->second.alloc;
        for (int* to : {&size_at, &count_at}) {
            while (k < a.size() && !std::isdigit(u8(a[k]))) ++k;
            for (; k < a.size() && std::isdigit(u8(a[k])); ++k) *to = *to * 10 + (a[k] - '0');
        }
    }
    auto param = [&](int n) { return n > 0 && usize(n) <= f->params.size() ? f->params[usize(n) - 1] : nullptr; };
    const Var *size = param(size_at), *count = param(count_at);
    UnorderedMap<const Var*, const Expr*> inits;
    Vec<const Var*> changed;
    Vec<const Expr*> returned;
    UnorderedSet<const Expr*> decls;
    auto refuse = [&](const Expr* e) {
        if (!strict_in_unsafe(e))
            strict_error(e->loc, SafeC::TrustedPromise,
                         "'{}' is annotated 'alloc_size', so callers take its result as fresh memory of the size they passed, but this "
                         "may be something else: return what the allocator gave for exactly that size, or remove the attribute", name);
    };
    auto stmts = [&](auto& self, const Stmt* s) -> void {
        if (!s) return;
        if (s->kind == StmtKind::Return && s->expr) returned.push_back(s->expr);
        if (s->kind == StmtKind::Decl && s->var && s->expr && s->expr->kind == ExprKind::Assign) inits[s->var] = s->expr->b, decls.insert(s->expr);
        self(self, s->init), self(self, s->body), self(self, s->else_stmt());
        for (const Stmt* x : s->list()) self(self, x);
    };
    stmts(stmts, body);
    EachExpr each{[&](const Expr* e) {
        const bool sets = e->kind == ExprKind::Assign || e->kind == ExprKind::PreInc || e->kind == ExprKind::PostInc || e->kind == ExprKind::AddrOf;
        if (!sets || !e->a || e->a->kind != ExprKind::Var || decls.contains(e)) return;
        changed.push_back(e->a->var);
        if (e->a->var == size || e->a->var == count) refuse(e);
    }, {}};
    each.stmt(body);
    auto is = [&](const Expr* e, const Var* v) {
        // A conversion that narrows would allocate less than was asked for.
        while (e->kind == ExprKind::Cast && e->a->ty->is_integer() && e->ty->size >= e->a->ty->size) e = e->a;
        return v && e->kind == ExprKind::Var && e->var == v;
    };
    auto one = [&](Expr* e) {
        i64 v;
        return constant_int(e, &v) && v == 1;
    };
    auto fresh = [&](auto& self, const Expr* e) -> bool {
        while (e->kind == ExprKind::Cast) e = e->a;
        if (null_ptr_const(e)) return true;
        if (e->kind == ExprKind::Cond) return self(self, e->b) && self(self, e->c);
        if (e->kind == ExprKind::Comma) return self(self, e->b);
        if (e->kind == ExprKind::Var) {
            auto it = inits.find(e->var);
            return it != inits.end() && !contains(changed, e->var) && self(self, it->second);
        }
        if (e->kind != ExprKind::Call || !e->fn) return false;
        const StringView n = name_of(e->fn);
        const auto& a = e->args();
        Expr *got = nullptr, *times = nullptr;
        auto it = strict_ban_->promises.find(e->fn);
        if (n == "malloc" && a.size() == 1) got = a[0];
        else if (n == "calloc" && a.size() == 2) times = a[0], got = a[1];
        else if (n == "aligned_alloc" && a.size() == 2) got = a[1];
        else if (n == "realloc" && a.size() == 2 && null_ptr_const(a[0])) got = a[1];
        else if (it != strict_ban_->promises.end() && (it->second.bits & PromAllocSize)) {
            int n1 = 0, n2 = 0;
            std::tie(n1, n2) = strict_alloc_size(e->fn);
            if (n1 > 0 && usize(n1) <= a.size()) got = a[usize(n1) - 1];
            if (n2 > 0 && usize(n2) <= a.size()) times = a[usize(n2) - 1];
        }
        if (!got) return false;
        if (!count) return (is(got, size) && (!times || one(times))) || (times && is(times, size) && one(got));
        return times && ((is(got, size) && is(times, count)) || (is(got, count) && is(times, size)));
    };
    for (const Expr* e : returned)
        if (!fresh(fresh, e)) refuse(e);
}

struct Parser::StrictBody {
    Parser& p;
    Func* f;
    UnorderedSet<const void*> seen;
    UnorderedSet<const Expr*> inits; // assignments that are a declaration's initializer

    void stmt(const Stmt* s) {
        if (!s || !seen.insert(s).second) return;
        if (s->kind == StmtKind::Decl && s->expr) inits.insert(s->expr);
        if (!p.strict_in_unsafe(s)) {
            if (s->kind == StmtKind::Switch) p.strict_switch(s);
            if (s->kind == StmtKind::Return && s->expr) store(f->ty->base, p.strict_return(f), s->expr);
            if (s->expr) order(s->expr);
        }
        expr(s->expr), stmt(s->init), stmt(s->body), stmt(s->else_stmt()), expr(s->step_expr());
        for (const Stmt* x : s->list()) stmt(x);
    }
    void expr(const Expr* e) {
        if (!e || !seen.insert(e).second) return;
        const bool in_unsafe = p.strict_in_unsafe(e);
        if (!in_unsafe) check(e);
        if (e->kind == ExprKind::Deref) element(e, in_unsafe);
        // '&table[0]' only computes an address.
        if (e->kind == ExprKind::AddrOf && e->a->kind == ExprKind::Deref && seen.insert(e->a).second) return expr(e->a->a);
        expr(e->a), expr(e->b), expr(e->third());
        for (const Expr* x : e->args()) expr(x);
        stmt(e->body_stmt());
    }

    // A value goes somewhere it outlives the expression: a variable, a field or a result.
    void store(const Type* to, const StrictType* ann, const Expr* v) {
        if (to->kind == TypeKind::Array && v->kind == ExprKind::InitList && v->ty != void_type) {
            for (const Expr* x : v->args()) store(to->base, ann, x);
            return;
        }
        if (to->kind != TypeKind::Ptr || v->kind == ExprKind::InitList) return;
        if (to->base->kind == TypeKind::Func) return p.strict_fn_convert(ann, v);
        p.strict_keeps_void(to, v);
    }

    void check(const Expr* e) {
        switch (e->kind) {
            case ExprKind::Var:
                if (p.strict_register(e->var))
                    strict_error(e->loc, SafeC::TurnsOffChecks,
                                 "'{}' is a CPU register, which compiled code uses for its own purposes, so a write to it can corrupt any "
                                 "function: annotate its declaration and each use of it '__unsafe'", String(interner().name(e->var->name)));
                break;
            case ExprKind::Assign: {
                const StrictPlace at = p.strict_place(e->a);
                store(e->a->ty, at.level == 0 ? at.t : nullptr, e->b);
                if (e->ty->is_ptr()) block_literal(e);
                const Expr* v = e->b;
                while (v->kind == ExprKind::Comma) v = v->b;
                if (v->is_lvalue()) copied(e, e->a->ty);
                break;
            }
            case ExprKind::Cast:
                if (const StrictDecl* d = p.strict_cast_ann(e); d && e->ty->is_ptr() && e->ty->base->kind == TypeKind::Func)
                    p.strict_fn_convert(&d->type, e->a);
                break;
            case ExprKind::Call: {
                const Type* fty = e->fn ? e->fn->ty : nullptr;
                if (const auto pr = p.strict_ban().promises.find(e->fn); e->fn && pr != p.strict_ban().promises.end() && (pr->second.bits & PromUnavailable))
                    error(e->loc, "'{}' is declared 'unavailable', so nothing may call it", interner().name(e->fn->name));
                for (usize i = 0; fty && i < e->args().size() && i < fty->params.size(); ++i) {
                    const Type* to = fty->params[i];
                    if (to->is_ptr() && to->base->kind == TypeKind::Func) store(to, p.strict_param(e->fn, i), e->args()[i]);
                    if (e->args()[i]->is_lvalue()) copied(e->args()[i], to);
                }
                break;
            }
            case ExprKind::Cond:
                // The result has one type, and what is called through it goes by that of the first side.
                if (e->ty->is_ptr() && e->ty->base->kind == TypeKind::Func && !Parser::null_ptr_const(e->b) && !Parser::null_ptr_const(e->c))
                    p.strict_fn_convert(p.strict_place(e->b).t, e->c);
                break;
            case ExprKind::Member: member(e); break;
            case ExprKind::Div:
            case ExprKind::Rem:
                if (e->ty->is_integer() && e->b->kind == ExprKind::Int && e->b->ival == 0)
                    strict_error(e->loc, SafeC::UndefinedArithmetic, "this divides by zero, which is undefined: divide by a value that can't be 0");
                break;
            default: break;
        }
    }

    void copied(const Expr* e, const Type* t) {
        if (p.strict_nocopy(t))
            strict_error(e->loc, SafeC::CopiesOwner,
                         "'{}' holds state that its library or an '__unsafe' function manages, and both copies would free it: pass a "
                         "pointer to it instead of copying it", Types::display(t));
    }

    // Storage of a literal in a block ends with the block.
    void block_literal(const Expr* e) {
        const Expr* v = e->b;
        while (v->kind == ExprKind::Cast) v = v->a;
        const Expr* lit = v->kind == ExprKind::AddrOf ? v->a : v->kind == ExprKind::Comma ? v : nullptr;
        if (!lit || lit->kind != ExprKind::Comma || !lit->a || lit->a->kind != ExprKind::Assign) return;
        const Expr* tmp = lit->b;
        if (tmp->kind == ExprKind::AddrOf) tmp = tmp->a;
        if (tmp->kind != ExprKind::Var || !tmp->var->is_temp || tmp->var->global || lit->a->a->var != tmp->var) return;
        if (inits.contains(e) || (e->a->kind == ExprKind::Var && e->a->var->is_temp)) return;
        strict_error(e->loc, SafeC::OutlivesReferent,
                     "this literal's storage ends with the block it is written in, and the pointer set here may outlive it: declare it as a "
                     "named variable in the block where the pointer is used");
    }

    void element(const Expr* e, bool in_unsafe) {
        const Expr* at = e->a;
        i64 off = 0;
        bool known = true, indexed = false;
        while (at->kind == ExprKind::Add || at->kind == ExprKind::Sub || at->kind == ExprKind::Cast) {
            if (at->kind != ExprKind::Cast) {
                indexed = true;
                if (at->b->kind != ExprKind::Int) known = false;
                else off += at->kind == ExprKind::Add ? at->b->ival : -at->b->ival;
            }
            at = at->a;
            if (!at->ty->is_ptr()) break;
        }
        if (at->kind == ExprKind::AddrOf && at->a->ty->kind == TypeKind::Array) {
            const Expr* arr = at->a;
            const Type* t = arr->ty;
            if (t->count == Type::unknown_count && uncounted(arr))
                return strict_error(e->loc, SafeC::LengthUnknown,
                                    "this array has no length, so no access to its elements can be checked: add '__counted_by(...)' to its "
                                    "declaration, or give it a size");
            if (!in_unsafe && known && t->count >= 0 && !t->vla() && (off < 0 || off >= t->count * i64(t->base->size)) && t->base->size)
                strict_error(e->loc, SafeC::OutOfBounds,
                             "this reads or writes past the array, which has {} elements: use an index from 0 to {}", t->count, t->count - 1);
            return;
        }
        if (in_unsafe) return;
        if (p.null_ptr_const(at) && at->ty->is_ptr() && !is_volatile(e))
            return strict_error(e->loc, SafeC::MayBeNull, "this follows a null pointer, which is undefined: use the address of an object");
        const StrictPlace from = p.strict_place(at);
        if (from.t && from.level >= 0 && usize(from.level) < from.t->levels.size() && from.t->levels[usize(from.level)].has(Ann::UnsafeIndexable))
            strict_error(e->loc, SafeC::TurnsOffChecks,
                         "{} an '__unsafe_indexable' pointer is not checked: give the pointer bounds, or put this inside '__unsafe' if you have "
                         "checked it yourself", indexed ? "indexing" : "dereferencing");
    }
    bool uncounted(const Expr* arr) {
        if (arr->kind == ExprKind::Var) {
            const StrictDecl* d = p.strict_ann(arr->var);
            return arr->var->global && (!d || (d->type.array.empty() && (d->type.levels.empty() || d->type.levels[0].empty())));
        }
        const StructDef* sd = arr->kind == ExprKind::Member && arr->a->ty->is_struct() ? arr->a->ty->sd : nullptr;
        if (!sd || !p.strict_ban_) return false;
        auto it = p.strict_ban_->flexible.find(sd);
        return it != p.strict_ban_->flexible.end() && !it->second.count;
    }

    // One member's bytes read as another's: if the member read holds pointers, that makes one up.
    void member(const Expr* e) {
        const StructDef* u = e->a->ty->is_struct() ? e->a->ty->sd : nullptr;
        if (u)
            if (const StrictLevel* l = p.strict_ann(u); l && l->has(Ann::Private)) {
                String field;
                for (const Field& x : u->fields)
                    if (x.offset == u32(e->ival) && x.ty == Types::unqual(e->ty)) field = String(interner().name(x.name));
                strict_error(e->loc, SafeC::PrivateField,
                             "'{}' is a field of '{}', which is '_Private', so it is used only inside '__unsafe', by the functions that keep "
                             "its promises: call one of them", field, String(interner().name(u->name)));
            }
        if (!u) return;
        const Field* m = nullptr;
        for (const Field& x : u->fields)
            if ((u->is_union || x.in_union) && x.offset == u32(e->ival) && x.ty == Types::unqual(e->ty)) m = &x;
        const bool ends = m && p.strict_terminated(u, *m);
        if (!m || (!ends && p.strict_plain(e->ty, true))) return;
        for (const Field& o : u->fields)
            if ((u->is_union || (o.in_union && o.anon_of == m->anon_of)) && (!p.same_type(o.ty, m->ty) || p.strict_terminated(u, o) != ends))
                return strict_error(e->loc, SafeC::UnionMember,
                                    "'{}' is a member of a union whose members have different types, so reading it can read memory as a pointer "
                                    "it does not hold: use a struct with one field per member", String(interner().name(m->name)));
    }

    // Two writes to one variable, or a write and a read of it, with nothing that says which is first.
    struct Effects {
        Vec<Pair<const Var*, const Expr*>> sets, reads;
    };
    bool clash = false;
    void meet(const Effects& a, const Effects& b) {
        for (auto& [v, x] : a.sets) {
            for (auto& [w, y] : b.sets)
                if (v == w && x != y) report(y, v);
            for (auto& [w, y] : b.reads)
                if (v == w && x != y) report(x, v);
        }
        for (auto& [w, y] : b.sets)
            for (auto& [v, x] : a.reads)
                if (v == w && x != y) report(y, w);
    }
    void report(const Expr* e, const Var* v) {
        if (!exchange(clash, true))
            strict_error(e->loc, SafeC::OrderOfEvaluation,
                         "'{}' is set here and used or set again in the same expression, in no defined order: split it into statements",
                         String(interner().name(v->name)));
    }
    static void join(Effects& a, const Effects& b) {
        a.sets.insert(a.sets.end(), b.sets.begin(), b.sets.end());
        a.reads.insert(a.reads.end(), b.reads.begin(), b.reads.end());
    }
    void order(const Expr* e) {
        // Most statements set at most one variable, last.
        int sets = 0;
        auto count = [&](auto& self, const Expr* x) -> void {
            if (!x || sets > 1) return;
            sets += x->kind == ExprKind::Assign || x->kind == ExprKind::PreInc || x->kind == ExprKind::PostInc;
            self(self, x->a), self(self, x->b), self(self, x->third());
            for (const Expr* y : x->args()) self(self, y);
        };
        count(count, e);
        if (!sets || (sets == 1 && e->kind == ExprKind::Assign)) return;
        clash = false;
        effects(e);
    }
    Effects effects(const Expr* e) {
        Effects r;
        if (!e || clash) return r;
        auto own = [](const Expr* x) { return x->kind == ExprKind::Var && !x->var->is_temp && x->var->name; };
        switch (e->kind) {
            case ExprKind::Var:
                if (own(e)) r.reads.push_back({e->var, e});
                return r;
            case ExprKind::PreInc:
            case ExprKind::PostInc:
                if (own(e->a)) return r.sets.push_back({e->a->var, e}), r;
                return effects(e->a);
            case ExprKind::Assign: {
                Effects to = own(e->a) ? Effects{} : effects(e->a), from = effects(e->b);
                meet(to, from);
                if (own(e->a)) {
                    for (auto& [v, x] : from.sets)
                        if (v == e->a->var) report(x, v);
                    r.sets.push_back({e->a->var, e});
                }
                join(r, to), join(r, from);
                return r;
            }
            case ExprKind::Comma:
            case ExprKind::LogAnd:
            case ExprKind::LogOr: r = effects(e->a), join(r, effects(e->b)); return r;
            case ExprKind::Cond: r = effects(e->a), join(r, effects(e->b)), join(r, effects(e->third())); return r;
            case ExprKind::InitList:
                for (const Expr* x : e->args()) join(r, effects(x));
                return r;
            case ExprKind::StmtExpr: return r;
            default: break;
        }
        Vec<Effects> parts;
        if (e->a) parts.push_back(effects(e->a));
        if (e->b) parts.push_back(effects(e->b));
        for (const Expr* x : e->args()) parts.push_back(effects(x));
        for (usize i = 0; i < parts.size(); ++i) {
            for (usize j = 0; j < i; ++j) meet(parts[j], parts[i]);
            join(r, parts[i]);
        }
        return r;
    }

    // The declarations in scope at each label and at each jump to one. A struct or array that holds pointers is cleared where it
    // is declared, so a jump past that leaves stale bytes in it.
    Vec<const Stmt*> live;
    struct Jump {
        const Stmt* at;
        i64 label;
        Vec<const Stmt*> live;
    };
    Vec<Jump> gotos;
    UnorderedMap<i64, Vec<const Stmt*>> labels;
    Vec<usize> switches;
    static bool holds_pointer(const Type* t) {
        if (t->kind == TypeKind::Array) return holds_pointer(t->base);
        if (t->kind == TypeKind::Struct && t->sd) return std::ranges::any_of(t->sd->fields, [](const Field& x) { return holds_pointer(x.ty); });
        return t->kind == TypeKind::Ptr;
    }
    void past(const Stmt* s) {
        if (!p.strict_in_unsafe(s))
            error(s->loc, "this jumps past the declaration of a struct or array that holds pointers, which would then hold stale ones: move the "
                          "declaration before the jump, or put it in its own block");
    }
    void jumps(const Stmt* s) {
        if (!s) return;
        const usize outer = live.size();
        switch (s->kind) {
            case StmtKind::Decl:
                if (s->var && !s->var->global && s->var->ty->kind != TypeKind::Ptr && holds_pointer(s->var->ty)) live.push_back(s);
                return;
            case StmtKind::Case:
                if (!switches.empty() && live.size() > switches.back()) past(s);
                break;
            case StmtKind::Label: labels[s->label] = live; break;
            case StmtKind::Goto:
                if (!s->expr) gotos.push_back({s, s->label, live});
                return;
            case StmtKind::Switch:
                switches.push_back(live.size());
                jumps(s->body);
                switches.pop_back();
                live.resize(outer);
                return;
            default: break;
        }
        jumps(s->init), jumps(s->body), jumps(s->else_stmt());
        for (const Stmt* x : s->list()) jumps(x);
        // A Block that isn't one in the source only groups the declarations of a statement.
        if (!(s->kind == StmtKind::Block && !s->is_default) && s->kind != StmtKind::Case && s->kind != StmtKind::Label) live.resize(outer);
    }
    void run(const Stmt* body) {
        stmt(body);
        jumps(body);
        for (const Jump& g : gotos)
            if (auto it = labels.find(g.label); it != labels.end())
                if (std::ranges::any_of(it->second, [&](const Stmt* d) { return !contains(g.live, d); })) past(g.at);
    }
};

void Parser::strict_open_values(const Stmt* body) {
    UnorderedSet<const Expr*> declared;
    const auto value = [](const Expr* e) { refuse_open_value(e->loc, e->ty); };
    EachExpr{[&](const Expr* e) {
        // A braced list in a declaration makes the object itself, as it does for the temporary behind a compound literal.
        if (e->kind == ExprKind::Assign && !(e->b->kind == ExprKind::InitList && (declared.contains(e) || (e->a->kind == ExprKind::Var && e->a->var->is_temp)))) refuse_open_value(e->loc, e->a->ty);
        if (e->kind != ExprKind::Call) return;
        value(e);
        for (const Expr* a : e->args()) value(a);
    }, {}, [&](const Stmt* s) {
        if (s->kind == StmtKind::Decl && s->expr) declared.insert(s->expr);
        if (s->kind == StmtKind::Return && s->expr) value(s->expr);
    }}.stmt(body);
}

void Parser::strict_ban_function(Func* f, Stmt* body) {
    if (!strict_rules || in_runtime() || diag_line_in_system_header(f->def_loc.line)) return;
    strict_open_values(body);
    if (strict_unsafe(f)) return;
    StrictBody b{*this, f, {}, {}};
    b.run(body);
    strict_promise_body(f, body);
    const Type* r = f->ty->base;
    const bool ends = (f->attrs & FnAttr::NoReturn) || (!cxx() && one_of(name_of(f), {"exit", "_exit", "_Exit", "abort", "quick_exit"}) && !f->is_static);
    if (ends && pos_)
        EachExpr{[](const Expr*) {}, {}, [&](const Stmt* s) {
            if (s->kind == StmtKind::Return && s->loc.line)
                strict_error(s->loc, SafeC::MissingReturn,
                             "'{}' says it never returns and this does: call a function that never returns, such as 'abort', instead",
                             String(name_of(f)));
        }}.stmt(body);
    if (ends && falls_through(body) && pos_)
        strict_error(toks_[pos_ - 1].loc(), SafeC::MissingReturn,
                     "'{}' says it never returns and can, and its callers would run into whatever code comes next: call a "
                     "function that never returns, such as 'abort', on every path", String(name_of(f)));
    else if (r->kind != TypeKind::Void && name_of(f) != "main" && falls_through(body) && pos_)
        strict_error(toks_[pos_ - 1].loc(), SafeC::MissingReturn,
                     "'{}' can reach its end without returning a value, and its caller would read whatever was there: return a "
                     "value on every path", String(name_of(f)));
}

}
