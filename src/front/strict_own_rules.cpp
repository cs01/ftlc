// MIT License, see LICENSE
// --strict ownership: what the types and declarations of a file say, what the
// C library's functions do, and the rules a declaration alone can break.

#include "front/strict_own.h"

namespace Ftl {

// ---- Types

bool OwnRules::same(const Type* a, const Type* b) {
    for (;;) {
        if (!a || !b) return a == b;
        if (a == b) return true;
        if (a->kind == TypeKind::Ref) a = a->base;
        if (b->kind == TypeKind::Ref) b = b->base;
        if (a->is_arith() && b->is_arith()) return a->size == b->size && a->is_float() == b->is_float() && a->is_unsigned() == b->is_unsigned();
        if (a->kind != b->kind) return false;
        if (a->kind == TypeKind::Struct) return a->sd == b->sd;
        if (a->kind == TypeKind::Func) {
            if (a->variadic != b->variadic || a->params.size() != b->params.size()) return false;
            for (usize i = 0; i < a->params.size(); ++i)
                if (!same(a->params[i], b->params[i])) return false;
        } else if (a->kind == TypeKind::Array) {
            if (a->count != b->count) return false;
        } else if (a->kind != TypeKind::Ptr) {
            return true;
        }
        a = a->base, b = b->base;
    }
}

OwnKind OwnRules::kind(OwnT a) {
    a = elem(a);
    const StrictLevel* l = ptr(a) ? level(a) : nullptr;
    if (!l) return OwnKind::None;
    for (const StrictNote* n : l->notes)
        switch (n->kind) {
            case Ann::Owned:
            case Ann::OwnedBy: return OwnKind::Owned;
            case Ann::Static: return OwnKind::Static;
            case Ann::Unchecked: return OwnKind::Unchecked;
            case Ann::Empties: return OwnKind::Empties;
            case Ann::InPool: return OwnKind::InPool;
            case Ann::InPoolOf: return OwnKind::InPoolOf;
            case Ann::ResetsPool: return OwnKind::ResetsPool;
            default: break;
        }
    return OwnKind::None;
}
String OwnRules::owned_by(OwnT a) {
    a = elem(a);
    const StrictLevel* l = ptr(a) ? level(a) : nullptr;
    const StrictNote* n = l ? l->get(Ann::OwnedBy) : nullptr;
    return !n || n->text == "free" ? String() : n->text;
}
bool OwnRules::nullable(OwnT a) {
    const StrictLevel* l = ptr(a) ? level(a) : nullptr;
    return l && (l->has(Ann::Nullable) || l->has(Ann::NullUnspecified));
}
String OwnRules::mark(OwnT a) {
    static const char* const names[] = {"", "owned", "static", "unchecked", "empties", "in_pool", "in_pool_of", "resets_pool"};
    String s = names[int(kind(a))];
    if (String by = owned_by(a); !by.empty()) s += "(" + by + ")";
    return s;
}
OwnT OwnRules::field(const StructDef* sd, usize i) const {
    const Field& f = sd->fields[i];
    const StrictDecl* d = p.strict_ann(sd, f);
    return {f.ty, d ? &d->type : nullptr, 0};
}
bool OwnRules::mine(const StructDef* sd) const {
    if (sd && described.contains(sd)) return true;
    const usize at = !sd ? 0 : sd->def_pos ? sd->def_pos : sd->decl_pos;
    return at >= p.user_start_ && at < p.toks_.size() && mine(p.toks_[at].loc());
}
bool OwnRules::mine(const Func* f) const {
    auto it = of.find(f);
    if (it == of.end()) return !f->runtime && mine(f->loc);
    return !decls[it->second.back()].system;
}
bool OwnRules::ours(const Func* f) const { return f && mine(f) && !compiler_knows(name(f)); }

bool OwnRules::has_owners(OwnT a) const {
    a = elem(a);
    if (!a) return false;
    if (a.t->is_ptr()) return true;
    const StructDef* sd = rec(a.t);
    if (!sd || !sd->complete || !mine(sd)) return false;
    for (usize i = 0; i < sd->fields.size(); ++i)
        if (has_owners(field(sd, i))) return true;
    return false;
}
bool OwnRules::can_free(OwnT a) const {
    a = elem(a);
    if (!a) return false;
    if (fn_ptr(a)) return false;
    if (a.t->is_ptr()) {
        const OwnKind k = kind(a);
        return k != OwnKind::Static && k != OwnKind::Unchecked && k != OwnKind::InPool;
    }
    const StructDef* sd = rec(a.t);
    if (!sd) return false;
    if (sd->complete && !mine(sd)) return true;
    if (!sd->complete) return false;
    for (usize i = 0; i < sd->fields.size(); ++i)
        if (can_free(field(sd, i))) return true;
    return false;
}
bool OwnRules::holds_pointer(const Type* t, int depth) const {
    while (t && t->kind == TypeKind::Array) t = t->base;
    if (!t) return false;
    if (t->is_ptr()) return t->base->kind != TypeKind::Func;
    const StructDef* sd = rec(t);
    if (!sd) return false;
    if (!sd->complete || depth >= 8) return true;
    return any_of(sd->fields, [&](const Field& f) { return holds_pointer(f.ty, depth + 1); });
}
i32 OwnRules::pool_of(const StructDef* sd, usize i) const {
    OwnT a = field(sd, i);
    const StrictLevel* l = kind(a) == OwnKind::InPoolOf ? level(elem(a)) : nullptr;
    const StrictNote* n = l ? l->get(Ann::InPoolOf) : nullptr;
    if (!n) return -1;
    for (usize k = 0; k < sd->fields.size(); ++k)
        if (interner().name(sd->fields[k].name) == n->text) return i32(k);
    return -2;
}
Vec<i32> OwnRules::pool_dependents(const StructDef* sd, i32 i) const {
    Vec<i32> out;
    for (usize k = 0; sd && i >= 0 && k < sd->fields.size(); ++k)
        if (pool_of(sd, k) == i) out.push_back(i32(k));
    return out;
}
bool OwnRules::pool_rec(const StructDef* sd) const {
    if (!sd || !sd->complete) return false;
    for (usize i = 0; i < sd->fields.size(); ++i)
        if (pool_field(sd, i) || pool_struct(sd->fields[i].ty)) return true;
    return false;
}
bool OwnRules::numbers_only(const Type* t, int depth) const {
    while (t && t->kind == TypeKind::Array) t = t->base;
    if (t->is_arith()) return !t->atomic;
    const StructDef* sd = rec(t);
    return sd && sd->complete && !sd->is_union && depth < 8 && !sd->fields.empty()
        && none_of(sd->fields, [&](const Field& f) { return f.in_union || !numbers_only(f.ty, depth + 1); });
}
bool OwnRules::bytes_struct(const Type* t, int depth) const {
    while (t && t->kind == TypeKind::Array) t = t->base;
    if (t->kind == TypeKind::Bool || p.c_enum(t)) return false;
    if (t->is_arith()) return true;
    const StructDef* sd = rec(t);
    return sd && sd->complete && !sd->is_union && depth < 8 && !sd->fields.empty() && t->align == 1
        && none_of(sd->fields, [&](const Field& f) { return f.in_union || !bytes_struct(f.ty, depth + 1); });
}
const StructDef* OwnRules::view_rec(const StructDef* sd) const {
    if (!sd || !sd->complete || !mine(sd)) return nullptr;
    const StrictLevel* l = p.strict_ann(sd);
    return l && l->has(Ann::View) ? sd : nullptr;
}
bool OwnRules::indirect_view(const Type* t) const {
    bool through = false;
    for (; t && (t->is_ptr() || t->kind == TypeKind::Array); t = t->base) through = true;
    return through && view(t);
}
Vec<i32> OwnRules::view_pointers(const StructDef* sd) {
    Vec<i32> out;
    for (usize i = 0; sd && i < sd->fields.size(); ++i)
        if (sd->fields[i].ty->is_ptr() && sd->fields[i].ty->base->kind != TypeKind::Func) out.push_back(i32(i));
    return out;
}
bool OwnRules::marks(OwnT fp, Vec<String>& out) const {
    if (!fn_ptr(fp) || fp.t->base->variadic) return false;
    auto add = [&](OwnT a, bool param) {
        if (!a.t || a.t->kind == TypeKind::Void) return out.push_back(""), true;
        if (indirect_view(a.t)) return false;
        if (param && to_unchecked(a)) return out.push_back("to unchecked"), true;
        if (a.t->is_ptr() ? a.t->base->is_ptr() || fn_ptr(a) : has_owners(a)) return false;
        return out.push_back(mark(a)), true;
    };
    for (usize i = 0; i < fp.t->base->params.size(); ++i)
        if (!add(param(fp, i), true)) return false;
    return add(ret(fp), false);
}
bool OwnRules::shareable(OwnT a) const {
    a = elem(a);
    const StructDef* sd = rec(a.t);
    if (!sd || !sd->complete || !mine(sd) || sd->is_union) return false;
    for (usize i = 0; i < sd->fields.size(); ++i) {
        const OwnT f = field(sd, i), e = elem(f);
        const bool ok = !has_owners(f) || shareable(f) || (fn_ptr(e) && marks(e))
            || (kind(f) == OwnKind::Unchecked && ptr(e) && !e.t->base->is_ptr())
            || (kind(f) == OwnKind::Static && ptr(e) && !has_owners(to(e)));
        if (!ok || (sd->fields[i].in_union && has_owners(f))) return false;
    }
    return true;
}
bool OwnRules::table(OwnT a, bool is_const) const {
    const OwnT e = elem(a);
    for (const Type* t = a.t; t; t = t->kind == TypeKind::Array ? t->base : nullptr) is_const |= bool(t->cv & Type::cv_const);
    if (!is_const) return false;
    if (fn_ptr(e)) return marks(e);
    if (e.t->is_ptr()) return !e.t->base->is_ptr() && !owned(e) && (!has_owners(to(e)) || table(to(e), to_const(e)));
    const StructDef* sd = rec(e.t);
    if (!sd || !sd->complete || !mine(sd) || sd->is_union) return false;
    for (usize i = 0; i < sd->fields.size(); ++i) {
        const OwnT f = field(sd, i);
        if (has_owners(f) && kind(f) != OwnKind::Static && !(fn_ptr(f) && marks(f))) return false;
    }
    return true;
}
bool OwnRules::capability(const Type* t) const {
    const StructDef* sd = rec(t);
    const StrictLevel* l = sd ? p.strict_ann(sd) : nullptr;
    return l && l->has(Ann::Capability);
}
bool OwnRules::all_atomic(const Type* t) const {
    while (t->kind == TypeKind::Array) t = t->base;
    if (t->atomic) return true;
    const StructDef* sd = rec(t);
    return sd && sd->complete && !sd->fields.empty()
        && none_of(sd->fields, [&](const Field& f) { return f.bit_width || !all_atomic(f.ty); });
}
bool OwnRules::holds_sync(const Type* t) const {
    while (t && t->kind == TypeKind::Array) t = t->base;
    if (!rec(t)) return false;
    if (capability(t)) return true;
    return t->sd->complete && any_of(t->sd->fields, [&](const Field& f) {
        const Type* e = f.ty;
        while (e->kind == TypeKind::Array) e = e->base;
        return e->atomic || holds_sync(e);
    });
}
bool OwnRules::owned_everywhere(OwnT a) const {
    for (a = elem(a); ptr(a); a = to(a))
        if (!fn_ptr(a) && !owned(a)) return false;
    return true;
}
Pair<const StructDef*, i32> OwnRules::borrow_in(OwnT a, int depth) const {
    a = elem(a);
    const StructDef* sd = rec(a.t);
    if (!sd || !sd->complete) return {nullptr, -1};
    if (depth > 8) return {sd->fields.empty() ? nullptr : sd, 0};
    for (usize i = 0; i < sd->fields.size(); ++i) {
        const OwnT f = elem(field(sd, i));
        if (fn_ptr(f)) continue;
        const OwnKind k = kind(f);
        if (ptr(f) && k != OwnKind::Owned && k != OwnKind::Static) return {sd, i32(i)};
        if (ptr(f) && k == OwnKind::Static) continue;
        if (auto in = borrow_in(ptr(f) ? to(f) : f, depth + 1); in.first) return in;
    }
    return {nullptr, -1};
}

// ---- Functions

bool OwnRules::pool_allocator(const Func* f) const {
    return kind(ret(f)) == OwnKind::InPool && any_decl(f, [](const OwnFnDecl& d) { return d.plain_malloc; });
}
static i32 own_named_param(const Func* f, OwnT a) {
    if (OwnRules::kind(a) != OwnKind::InPoolOf) return -1;
    const StrictNote* n = OwnRules::level(OwnRules::elem(a))->get(Ann::InPoolOf);
    if (a.s)
        for (const Expr* e : n->exprs)
            if (e->kind == ExprKind::Var && !e->var->global) {
                for (usize i = f->hidden; i < f->params.size(); ++i)
                    if (f->params[i]->name == e->var->name) return i32(i - f->hidden);
            }
    return -2;
}
i32 OwnRules::pool_param(const Func* f, i32 i) const {
    if (i >= i32(params(f))) return -1;
    const OwnT a = i < 0 ? ret(f) : param(f, usize(i));
    if (kind(a) != OwnKind::InPoolOf) return -1;
    const StrictNote* n = level(elem(a))->get(Ann::InPoolOf);
    for (const Expr* e : n->exprs)
        if (const int k = e->kind == ExprKind::Var ? p.strict_param_index(e->var) : -1; k >= 0) return k;
    return own_named_param(f, a);
}
i32 OwnRules::pool_root(const Func* f, i32 i) const {
    i32 k = pool_param(f, i);
    for (usize n = 0; k >= 0 && n <= params(f); ++n) {
        const i32 next = pool_param(f, k);
        if (next == -1) return k;
        k = next;
    }
    return k < 0 ? k : -3;
}
bool OwnRules::pool_block_param(const Func* f, i32 k) const {
    if (k < 0 || usize(k) >= params(f)) return false;
    const OwnT a = param(f, usize(k));
    return pool_param(f, k) != -1 || (ptr(a) && pool_struct(a.t->base));
}
bool OwnRules::named_pool(const Func* f, u32 i) const {
    for (i32 k = -1; k < i32(params(f)); ++k)
        if (pool_param(f, k) == i32(i)) return true;
    return false;
}
// A types file's declaration of a library function is the contract its calls are checked against.
bool OwnRules::contracted(const Func* f) const {
    if (!f || library(name(f)) != OwnLib::None) return false;
    bool system = false, types = false;
    any_decl(f, [&](const OwnFnDecl& d) { return system |= d.system, types |= d.types_file, false; });
    return types && (system || !defined.contains(f));
}
Optional<OwnCallback> OwnRules::callback(const Func* f) const {
    const OwnFnDecl* at = nullptr;
    bool stays = false;
    any_decl(f, [&](const OwnFnDecl& d) {
        if (d.cb != -1) at = &d;
        return false;
    });
    if (!at) return {};
    const usize n = params(f);
    if (at->cb < 0 || at->cb_user < 0 || usize(at->cb) >= n || usize(at->cb_user) >= n) return {};
    const OwnT user = param(f, usize(at->cb_user)), cb = param(f, usize(at->cb));
    auto is_void_ptr = [](OwnT a) { return ptr(a) && a.t->base->kind == TypeKind::Void; };
    if (!is_void_ptr(user) || !fn_ptr(cb) || usize(at->cb_pos) >= cb.t->base->params.size()) return {};
    const OwnT got = param(cb, usize(at->cb_pos));
    if (!is_void_ptr(got) || (nullable(user) && !nullable(got))) return {};
    if (const StrictDecl* d = p.strict_ann(f); d && d->type.fn && usize(at->cb) < d->type.fn->params.size())
        if (const StrictType& t = d->type.fn->params[usize(at->cb)]; !t.levels.empty()) stays = t.levels[0].has(Ann::Noescape);
    return OwnCallback{u32(at->cb), u32(at->cb_user), u32(at->cb_pos), !stays};
}

// '__builtin___memcpy_chk' and 'memcpy' are one function.
StringView OwnRules::plain(StringView n) {
    if (n.starts_with("__builtin_")) {
        n.remove_prefix(10);
        if (n.starts_with("___")) n.remove_prefix(3);
    }
    if (n.ends_with("_chk")) n.remove_suffix(4);
    return n;
}
bool OwnRules::errno_fn(StringView n) { return library(n) == OwnLib::Static; }
OwnLib OwnRules::library(StringView n) {
    const Libc::Fn* f = Libc::find(plain(n));
    return f ? f->own : OwnLib::None;
}
StringView OwnRules::closer(StringView n) {
    const Libc::Fn* f = Libc::find(plain(n));
    return f ? f->closer : StringView();
}
// The names a compiler knows as the C library's whatever declares them.
bool OwnRules::compiler_knows(StringView n) {
    return n.starts_with("__builtin_") || Libc::has(n, Libc::CompilerKnows);
}

OwnLib OwnRules::contract(const Func* f, u32& arg, Vec<String>& closers, String& family) const {
    if (until_next_call(f)) return OwnLib::UntilNextCall;
    bool takes = false;
    any_decl(f, [&](const OwnFnDecl& d) {
        for (const String& c : d.closers)
            if (!contains(closers, c)) closers.push_back(c);
        if (!d.takes.empty()) takes = true, arg = d.takes_arg, family = d.takes;
        return false;
    });
    if (!closers.empty()) return OwnLib::Owner;
    if (takes) return OwnLib::Frees;
    if (auto it = dealloc_arg.find(String(name(f))); it != dealloc_arg.end())
        return arg = it->second, family = String(name(f)), OwnLib::Frees;
    return OwnLib::None;
}
bool OwnRules::returns_owner(const Func* f) const {
    if (!f) return false;
    if (owned(ret(f)) || any_decl(f, [](const OwnFnDecl& d) { return !d.closers.empty(); })) return true;
    if (!compiler_knows(name(f)) && mine(f)) return false;
    const OwnLib k = library(name(f));
    return k == OwnLib::Owner || k == OwnLib::ZeroedOwner || k == OwnLib::Reallocs;
}

// '#pragma clang safe_c types': the header's declarations of library functions are contracts, believed as written.
bool OwnRules::pragma_file(SrcLoc loc, StringView word) {
    const char* f;
    u32 l;
    map_line(loc.line, &f, &l, false);
    auto [it, fresh] = pragma_files.try_emplace(String(word) + String(f), false);
    if (fresh) {
        String text;
        if (read_regular_file(String(f), text))
            for (usize b = 0; b < text.size() && !it->second;) {
                const usize e = min(text.find('\n', b), text.size());
                while (b < e && std::isspace(u8(text[b]))) ++b;
                if (b < e && text[b] == '#') {
                    String words;
                    for (char c : StringView(text).substr(b, e - b))
                        if (!std::isspace(u8(c))) words += c;
                    it->second = words == "#pragmaclangsafe_c" + String(word);
                }
                b = e + 1;
            }
    }
    return it->second;
}

// The name of each parameter as this declaration writes it, 0 for none.
static Vec<OwnFnDecl::Name> own_param_names(const Vec<Token>& t, usize at, usize end) {
    Vec<OwnFnDecl::Name> names;
    OwnFnDecl::Name name;
    bool type = false;
    int depth = 0;
    for (usize k = at; k < end; ++k) {
        const Tok kd = t[k].kind;
        if (kd == Tok::LParen || kd == Tok::LBrack || kd == Tok::LBrace) {
            // An attribute or an annotation with arguments, not a name.
            if (depth++ == 1 && kd == Tok::LParen) name = {};
        } else if (kd == Tok::RParen || kd == Tok::RBrack || kd == Tok::RBrace) {
            if (--depth == 0) break;
        } else if (depth == 1) {
            if (kd == Tok::Comma) names.push_back(exchange(name, {})), type = false;
            else if (kd == Tok::Star) name = {}, type = true;
            else if (kd == Tok::Ident && type) name = {t[k].sym, t[k].loc()};
            else if (kd != Tok::KwConst) type = true;
        }
    }
    names.push_back(name);
    return names;
}

// What Safe C checks as each declaration is read, so also when the file has other errors.
void OwnRules::check_declared(const OwnFnDecl& d) {
    const StringView n = name(d.f);
    const auto mine_now = [&](const OwnFnDecl& x) { return !x.system && !x.body; };
    // Such a declaration says what it likes about how much memory the function touches; the header's is right.
    if (strict_redeclared && mine_now(d) && compiler_knows(n)) {
        bool counted = false;
        const Ann counts[] = {Ann::CountedBy, Ann::CountedByOrNull, Ann::SizedBy, Ann::SizedByOrNull, Ann::EndedBy};
        const auto has = [&](const StrictType& x) {
            for (Ann a : counts) counted |= !x.levels.empty() && x.levels[0].has(a);
        };
        if (d.d && d.d->type.fn) {
            has(d.d->type.fn->ret);
            for (const StrictType& x : d.d->type.fn->params) has(x);
        }
        const char* file;
        u32 line;
        map_line(d.loc.line, &file, &line, false);
        // The compiler's own safec.h restates these for C libraries that annotate nothing.
        if ((counted || Libc::has(n, Libc::HeaderDeclares)) && !StringView(file).ends_with("strict/include/safec.h"))
            strict_error(d.loc, SafeC::TrustedPromise,
                         "'{}' is a library function: include its header, whose declaration says how much memory it touches", n);
    }
    // A types file with two parameters swapped would put each contract on the wrong one.
    for (u32 k : of[d.f]) {
        const OwnFnDecl& o = decls[k];
        if (&o == &d || o.types_file == d.types_file || o.names.size() != d.names.size()) continue;
        const OwnFnDecl& types = d.types_file ? d : o;
        const OwnFnDecl& library = d.types_file ? o : d;
        const auto bare = [](OwnFnDecl::Name a) {
            StringView x = a.sym ? interner().name(a.sym) : StringView();
            while (x.starts_with('_')) x.remove_prefix(1);
            while (x.ends_with('_')) x.remove_suffix(1);
            return x;
        };
        for (usize i = 0; i < types.names.size(); ++i) {
            const StringView x = bare(types.names[i]);
            if (x.empty() || bare(library.names[i]) == x) continue;
            for (usize j = 0; j < library.names.size(); ++j)
                if (bare(library.names[j]) == x)
                    return strict_error(types.names[i].loc, SafeC::TrustedPromise,
                                        "'{}' is parameter {} here and parameter {} in the library's own declaration of '{}': write them in its order",
                                        interner().name(types.names[i].sym), i + 1, j + 1, n);
        }
        return;
    }
}

// Reads what one declaration of f says beyond its type.
void OwnRules::declare(Func* f, usize from, const StrictDecl* d) {
    OwnFnDecl x;
    x.unsafe = d && d->own.has(Ann::Unsafe);
    x.f = f, x.d = d, x.loc = d ? d->loc : f->loc;
    const auto& t = p.toks_;
    for (usize k = from; k < p.pos_ && !d; ++k)
        if (t[k].kind == Tok::Ident && t[k].sym == f->name) {
            x.loc = t[k].loc();
            break;
        }
    for (usize k = from; k + 1 < p.pos_; ++k)
        if (t[k].kind == Tok::Ident && t[k].sym == f->name && t[k + 1].kind == Tok::LParen) {
            x.names = own_param_names(t, k + 1, p.pos_);
            break;
        }
    x.system = !mine(x.loc);
    x.body = t[p.pos_].kind == Tok::LBrace;
    x.types_file = !x.system && types_file(x.loc);
    // 'extern typeof(f) f;' writes nothing that could differ.
    for (usize k = from; k + 2 < p.pos_; ++k)
        x.same_type |= (t[k].sym == S_typeof || t[k].sym == S___typeof__ || t[k].sym == S___typeof) && t[k + 1].kind == Tok::LParen && t[k + 2].kind == Tok::Ident && t[k + 2].sym == f->name;
    x.variadic = f->ty->variadic;
    if (x.body) defined.insert(f);
    if (d && d->type.fn)
        for (const Var* v : d->type.fn->vars) x.param_locs.push_back(v ? v->loc : x.loc);
    for (usize i = x.param_locs.size() + f->hidden; i < f->params.size(); ++i) x.param_locs.push_back(f->params[i]->loc);
    auto it = std::ranges::lower_bound(p.lx_.strict_recs, u32(from), {}, &LexResult::StrictRec::at);
    for (; it != p.lx_.strict_recs.end() && it->at <= p.pos_; ++it) {
        // The compiler's own declaration of such a function has other parameters.
        if (it->kind == u8(Ann::InPoolOf) && !x.system && !x.body && compiler_knows(name(f)))
            strict_error(x.loc, SafeC::PoolLifetime,
                         "'{}' is a C library function, and its own declaration has no such '_In_pool_of' parameter: use another name", name(f));
        if (it->kind != u8(Ann::Count) || it->args.empty()) continue;
        const Token& a = it->args[0];
        StringView n = a.kind == Tok::KwConst ? StringView("const") : interner().name(a.sym);
        if (n.size() > 4 && n.starts_with("__") && n.ends_with("__")) n = n.substr(2, n.size() - 4);
        Vec<String> words;
        Vec<i64> numbers;
        bool minus = false;
        for (usize k = 1; k < it->args.size(); ++k) {
            const Token& w = it->args[k];
            if (w.kind == Tok::Ident) words.push_back(String(interner().name(w.sym)));
            if (w.kind == Tok::IntLit) numbers.push_back(minus ? -w.ival : w.ival);
            minus = w.kind == Tok::Minus;
        }
        auto family = [](String s) { return s == "malloc" ? String("free") : s; };
        if (n == "malloc") {
            if (words.empty()) x.plain_malloc = true;
            else x.closers.push_back(words[0]), x.deallocs.push_back({words[0], numbers.empty() ? 0u : u32(numbers[0] - 1)});
        } else if (n == "ownership_returns" && !words.empty()) {
            x.closers.push_back(family(words[0]));
        } else if ((n == "ownership_takes" || n == "ownership_holds") && !words.empty() && !numbers.empty()) {
            x.takes = family(words[0]), x.takes_arg = u32(numbers[0] - 1);
        } else if (n == "callback" && !it->args.empty()) {
            // The arguments may be names or numbers, one after another between commas.
            Vec<i32> at;
            for (usize k = 1; k < it->args.size(); ++k) {
                const Token& w = it->args[k];
                if (w.kind == Tok::IntLit) at.push_back(minus ? -1 : i32(w.ival - 1));
                if (w.kind == Tok::Minus) minus = true;
                else minus = false;
                if (w.kind == Tok::Ident) {
                    i32 found = -1;
                    for (usize i = f->hidden; i < f->params.size(); ++i)
                        if (f->params[i]->name == w.sym) found = i32(i - f->hidden);
                    // A prototype keeps no names: which parameter's tokens is it among?
                    usize k = from;
                    while (k < it->at && !(t[k].kind == Tok::Ident && t[k].sym == f->name)) ++k;
                    i32 nth = 0;
                    for (int depth = 0; found < 0 && ++k < it->at;) {
                        // The parameters of a parameter have names of their own.
                        if (t[k].kind == Tok::LParen && depth && t[k - 1].kind == Tok::RParen) {
                            for (int in = 1; in && ++k < it->at;) in += t[k].kind == Tok::LParen ? 1 : t[k].kind == Tok::RParen ? -1 : 0;
                        } else if (t[k].kind == Tok::LParen) ++depth;
                        else if (t[k].kind == Tok::RParen && !--depth) break;
                        else if (t[k].kind == Tok::Comma && depth == 1) ++nth;
                        else if (t[k].kind == Tok::Ident && t[k].sym == w.sym) found = nth;
                    }
                    at.push_back(found);
                }
            }
            x.cb_loc = a.loc();
            x.cb = at.empty() ? -2 : at[0];
            for (usize k = 1; k < at.size(); ++k)
                if (at[k] >= 0) x.cb_user = x.cb_user == -1 ? at[k] : -2, x.cb_pos = i32(k - 1);
        } else if (n == "pure" || n == "const") {
            x.pure = true;
        }
        if (n == "constructor" || n == "destructor") x.startup = true;
        if (n == "no_thread_safety_analysis") x.no_locks = true;
        if (n == "constructor" || n == "destructor" || n == "section" || n == "assume_aligned" || n == "no_stack_protector"
            || n == "no_thread_safety_analysis" || n.starts_with("no_sanitize"))
            x.must_check_body = true;
    }
    of[f].push_back(u32(decls.size()));
    decls.push_back(std::move(x));
    if (strict_rules && !p.cxx() && !decls.back().unsafe) check_declared(decls.back());
}
void OwnRules::collect() {
    if (exchange(collected, true)) return;
    for (const OwnFnDecl& d : decls)
        for (const auto& [n, i] : d.deallocs) dealloc_arg[n] = i;
}

// ---- Declaration rules

bool OwnRules::no_rule(const Func* f, bool report) {
    bool bad = false;
    auto it = of.find(f);
    const OwnFnDecl* d = it == of.end() ? nullptr : &decls[it->second.back()];
    auto say = [&](SrcLoc at, SafeC code, const char* text) {
        bad = true;
        if (report) strict_error(at, code, text);
    };
    const OwnT r = ret(f);
    if (ptr_ptr(r)) say(d ? d->loc : f->loc, SafeC::NoOwnershipRule,
                        "a pointer to a pointer is returned, and nothing says who owns either: return the inner pointer");
    for (usize i = 0; i < params(f); ++i) {
        const OwnT a = param(f, i);
        const SrcLoc at = d && i < d->param_locs.size() && d->param_locs[i].line ? d->param_locs[i] : d ? d->loc : f->loc;
        if (fn_ptr(a) && !marks(a))
            say(at, SafeC::FunctionType,
                "calls through this function pointer can't be checked: its parameters may not be pointers to pointers, function "
                "pointers, '...' or structs that own memory");
        else if (ptr_ptr(a) && !to_unchecked(a) && !to_static(a) && !owner_out(a) && name(f) != "main")
            say(at, SafeC::NoOwnershipRule, "nothing says who owns what this pointer to a pointer leads to: pass the struct that holds the pointer");
    }
    return bad;
}

void OwnRules::check_function(const OwnFnDecl& d, const OwnFnDecl* before) {
    const Func* f = d.f;
    const OwnT r = {f->ty->base, d.d && d.d->type.fn ? &d.d->type.fn->ret : nullptr, 0};
    auto par = [&](const OwnFnDecl& x, usize i) {
        OwnT a = param(f, i);
        a.s = x.d && x.d->type.fn && i < x.d->type.fn->params.size() ? &x.d->type.fn->params[i] : nullptr;
        return a;
    };
    const usize n = params(f);
    auto at = [&](usize i) { return i < d.param_locs.size() && d.param_locs[i].line ? d.param_locs[i] : d.loc; };
    if (!unsafe(f)) no_rule(f, true);
    if (ptr(r) && kind(r) == OwnKind::Static && static_owns(to(r)))
        strict_error(d.loc, SafeC::StaticOnly,
                     "a '_Static' result points to a struct that owns memory, which its owner could free: return something that owns nothing");
    auto is_borrow = [&](OwnT a) {
        const OwnKind k = kind(a);
        return view(a.t) || (ptr(a) && !fn_ptr(a) && k != OwnKind::Owned && k != OwnKind::Unchecked && k != OwnKind::Static);
    };
    i32 first = -1;
    for (usize i = 0; i < n && first < 0; ++i)
        if (is_borrow(par(d, i))) first = i32(i);
    const StructDef* rv = view(r.t);
    if (indirect_view(r.t)) strict_error(d.loc, SafeC::ReturnedBorrow, "return the '_View' itself, not a pointer to it");
    else if (rv && (view_pointers(rv).size() != 1 || first < 0))
        strict_error(d.loc, SafeC::ReturnedBorrow, "a returned '_View' has one pointer, taken from the first parameter that is not '_Owned'");
    if (is_borrow(r) && first >= 0) {
        const OwnT a = par(d, usize(first));
        if (const StructDef* v = view(ptr(a) ? a.t->base : a.t); v && view_pointers(v).size() != 1)
            strict_error(d.loc, SafeC::ReturnedBorrow, "the result could come from any pointer of the '_View': pass the pointer it comes from");
    }
    if (!ptr(r) && has_owners(r) && !rv)
        strict_error(d.loc, SafeC::CopiesOwner, "returning this struct by value copies the owners in it: fill one through a pointer");
    const bool body = d.body;
    if (until_next_call(f) && body && !trusted(f))
        strict_error(d.loc, SafeC::ReturnedBorrow,
                     "'_Until_next_call' describes a library function whose body is not here: remove it, and annotate the result '_Static' "
                     "or '_Owned', or return a borrow of a parameter");
    const bool zeroed = fn_flag(f, Ann::Zeroed);
    if (kind(r) == OwnKind::InPool) {
        if (!pool_allocator(f)) strict_error(d.loc, SafeC::PoolLifetime,
                                             "only an allocator returns a fresh '_In_pool' block: declare it '__attribute__((malloc))'");
        else if (first < 0 || !ptr(par(d, usize(first)))) strict_error(d.loc, SafeC::PoolLifetime,
                                                                       "the first pointer parameter of an '_In_pool' allocator is the pool");
        else if (pool_struct(par(d, usize(first)).t->base))
            strict_error(at(usize(first)), SafeC::PoolContents,
                         "a pool's handle is not itself a block of a pool: its struct may not have '_In_pool' fields");
        else if (body && !trusted(f))
            strict_error(d.loc, SafeC::PoolLifetime,
                         "nothing checks that a pool allocator returns a block it never returned before: annotate it '__unsafe'");
    } else if (zeroed) {
        strict_error(d.loc, SafeC::PoolLifetime, "'_Zeroed' describes what an '_In_pool' allocator returns");
    }
    for (i32 i = -1; i < i32(n); ++i) {
        const OwnT a = i < 0 ? r : par(d, usize(i));
        const SrcLoc l = i < 0 ? d.loc : at(usize(i));
        const i32 k = pool_param(f, i);
        if (k == -1) continue;
        const OwnT pool = k >= 0 ? par(d, usize(k)) : OwnT{};
        const bool chain = k >= 0 && k != i && pool_param(f, k) != -1;
        if (k < 0 || k == i) strict_error(l, SafeC::PoolLifetime,
                                          "'_In_pool_of(p)' names another parameter of this function: the pool the pointer is in");
        else if (chain && pool_root(f, i) == -3) strict_error(l, SafeC::PoolLifetime,
                                                              "these '_In_pool_of' annotations name each other, so none says which pool it is");
        else if (!chain && (!ptr(pool) || fn_ptr(pool) || kind(pool) != OwnKind::None || ptr_ptr(pool)))
            strict_error(l, SafeC::PoolLifetime,
                         "the parameter '_In_pool_of' names is a plain pointer to the pool, with no ownership annotation of its own");
        else if (!ptr(a) || fn_ptr(a) || ptr_ptr(a) || view(a.t->base))
            strict_error(l, SafeC::PoolLifetime, "'_In_pool_of' goes on a pointer to a block of the pool");
    }
    usize changed = 0;
    for (usize i = 0; i < n; ++i) changed += changes_view(par(d, i));
    for (usize i = 0; i < n; ++i) {
        const OwnT a = par(d, i);
        const StrictLevel* l = level(a);
        const bool sends = d.d && ((d.d->type.fn && i < d.d->type.fn->vars.size() && d.d->type.fn->vars[i]
                                    && p.strict_ann(d.d->type.fn->vars[i]) && p.strict_ann(d.d->type.fn->vars[i])->own.has(Ann::Send))
                                   || (l && l->has(Ann::Send)));
        if (sends) {
            if (!ptr(a) || !owned(a)) strict_error(at(i), SafeC::SentBorrow,
                                                   "what a '_Send' parameter points to moves to the other thread, so it is '_Owned'");
            else if (auto [sd, k] = borrow_in(to(a)); sd)
                strict_error(at(i), SafeC::SentBorrow,
                             "field '{}' is a borrow, and this thread could free what it points to while the thread this goes to uses it: "
                             "make it '_Owned', or '_Static' for data that never changes", field_name(sd, k));
        }
        if (owner_out(a) && kind(a) == OwnKind::Empties && body && !trusted(f))
            strict_error(at(i), SafeC::OwnerOutArgument,
                         "nothing checks that this body leaves null in an '_Empties' owner: annotate the function '__unsafe'");
        if (fn_ptr(a) || ptr_ptr(a)) continue;
        if (ptr(a) && kind(a) == OwnKind::Static && static_owns(to(a))) {
            strict_error(at(i), SafeC::StaticOnly, "a '_Static' parameter points to a struct that owns memory, which its owner could free");
        } else if (changes_view(a)) {
            if (view_pointers(view(a.t->base)).size() == 1 && (changed > 1 || (!owned(r) && (ptr(r) || has_owners(r)))))
                strict_error(at(i), SafeC::ViewUse, "a function that changes a '_View' changes only one, and returns a number, an owner or nothing");
            else if (nullable(a)) strict_error(at(i), SafeC::ViewUse, "a '_View' that is changed is never null: remove '_Nullable'");
        } else if (indirect_view(a.t) && !const_view(a)) {
            strict_error(at(i), SafeC::ViewUse, "pass a '_View' by value or as a pointer to it");
        } else if (!ptr(a) && has_owners(a) && !view(a.t)) {
            strict_error(at(i), SafeC::CopiesOwner, "passing this struct by value copies the owners in it: pass a pointer");
        }
    }
    if (before && before->system && !d.system && !d.types_file && !d.body && !d.same_type && library(name(f)) == OwnLib::None) {
        const OwnT was = {f->ty->base, before->d && before->d->type.fn ? &before->d->type.fn->ret : nullptr, 0};
        bool differs = mark(was) != mark(r);
        for (usize i = 0; i < n; ++i) differs |= mark(par(*before, i)) != mark(par(d, i));
        if (differs)
            return strict_error(d.loc, SafeC::TrustedPromise,
                                "this declaration of '{}' is believed as the library's contract, and nothing checks it: put it in a types file, a "
                                "header that starts with '#pragma clang safe_c types'", name(f));
    }
    if (!before || d.same_type) return;
    if (before->system && (d.types_file || !before->d)) {
        // The compiler has a contract of its own for this one, which the declaration may not contradict.
        const OwnLib made = library(name(f));
        if (d.types_file && !before->d && ptr(r) && kind(r) == OwnKind::Static && (made == OwnLib::Owner || made == OwnLib::ZeroedOwner || made == OwnLib::Reallocs))
            strict_error(d.loc, SafeC::FunctionType, "an earlier declaration of '{}' annotates the result differently", name(f));
        return;
    }
    const OwnT was = {f->ty->base, before->d && before->d->type.fn ? &before->d->type.fn->ret : nullptr, 0};
    if (mark(was) != mark(r)) strict_error(d.loc, SafeC::FunctionType, "an earlier declaration of '{}' annotates the result differently", name(f));
    for (usize i = 0; i < n; ++i)
        if (mark(par(*before, i)) != mark(par(d, i)))
            strict_error(at(i), SafeC::FunctionType, "an earlier declaration of '{}' annotates this parameter differently", name(f));
}

static bool own_const(const Type* t) {
    for (; t; t = t->kind == TypeKind::Array ? t->base : nullptr)
        if (t->cv & Type::cv_const) return true;
    return false;
}

// Destroying a pool frees nothing its blocks own, so a struct kept in one owns nothing.
bool OwnRules::check_pool_field(const StructDef* sd, usize i, SrcLoc loc) {
    const OwnT a = field(sd, i), e = elem(a);
    const OwnKind k = kind(a);
    auto refuse = [&](const char* what) {
        strict_error(loc, SafeC::PoolContents,
                     "'{}' is {}: a struct with '_In_pool' fields holds only numbers, '_In_pool' and '_Static' pointers, and structs of "
                   "those, since ending its pool frees nothing else", field_name(sd, i32(i)), what);
        return false;
    };
    if (k == OwnKind::InPool) {
        const StrictLevel* l = level(e);
        for (Ann c : {Ann::CountedBy, Ann::CountedByOrNull, Ann::SizedBy, Ann::SizedByOrNull})
            for (const Expr* x : l && l->get(c) ? l->get(c)->exprs : Vec<Expr*>())
                if (x->kind == ExprKind::Var)
                    for (const Field& f : sd->fields)
                        if (f.name == x->var->name && !f.is_const && !own_const(f.ty)) {
                            strict_error(loc, SafeC::CountChanged,
                                         "declare '{}' 'const': it counts '{}', and two pointers to one block could change the count under "
                                       "each other", String(interner().name(f.name)), field_name(sd, i32(i)));
                            return false;
                        }
        return true;
    }
    if (ptr(a) && k == OwnKind::Static && !has_owners(to(a))) return true;
    if (k == OwnKind::InPoolOf) return refuse("a pointer into a pool that is owned elsewhere");
    if (e.t->is_ptr()) return refuse(k == OwnKind::Owned ? "an '_Owned' pointer" : "a pointer that is not '_In_pool'");
    if (e.t->atomic) return refuse("'_Atomic'");
    if (numbers_only(e.t)) return true;
    if (e.t->sd && e.t->sd->is_union) return pool_struct(e.t) || refuse("a union");
    return pool_struct(e.t) || refuse("a struct with no '_In_pool' field");
}

void OwnRules::check_field(const Member& m) {
    const StructDef* sd = m.sd;
    usize i = 0;
    while (i < sd->fields.size() && sd->fields[i].name != m.name) ++i;
    if (i == sd->fields.size()) return;
    const OwnT a = field(sd, i), e = elem(a);
    const OwnKind k = kind(a);
    const String n = field_name(sd, i32(i));
    usize members = 0;
    for (const Member& x : members_) members += x.sd == sd;
    const bool in_union = sd->is_union && members > 1;
    const StrictDecl* d = p.strict_ann(sd, sd->fields[i]);
    if (d && (d->own.has(Ann::GuardedBy) || d->own.has(Ann::PtGuardedBy)) && interner().name(sd->name).empty())
        strict_error(m.loc, SafeC::Guarded, "name the struct that holds '{}': a guarded field of a struct with no name can't be followed", n);
    if (pool_rec(sd) && !check_pool_field(sd, i, m.loc)) return;
    if (view(e.t) || indirect_view(a.t))
        return strict_error(m.loc, SafeC::ViewUse,
                            "a '_View' lives only in local variables and parameters: keep what '{}' needs as owners or indexes", n);
    if (view_rec(sd)) {
        const bool plain = fn_ptr(a) ? marks(a) : ptr(a) && k == OwnKind::None && !ptr_ptr(a);
        if (has_owners(a) && !plain)
            strict_error(m.loc, SafeC::ViewUse,
                         "a '_View' holds numbers and plain borrows: '{}' has an ownership annotation, or points to a pointer", n);
        return;
    }
    const bool leaf = fn_ptr(e) || (ptr(e) && ptr_ptr(e));
    if (!e.t->is_ptr()) {
        if (in_union && has_owners(e)) strict_error(m.loc, SafeC::UnionDeclaration,
                                                    "a union member that holds owners could be read as another member: use a struct");
        return;
    }
    if (k == OwnKind::InPoolOf) {
        const i32 of = pool_of(sd, i);
        const StrictLevel* l = level(e);
        if (of < 0 || !ptr(field(sd, usize(of))) || !owned(field(sd, usize(of))))
            strict_error(m.loc, SafeC::PoolLifetime, "'_In_pool_of(p)' names the field of this struct that owns the pool: 'T *_Owned _Nullable p'");
        else if (in_union || leaf) strict_error(m.loc, SafeC::PoolContents,
                                                "an '_In_pool_of' field points to data in the pool, not to a function or a pointer");
        else if (!l || !l->has(Ann::Nullable)) strict_error(m.loc, SafeC::MayBeNull,
                                                            "'{}' is null while its pool is gone: declare it '_Nullable'", n);
        return;
    }
    if (k == OwnKind::InPool) {
        if (in_union || leaf) strict_error(m.loc, SafeC::PoolContents,
                                           "an '_In_pool' field points to data in its struct's pool, not to a function or a pointer");
        return;
    }
    if (fn_ptr(e) && !in_union) {
        if (!marks(e))
            strict_error(m.loc, SafeC::FunctionType,
                         "calls through '{}' can't be checked: its parameters may not be pointers to pointers, function pointers, '...' or "
                         "structs that own memory", n);
        return;
    }
    if (in_union) return strict_error(m.loc, SafeC::UnionDeclaration,
                                      "a pointer in a union could be read as another member: use a struct with one field per member");
    if (k == OwnKind::Static && !static_owns(to(e))) return;
    if (k == OwnKind::Unchecked && !ptr_ptr(e)) return;
    if (!owned_everywhere(a))
        strict_error(m.loc, SafeC::OutlivesReferent,
                     "'{}' keeps a borrow, which nothing ends when what it points to is freed: declare it '_Owned' if the struct frees it, "
                     "'_Static' if it points to a literal or a global, or annotate the struct '_View' if it lives only in local variables", n);
}
void OwnRules::check_fields() {
    for (const Member& m : members_)
        if (m.sd->complete && mine(m.loc) && !restated.contains(m.sd)) check_field(m);
}

// What a local may be. A pointer to pointers would let one be replaced where the flow rules don't see it.
void OwnRules::check_local(const Var* v, SrcLoc loc) {
    const StrictDecl* d = p.strict_ann(v);
    const OwnT a{v->ty, d ? &d->type : nullptr, 0}, e = elem(a);
    auto bad = [&](SafeC code, const char* text) { later.push_back({loc, code, "'" + String(name(v)) + "' " + text}); };
    const bool array = v->ty->kind == TypeKind::Array;
    if (fn_ptr(e) && (array || !marks(e)))
        return bad(SafeC::NoOwnershipRule, "is a function pointer whose calls can't be checked: call the function by name");
    if (indirect_view(a.t)) return bad(SafeC::ViewUse, "is a '_View' in an array or behind a pointer: use the variable itself");
    if (ptr(e) && !fn_ptr(e) && (array || ptr_ptr(e)) && !owned_everywhere(a))
        bad(SafeC::OutlivesReferent,
            array ? "is an array of pointers that are not owners, and nothing ends them when their owner does: a table that never changes is "
            "'static const char *const names[] = {...}'"
                  : "points to a pointer that is not an owner, and nothing ends that when its owner does: use the pointer itself");
}

// A function's address in an initializer is called through later, where nothing says which function it is.
void OwnRules::check_initializer(const Expr* e, SrcLoc loc) {
    if (!e) return;
    if (const Func* f = p.strict_named(e); f && !(has_body(f) && mine(f)) && (!mine(f) || compiler_knows(name(f))))
        return later.push_back({e->loc.line ? e->loc : loc, SafeC::UncheckedCall,
                                "nothing says what this library function frees or keeps when it is called "
                                "through a pointer: write a small function that calls it"});
    if (e->a) check_initializer(e->a, loc);
    if (e->kind == ExprKind::InitList)
        for (const Expr* x : e->args()) check_initializer(x, loc);
}

// A variable every thread can change.
void OwnRules::check_shared(const Object& g) {
    const Var* v = g.v;
    const OwnT a = of_var(p.strict_ann(v), v->ty);
    const StrictDecl* d = p.strict_ann(v);
    if (d && (d->own.has(Ann::GuardedBy) || d->own.has(Ann::PtGuardedBy) || d->own.has(Ann::Unsafe))) return;
    if (v->tls || g.unsafe || v->is_const || (v->cv & Var::obj_const) || own_const(a.t) || all_atomic(v->ty) || capability(elem(a).t)) return;
    String n(name(v));
    if (usize dot = n.rfind('.'); g.is_static_local && dot != String::npos) n.resize(dot);
    strict_error(g.loc, SafeC::SharedMutable,
                 "two threads could change '{}' at the same time: declare it '_Thread_local', '_Atomic', '_Guarded_by(lock)', or "
                 "'const' if it never changes; annotate it '__unsafe' if it is only set before other threads start", n);
}

void OwnRules::check_globals() {
    for (const Late& x : later) strict_error(x.loc, x.code, "{}", x.text);
    for (const Object& g : globals) {
        const Var* v = g.v;
        if (!mine(g.loc)) continue;
        const OwnT a = of_var(p.strict_ann(v), v->ty), e = elem(a);
        const StrictDecl* d = p.strict_ann(v);
        const bool unsafe = g.unsafe || (d && d->own.has(Ann::Unsafe));
        String n(name(v));
        if (usize dot = n.rfind('.'); g.is_static_local && dot != String::npos) n.resize(dot);
        const bool is_const = v->is_const || (v->cv & Var::obj_const) || own_const(a.t);
        if (const StrictNote* by = d ? d->own.get(Ann::GuardedBy) : nullptr)
            for (const Expr* l : by->exprs) {
                while (l->kind == ExprKind::AddrOf || l->kind == ExprKind::Cast) l = l->a;
                if (l->kind == ExprKind::Var && (l->var->tls || !l->var->global))
                    strict_error(g.loc, SafeC::Guarded,
                                 "'{}' is guarded by a lock each thread has its own copy of, so two threads can both hold it: make the lock one global "
                                 "that every thread shares", n);
            }
        if (!g.is_static_local) check_shared(g);
        if (!has_owners(a) || table(a, is_const) || shareable(a) || unsafe) continue;
        if (g.is_static_local) strict_error(g.loc, SafeC::NoOwnershipRule,
                                            "'{}' is a static variable that holds a pointer, and nothing says what keeps that valid: pass it "
                                            "as a parameter", n);
        else strict_error(g.loc, SafeC::NoOwnershipRule,
                          "the whole program shares '{}', and it holds a pointer that nothing keeps valid: keep it in a struct that 'main' "
                          "owns and pass that{}", n, e.t->is_ptr() ? "; or make the pointer itself 'const' if it never changes" : "");
    }
}

}
