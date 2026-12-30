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
static bool covered_by_unsafe(const Vec<Token>& t, const Vec<LexResult::StrictRec>& recs, usize from, usize at, bool inside) {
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
    while (k > from) {
        --k;
        Tok kd = t[k].kind;
        if (closes(kd)) {
            // 'else' continues the statement the block before it belongs to.
            if (kd == Tok::RBrace && !first && t[k + 1].kind != Tok::KwElse) {
                usize open;
                if (!closes_type(t, from, k, &open)) here = false;
            }
            k = open_of(k);
        } else if (opens(kd)) {
            here = true;
        } else if (kd == Tok::Semi && t[k + 1].kind != Tok::KwElse) {
            here = false;
        }
        first = false;
        if (here && unsafe_at(recs, k)) return true;
    }
    return false;
}

// Whether the parser's current code is checked: written by the user, not in a
// system header, not tried speculatively, and not inside __unsafe.
bool Parser::strict_refuses(SrcLoc loc) const {
    return strict_rules && !soft_depth && !in_runtime() && !diag_line_in_system_header(loc.line)
        && !covered_by_unsafe(toks_, lx_.strict_recs, user_start_, pos_, true);
}

// ---- Attributes, asm labels, macros

static StringView plain(StringView n) {
    return n.size() > 4 && n.starts_with("__") && n.ends_with("__") ? n.substr(2, n.size() - 4) : n;
}

// Attributes Clang knows and Safe C has no rule for: what the optimizer, the
// linker or the call convention does with them is not checked.
static constexpr StringView no_rule[] = {
    "optnone", "tls_model", "common", "nocommon", "interrupt", "signal", "disable_tail_calls", "convergent",
    "not_tail_called", "musttail", "regparm", "ms_abi", "sysv_abi", "vectorcall", "stdcall", "fastcall", "thiscall",
    "pascal", "ms_struct", "gcc_struct", "transparent_union", "init_priority", "preserve_most", "preserve_all",
    "preserve_none", "no_split_stack", "speculative_load_hardening", "no_speculative_load_hardening",
    "xray_always_instrument", "xray_never_instrument", "xray_log_args", "cfi_canonical_jump_table",
    "cmse_nonsecure_entry", "cmse_nonsecure_call", "target_clones", "target_version", "cpu_dispatch", "cpu_specific",
    "nocf_check", "cf_check", "zero_call_used_regs", "model", "code_model", "aligned_new", "no_stack_limit",
    "no_builtin", "nomerge", "nouwtable", "no_caller_saved_registers", "no_callee_saved_registers",
    "force_align_arg_pointer", "exclude_from_explicit_instantiation", "stack_protect", "strict_gs_check",
    "noderef", "address_space", "matrix_type", "btf_decl_tag", "btf_type_tag", "loader_uninitialized",
};

// The declaration an attribute stands in may say __unsafe after it.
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
    if (diag_line_in_system_header(t[a].line)) return;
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
        auto unsafe = [&] { return unsafe_ahead(t, next) || covered_by_unsafe(t, lx.strict_recs, from, w, false) || unsafe_at(lx.strict_recs, w); };

        // Kept for the rules on whole declarations, next to the annotations.
        LexResult::StrictRec rec;
        rec.at = u32(w), rec.kind = u8(Ann::Count), rec.used = true, rec.loc = loc;
        rec.args.insert(rec.args.end(), t.begin() + isize(at), t.begin() + isize(e));
        lx.strict_recs.push_back(std::move(rec));

        if (n == "uninitialized") {
            error(loc, "'{}' leaves a variable with whatever was in memory: remove it, every variable needs a value before it is read", written);
        } else if (n == "returns_nonnull") {
            error(loc, "'{}' is believed wherever the function is called and nothing checks it, so '__unsafe' does not allow it: "
                       "write '_Nonnull' on the return type instead", written);
        } else if (n == "assert_capability" || n == "assert_exclusive_lock" || n == "assert_shared_capability") {
            error(loc, "'{}' claims a lock is held and nothing checks it: remove it, and take the lock where it is needed", written);
        } else if (n == "naked") {
            error(loc, "'{}' leaves the function without the code every check relies on: write it in an assembly file", written);
        } else if (one_of(n, {"weak", "weakref", "weak_import", "alias", "ifunc"})) {
            error(loc, "'{}' lets another definition stand in for this one, and that one is not checked: remove it", written);
        } else if (n.starts_with("no_sanitize") || n == "no_address_safety_analysis"
                   || one_of(n, {"no_thread_safety_analysis", "target", "section", "assume_aligned", "alloc_align",
                                 "no_stack_protector", "constructor", "destructor"})) {
            if (!unsafe())
                error(loc, "'{}' can switch off a check or break what the checks rely on: remove it, or annotate the declaration "
                           "'__unsafe' if you have checked it yourself", written);
        } else if (std::ranges::contains(no_rule, n)) {
            if (!unsafe()) error(loc, "--strict has no rules for the attribute '{}': remove it", written);
        } else if (n == "aligned") {
            usize s = decl_start(t, from, w);
            bool on_type = w > from && (t[w - 1].kind == Tok::RBrace || t[w - 1].kind == Tok::KwStruct || t[w - 1].kind == Tok::KwEnum
                                        || (t[w - 1].kind == Tok::Ident && t[w - 1].sym == S_union));
            if (s < w ? t[s].kind == Tok::KwTypedef && !on_type : false)
                error(loc, "a typedef that raises the alignment changes what a pointer to it promises: put the alignment on the "
                           "variable, or on a struct");
        }
    }
}

void strict_asm_label(LexResult& lx, usize from, usize w, usize at, usize next, bool names_register) {
    const Vec<Token>& t = lx.tokens;
    SrcLoc loc = t[at].loc();
    if (diag_line_in_system_header(loc.line)) return;
    if (!names_register)
        error(loc, "an asm label can make this name stand for any other symbol, and nothing checks that they agree: "
                   "use the symbol's own name");
    else if (!unsafe_ahead(t, next) && !covered_by_unsafe(t, lx.strict_recs, from, w, false) && !unsafe_at(lx.strict_recs, w))
        error(loc, "'{}' is a CPU register, which compiled code uses for its own purposes: annotate its declaration and each use of "
                   "it '__unsafe'", String(interner().name(t[w - 1].sym)));
}

void strict_undef(u32 name, SrcLoc loc, const Vec<Token>& body) {
    if (diag_line_in_system_header(loc.line)) return;
    for (const Token& t : body)
        if (t.kind == Tok::Ident && ann_token(t.sym) != Ann::Count)
            return error(loc, "undefining '{}' changes what every later use of it says, or silences it: remove the #undef",
                         String(interner().name(name)));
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
    if (refused) error(loc, "inline assembly outside a function can define or replace any function, and nothing checks it: move it to an "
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

struct A64Asm {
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
    A64Asm a;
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
            error(loc, "inline assembly can read or write any memory and nothing checks it; this one is refused because {}: write it "
                       "in C, or put it inside '__unsafe' if you have checked it yourself", why);
            return false;
        }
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
};

Parser::StrictBan& Parser::strict_ban() {
    if (!strict_ban_) strict_ban_ = arena().make<StrictBan>();
    return *strict_ban_;
}

enum : u32 {
    PromNoreturn = 1, PromPure = 2, PromConst = 4, PromMalloc = 8, PromNonnull = 16, PromReturnsNonnull = 32,
    PromAssumeAligned = 64, PromAllocAlign = 128, PromAllocSize = 256,
};
static u32 promise_bit(StringView n) {
    return n == "noreturn" || n == "_Noreturn" ? u32(PromNoreturn) : n == "pure" ? u32(PromPure) : n == "const" ? u32(PromConst)
        : n == "malloc" ? u32(PromMalloc) : n == "nonnull" ? u32(PromNonnull) : n == "returns_nonnull" ? u32(PromReturnsNonnull)
        : n == "assume_aligned" ? u32(PromAssumeAligned) : n == "alloc_align" ? u32(PromAllocAlign)
        : n == "alloc_size" ? u32(PromAllocSize) : 0;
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
    if (diag_line_in_system_header(loc.line)) return;
    const String name(interner().name(f->name));
    const bool body = is(Tok::LBrace), in_unsafe = unsafe_at(lx_.strict_recs, from);

    StrictBan::Promises now, &was = strict_ban().promises[f];
    SrcLoc at[9]{};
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

    const bool again = was.def.line != 0;
    // Added after the body, these would be believed without the body having been checked. As in Clang, they don't count.
    if (again && was.defined && !body) {
        now.bits &= ~u32(PromPure | PromConst);
        for (LexResult::AttrRec& a : lx_.attrs)
            if (a.at >= from && a.at <= pos_) a.fn &= u16(~(FnAttr::Pure | FnAttr::Const));
    }
    if (again && !in_unsafe) {
        constexpr u32 believed = PromAllocSize - 1;
        if (u32 gained = now.bits & ~was.bits & believed)
            error(at[__builtin_ctz(gained)], "'{}' gains a promise its earlier declaration does not make, so callers and the body before "
                  "this line were not checked against it: put it on the first declaration", name);
        if (!now.alloc.empty() && ((!was.alloc.empty() && was.alloc != now.alloc) || (was.alloc.empty() && was.defined && !body)))
            error(loc, "'alloc_size' on this declaration of '{}' differs from the declaration before it: write the same one on both", name);
        const StrictDecl* old = strict_ann(f);
        for (Ann a : {Ann::Requires, Ann::Acquires, Ann::Releases})
            if (d && d->own.has(a) && !(old && old->own.has(a))) {
                error(loc, "'{}' gains a lock annotation its earlier declaration does not have, and a pointer taken before this line "
                           "would not carry it: put '{}' on the first declaration", name, ann_info(a).text);
                break;
            }
    }
    const bool owned = d && d->type.fn && !d->type.fn->ret.levels.empty()
        && (d->type.fn->ret.levels[0].has(Ann::Owned) || d->type.fn->ret.levels[0].has(Ann::OwnedBy));
    if ((now.bits & PromMalloc) && !(now.bits & PromAllocSize) && !malloc_frees && !owned && !in_unsafe)
        error(at[3], "'malloc' promises fresh memory and nothing checks it: use 'alloc_size', whose body is checked, or make the result "
                     "'_Owned'");
    if (body && !in_unsafe && compiler_calls(name))
        error(loc, "the compiler calls '{}' itself, so this definition would replace part of its checks: give the function another name", name);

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
            error(loc, "'{}' has two bounds annotations, '{}' and '{}': keep one", name, ann_info(a).text, ann_info(*used).text);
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
                error(n->loc, "each comparison in a '_Pre' may relate at most two parameters, one on each side: split the condition with '&&'");
            else if (bad)
                error(n->loc, "'_Pre({})' cannot be proven by callers: compare integer parameters and constants with <, <=, >, >=, == or "
                              "!=, joined by '&&'", n->text);
            else key += r.key;
        }
        if (name == "main") error(n->loc, "'main' has no caller that could prove a '_Pre': check the condition in the body instead");
    }
    if (again && !key.empty()) {
        String first;
        for (const StrictNote* n : old ? old->own.notes : Vec<StrictNote*>())
            for (const Expr* e : n->kind == Ann::Pre ? n->exprs : Vec<Expr*>()) {
                PreReader r{strict_.param_index, {}, 0, {-1, -1}, false, {}};
                if (!r.read(e)) first += r.key;
            }
        if (first != key)
            error(d->own.get(Ann::Pre)->loc, "this '_Pre' differs from the first declaration of '{}', which callers before this line "
                                             "were checked against: write the same condition on both", name);
    }
}

// Annotations written where nothing reads them. where: a function, variable, field, typedef, or parameter.
void Parser::strict_places(const StrictDecl& d, char where) {
    if (!strict_rules) return;
    if (soft_depth || diag_line_in_system_header(d.loc.line)) return;
    auto nothing = [&](const StrictNote* n, const char* goes) {
        error(n->loc, "'{}' does nothing here: it goes on {}", ann_info(n->kind).text, goes);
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
                        if (kind)
                            error(n->loc, "this pointer is already '{}', so '{}' does nothing: keep one", ann_info(kind->kind).text,
                                  ann_info(n->kind).text);
                        else kind = n;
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
    if (d) strict_places(*d, 'm');
    const StrictLevel* on = strict_ann(sd);
    const bool tagged = sd->is_union && on && on->has(Ann::TaggedBy);
    const StrictNote* when = d ? d->own.get(Ann::When) : nullptr;
    if (when && !tagged)
        error(when->loc, "'_When' does nothing here: it goes on a member of a '_Tagged_by' union");
    if (!when && tagged)
        error(loc, "member '{}' of a tagged union does not say when it is live: add '_When(VALUE)' with the tag values for which it "
                   "holds data", String(interner().name(name)));
}

// Once a struct is complete, the tags of the unions in it.
void Parser::strict_tags(const StrictTables::Frame& f) {
    if (!strict_rules) return;
    if (soft_depth) return;
    for (auto& [members, note] : f.tags) {
        if (note->exprs.empty() || note->exprs[0]->kind != ExprKind::Var) continue; // reported already
        const Var* tag = note->exprs[0]->var;
        const auto [in, field] = strict_field_of(tag);
        const String name(interner().name(tag->name));
        if (!in) {
            error(note->loc, "the struct has no field '{}' for the union's tag: name the field that holds it", name);
            continue;
        }
        if (!tag->ty->is_integer())
            error(tag->loc, "the tag '{}' must be an integer or enum field, so its value can say which member is live", name);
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
                            error(when->loc, "tag value {} is claimed by both '{}' and '{}': each value must name one live member",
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
                error(s->loc, "this switch on '{}' does not handle {}, a tag value of the union it describes: add 'case {}:' or 'default:'",
                      String(interner().name(t.field)), name, name);
    }
}

void Parser::strict_ban_end() {
    if (!strict_rules) return;
    if (!strict_ban_) return;
    for (auto& [n, loc] : strict_ban_->owners) {
        const Entry* e = n->args.empty() ? nullptr : lookup(n->args[0].sym);
        if (!e || e->kind != EntryKind::Func)
            error(loc, "'_Owned_by({})' names a function that is not declared: name the function that frees this", n->text);
    }
}

// ---- Conversions between pointers

// Whether values of this type hold no pointers and no other type whose bytes
// can't be just anything, at any depth.
bool Parser::strict_plain(const Type* t, bool void_is) const {
    switch (t->kind) {
        case TypeKind::Void: return void_is;
        case TypeKind::Bool: return false;
        case TypeKind::Array: return strict_plain(t->base, void_is);
        case TypeKind::Struct:
            if (!t->sd || !t->sd->complete) return false;
            for (const Field& f : t->sd->fields) {
                if (!strict_plain(f.ty, void_is)) return false;
                const StrictDecl* d = f.ty->kind == TypeKind::Array ? strict_ann(t->sd, f) : nullptr;
                // One of its bytes is the terminator.
                if (d && (d->type.array.has(Ann::NullTerminated) || d->type.array.has(Ann::TerminatedBy))) return false;
            }
            return true;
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
        usize before = out.size();
        for (const Field& f : t->sd->fields) strict_reads(f.ty, out);
        if (out.size() > before && !t->sd->is_union) add(t->sd);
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
            case ExprKind::AddrOf:
                // An array's elements are at the level the array is.
                if (e->a->ty->kind != TypeKind::Array || e->ty->base->kind == TypeKind::Array) --shift;
                else --shift;
                e = e->a;
                continue;
            case ExprKind::Cast:
            case ExprKind::Add:
            case ExprKind::Sub:
            case ExprKind::Assign:
                if (!e->a || (e->kind == ExprKind::Cast && !e->a->ty->is_ptr() && e->a->ty->kind != TypeKind::Array && e->a->ty->kind != TypeKind::Func))
                    return {};
                e = e->a;
                continue;
            case ExprKind::Comma:
            case ExprKind::Cond: e = e->b; continue;
            default: break;
        }
        return {t, shift};
    }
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

bool Parser::strict_convert(Expr* e, Type* to, SrcLoc loc, bool written) {
    if (soft_depth || in_runtime() || to->kind != TypeKind::Ptr || to->mem_of || to->nullp || e->kind == ExprKind::InitList) return false;
    const Expr* src = e;
    while (src->kind == ExprKind::Cast && src->ty == e->ty && src->a->ty == e->ty) src = src->a;
    Type* from = e->ty;
    if (e->kind == ExprKind::FuncRef) from = ptr(visible_func_type(e->fn));
    else if (from->kind == TypeKind::Func || from->kind == TypeKind::Array) from = ptr(from->kind == TypeKind::Func ? from : from->base);
    auto refuse = [&](const String& text) {
        if (strict_refuses(loc)) error(loc, "{}", text);
        return true;
    };
    Type* tb = Types::unqual(to->base);
    if (from->is_integer()) {
        i64 v;
        if (!written || tb->kind == TypeKind::Void || (constant_int(e, &v) && v == 0)) return false;
        return refuse("converting '" + Types::display(from) + "' to '" + Types::display(to) + "' makes up an address, and nothing checks what is "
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
            return refuse("the address of a field of the packed '" + String(interner().name(packed->name)) + "' may not be aligned for '"
                          + Types::display(to) + "': copy the field to a variable and pass that one's address");
        const StructDef* u = nullptr;
        if (const Type* m = tb->kind != TypeKind::Void ? strict_union_member(at, &u) : nullptr)
            return refuse("this address is of a member ('" + Types::display(m) + "') of a union whose members have different types, and the "
                          "compiler takes pointers to them as never pointing at the same memory: copy the member to a variable");
    }

    const bool string = !cxx() && string_literal_type(src);
    const bool from_const = from->const_pointee || (from->pcv & Type::cv_const) || string || (at && c_const_obj(at));
    if (from_const && !(to->const_pointee || (to->pcv & Type::cv_const)) && tb->kind != TypeKind::Func)
        return refuse("this removes 'const' from the memory pointed to, which must not change: make the new pointer point to const, or "
                      "copy the data");

    const Expr* bare = src;
    while (bare->kind == ExprKind::Cast && bare->a->ty->is_ptr()) bare = bare->a;
    if (const Func* named = strict_named(bare))
        if (const StrictDecl* d = strict_ann(named); d && d->own.has(Ann::Pre))
            return refuse("'" + String(name_of(named)) + "' has a '_Pre', which a call through a pointer would not prove: point to a "
                          "function without one that checks the condition itself");

    if (tb->kind == TypeKind::Void) {
        // In a body, StrictBody knows whether it is only for one call.
        if (!fn_ && !(to->const_pointee || (to->pcv & Type::cv_const)) && fb->kind != TypeKind::Func && !strict_plain(fb, true)
            && !null_ptr_const(src))
            return refuse("'" + Types::display(fb) + "' holds pointers, and as a 'void *' kept here nothing would stop its bytes from being "
                          "overwritten: keep the typed pointer, or use 'const void *'");
        return false;
    }
    if (null_ptr_const(src)) return false;
    // FTLC's own headers define FILE. A header that declares it another way, as an incomplete struct, means the same one.
    auto library = [](const Type* a, const Type* b) {
        return a->kind == TypeKind::Struct && b->kind == TypeKind::Struct && interner().name(a->sd->name) == "__ftl_FILE" && !b->sd->complete;
    };
    if (library(fb, tb) || library(tb, fb)) return true;
    const String how = "converting '" + Types::display(from) + "' to '" + Types::display(to) + "'";
    if (fb->kind == TypeKind::Func && tb->kind == TypeKind::Func) {
        // A cast is the only way past the compiler's own check of the two types.
        if (written && !c_types_compatible(fb, tb))
            return refuse(how + " can treat memory as the wrong type: write the function with the parameters and result the pointer's type has");
        return false;
    }

    if (fb->kind == TypeKind::Void) {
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
                    return why = "this memory may not be aligned for '" + Types::display(tb) + "', which needs " + std::to_string(tb->align)
                               + " bytes: pass '_Alignof(" + Types::display(tb) + ")' as the alignment",
                           false;
            }
            if (tb->align > 16 && !(pr && (pr->bits & PromAllocAlign)) && n != "aligned_alloc")
                return why = "'" + Types::display(tb) + "' needs more alignment than 'malloc' gives, so this pointer may be misaligned: use "
                             "'aligned_alloc'", false;
            const bool holds = !plain_to;
            if (n == "malloc" || n == "calloc") return true;
            if (n == "aligned_alloc" || n == "realloc" || n == "reallocarray") {
                if (n != "aligned_alloc" && !x->args().empty() && !null_ptr_const(x->args()[0])) {
                    const Expr* old = x->args()[0];
                    while (old->kind == ExprKind::Cast && old->a->ty->is_ptr()) old = old->a;
                    Type* ob = old->ty->is_ptr() ? Types::unqual(old->ty->base) : nullptr;
                    if (!ob || !(same_type(ob, tb) || (strict_plain(ob) && plain_to && strict_may_alias(ob, tb)))) return false;
                }
                if (holds)
                    why = "'" + Types::display(tb) + "' holds pointers, and the memory '" + String(n) + "' " + (n == "aligned_alloc" ? "returns" : "adds")
                        + " is not zeroed: use 'calloc', and copy the elements one by one";
                return !holds;
            }
            return pr && (pr->bits & PromAllocSize);
        };
        if (fresh(fresh, src)) return true;
        return refuse(why.empty() ? wrong : why);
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
                    return refuse(how + " can treat memory as the wrong type, since only one of them says the pointer inside may be null: use "
                                        "the same nullability on both");
        }
        return !cxx() && fb != tb;
    }
    if (!strict_plain(fb) || !strict_plain(tb))
        return refuse(how + " can treat memory as the wrong type: use the type the memory was made with, or copy the fields you need");
    if (tb->align > fb->align || (tb->size > fb->size && strict_single(src)))
        return refuse(how + " can treat memory as the wrong type, because the new type is larger or needs stricter alignment: copy the bytes "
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
        return refuse("the compiler takes '" + Types::display(fb) + "' and '" + Types::display(tb) + "' pointers as never pointing to the same "
                      "memory, so a read through one can miss a write through the other: copy the value into a variable of the new type");
    }
    return false;
}

// A call through a pointer knows only the pointer's type, so a function may be
// stored only in one that makes the same promises.
void Parser::strict_fn_convert(const StrictType* to, const Expr* e) {
    while (e->kind == ExprKind::Cast && !strict_.casts.contains(e)) e = e->a;
    if (e->kind == ExprKind::Cond) return strict_fn_convert(to, e->b), strict_fn_convert(to, e->c);
    if (e->kind == ExprKind::Comma) return strict_fn_convert(to, e->b);
    const Type* t = e->kind == ExprKind::FuncRef ? e->fn->ty : e->ty->kind == TypeKind::Ptr ? e->ty->base : e->ty;
    if (t->kind != TypeKind::Func || null_ptr_const(e)) return;
    const StrictPlace p = strict_place(e);
    static const StrictFn none;
    const StrictFn &src = p.t && p.t->fn ? *p.t->fn : none, &dst = to && to->fn ? *to->fn : none;
    static const StrictType bare;
    auto nullable = [](const StrictType& x) { return !x.levels.empty() && x.levels[0].has(Ann::Nullable); };
    auto kinds = [](const StrictType& x, usize k) {
        u64 set = 0;
        for (Ann a : {Ann::Owned, Ann::OwnedBy, Ann::Static, Ann::Unchecked, Ann::Empties, Ann::InPool, Ann::InPoolOf, Ann::ResetsPool})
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
            return error(e->loc, "parameter {} of this function has different ownership or bounds annotations than the pointer's type: write the "
                                 "same ones on both", i + 1);
        if (t->params[i]->is_ptr() && nullable(d) && !nullable(s))
            return error(e->loc, "parameter {} of this function can't be null, but the pointer's type lets a caller pass null: write "
                                 "'_Nullable' on the parameter and test it, or remove it from the pointer's type", i + 1);
    }
    if (differ(src.ret, dst.ret))
        return error(e->loc, "the result of this function has different ownership or bounds annotations than the pointer's type: write the same "
                             "ones on both");
    if (t->base->is_ptr() && nullable(src.ret) && !nullable(dst.ret))
        error(e->loc, "this function may return null, but the pointer's type says its result is never null: write '_Nullable' on the "
                      "result in the pointer's type");
}

// ---- Function bodies

struct Parser::StrictBody {
    Parser& p;
    Func* f;
    UnorderedSet<const void*> seen;

    void stmt(const Stmt* s) {
        if (!s || !seen.insert(s).second) return;
        if (!p.strict_in_unsafe(s)) {
            if (s->kind == StmtKind::Switch) p.strict_switch(s);
            if (s->kind == StmtKind::Return && s->expr) store(f->ty->base, p.strict_return(f), s->expr);
        }
        expr(s->expr), stmt(s->init), stmt(s->body), stmt(s->else_stmt()), expr(s->step_expr());
        for (const Stmt* x : s->list()) stmt(x);
    }
    void expr(const Expr* e) {
        if (!e || !seen.insert(e).second) return;
        if (!p.strict_in_unsafe(e)) check(e);
        expr(e->a), expr(e->b), expr(e->third());
        for (const Expr* x : e->args()) expr(x);
        stmt(e->body_stmt());
    }

    // A value goes somewhere it outlives the expression: a variable, a field, a result, or a call through a pointer.
    void store(const Type* to, const StrictType* ann, const Expr* v) {
        if (to->kind != TypeKind::Ptr) return;
        if (to->base->kind == TypeKind::Func) return p.strict_fn_convert(ann, v);
        if (to->base->kind == TypeKind::Void && !(to->const_pointee || (to->pcv & Type::cv_const))) keeps_void(v);
    }
    void keeps_void(const Expr* v) {
        const Expr* top = v;
        while (v->kind == ExprKind::Cast && v->a->ty->is_ptr() && v->ty->base->kind == TypeKind::Void) v = v->a;
        if (v->kind == ExprKind::Cond) return keeps_void(v->b), keeps_void(v->c);
        if (v->kind == ExprKind::Comma) return keeps_void(v->b);
        if (!v->ty->is_ptr() || p.null_ptr_const(v)) return;
        const Type* b = v->ty->base;
        if (b->kind == TypeKind::Void || b->kind == TypeKind::Func || p.strict_plain(b, true)) return;
        error(top->loc, "'{}' holds pointers, and as a 'void *' kept here nothing would stop its bytes from being overwritten: keep the "
                        "typed pointer, use 'const void *', or convert it in the call that needs it", Types::display(b));
    }

    void check(const Expr* e) {
        switch (e->kind) {
            case ExprKind::Var:
                if (p.strict_register(e->var))
                    error(e->loc, "'{}' is a CPU register, which compiled code uses for its own purposes, so a write to it can corrupt any "
                                  "function: annotate its declaration and each use of it '__unsafe'", String(interner().name(e->var->name)));
                break;
            case ExprKind::Assign: {
                const StrictPlace at = p.strict_place(e->a);
                store(e->a->ty, at.level == 0 ? at.t : nullptr, e->b);
                break;
            }
            case ExprKind::Cast:
                if (const StrictDecl* d = p.strict_cast_ann(e); d && e->ty->is_ptr() && e->ty->base->kind == TypeKind::Func)
                    p.strict_fn_convert(&d->type, e->a);
                break;
            case ExprKind::Call: {
                const Type* fty = e->fn ? e->fn->ty : e->a ? (e->a->ty->is_ptr() ? e->a->ty->base : e->a->ty) : nullptr;
                const StrictPlace callee = e->fn || !e->a ? StrictPlace{} : p.strict_place(e->a);
                for (usize i = 0; fty && i < e->args().size() && i < fty->params.size(); ++i) {
                    const Type* to = fty->params[i];
                    const StrictType* ann = e->fn ? p.strict_param(e->fn, i)
                        : callee.t && callee.t->fn && i < callee.t->fn->params.size() ? &callee.t->fn->params[i] : nullptr;
                    if (!e->fn || (to->is_ptr() && to->base->kind == TypeKind::Func)) store(to, ann, e->args()[i]);
                }
                break;
            }
            case ExprKind::Member: member(e); break;
            default: break;
        }
    }

    // One member's bytes read as another's: if the member read holds pointers, that makes one up.
    void member(const Expr* e) {
        const StructDef* u = e->a->ty->is_struct() ? e->a->ty->sd : nullptr;
        if (!u || p.strict_plain(e->ty, true)) return;
        const Field* f = nullptr;
        for (const Field& x : u->fields)
            if ((u->is_union || x.in_union) && x.offset == u32(e->ival) && x.ty == Types::unqual(e->ty)) f = &x;
        for (const Field& o : u->fields)
            if (f && (u->is_union || (o.in_union && o.anon_of == f->anon_of)) && !p.same_type(o.ty, f->ty))
                return error(e->loc, "'{}' is a member of a union whose members have different types, so reading it can read memory as a pointer "
                                     "it does not hold: use a struct with one field per member", String(interner().name(f->name)));
    }
};

void Parser::strict_ban_function(Func* f, Stmt* body) {
    if (!strict_rules || in_runtime() || strict_unsafe(f) || diag_line_in_system_header(f->def_loc.line)) return;
    StrictBody{*this, f, {}}.stmt(body);
}

}
