// MIT License, see LICENSE
// --strict ownership: what the declaration rules (strict_own_rules.cpp), the
// reading of a body's control-flow graph (strict_own_lower.cpp) and the flow
// analysis over it (strict_own.cpp) share.

#pragma once
#include "front/parser_impl.h"
#include "plugin/analysis.h"

namespace Ftl {
namespace {

// A type with the annotations written on it. 'l' is the pointer level t is at.
struct OwnT {
    const Type* t = nullptr;
    const StrictType* s = nullptr;
    u32 l = 0;
    explicit operator bool() const { return t; }
};
enum class OwnKind : u8 { None, Owned, Static, Unchecked, Empties, InPool, InPoolOf, ResetsPool };

// One declaration of a function: each may add attributes or annotations.
struct OwnFnDecl {
    const Func* f = nullptr;
    const StrictDecl* d = nullptr;
    SrcLoc loc{};
    bool system = false, body = false, types_file = false, unsafe = false;
    bool plain_malloc = false; // 'malloc' that names no deallocator
    bool must_check_body = false; // an attribute only '__unsafe' may carry: the body is checked all the same
    bool startup = false;
    bool no_locks = false;
    bool pure = false;
    bool variadic = false;
    bool ret_unsafe = false;
    bool same_type = false; // written with typeof the function itself
    struct Name {
        u32 sym = 0;
        SrcLoc loc{};
    };
    Vec<Name> names; // of its parameters, 0 for one that is not named
    Vec<String> closers;
    String takes; // ownership_takes: the family, and the parameter
    Vec<Pair<String, u32>> deallocs; // 'malloc(f, i)': f frees its parameter i
    u32 takes_arg = 0;
    int cb = -1, cb_user = -1, cb_pos = -1; // 'callback(cb, user)'
    SrcLoc cb_loc{};
    Vec<SrcLoc> param_locs;
};
struct OwnCallback {
    u32 cb, user, pos;
    bool later;
};

// A step of a lowered body. An operand is the index of the step that made it; 0 is none.
enum class OwnOp : u8 {
    None, Slot, Load, Store, Field, Elem, Cast, Null, Const, Global, Fn, Arg, Choose, Phi, Num, Cmp, Not, Call, Diff, Copy, Atomic,
    End, // the block of an array or a struct variable ends, or a jump leaves it. A return has none
    // The last step of its block. A jump has none.
    If, Switch, Ret,
};
struct OwnIns {
    OwnOp op = OwnOp::None;
    bool addr = false;    // the value is the address of an object of type ty
    bool unsafe = false;
    bool take = false;    // Load, Store: the two halves of '_Take'
    bool eq = false;      // Cmp: '==' ; Cast: to a truth value
    bool ord = false;     // Cmp: neither '==' nor '!='
    bool known = true;    // Const: its pointers are null or addresses that never end
    bool all_null = true; // Const
    bool number = false;  // Cast: from a number to a pointer
    bool assembly = false; // Atomic: an inline assembly statement
    bool settles = false;  // If: both ways only settle the value of an '&&', or which constant a '?:' is
    SrcLoc loc{};
    u32 block = 0;
    OwnT ty;
    const Type* cast_from = nullptr;
    const Var* var = nullptr;
    const Func* fn = nullptr;
    const StructDef* sd = nullptr; // Field: the struct, and which field
    i32 field = -1;
    i64 k = 0; // Num: the value, when known. Choose: the Phi that gets its operand. If: 1 always, -1 never.
                // Call: 1 for the last call one 'printf' became
    Vec<u32> in;
};
struct OwnSlot {
    String name;
    const Var* var = nullptr;
    OwnT ty;
    u32 scope = 0; // 0: not known
    i32 param = -1;
    bool pointer = false, owned = false, inferred = false, unchecked = false, capable = false, temp = false, result = false;
    bool part = false; // a pointer of a '_View' variable
    const StructDef* view = nullptr;
};
struct OwnBody {
    SrcLoc end{};
    const Func* f = nullptr;
    SrcLoc loc{};
    Vec<OwnIns> ins; // the parameters' steps, then each block's
    u32 entry = 0;   // where the parameters' end
    // The graph's own reachable blocks and edges, but a block's elements are the steps of 'ins'.
    Vec<Plugin::Block> blocks;
    Vec<Plugin::Edge> edges;
    Vec<SrcLoc> edge_locs; // the statement that jumps, if one does
    UnorderedMap<u32, OwnSlot> slots; // by the Slot step
    Vec<u32> scope_up;                // the scope around each scope
    Vec<u32> args;                    // one per parameter
    OwnT ret;
    Plugin::FunctionIn graph() const {
        Plugin::FunctionIn g;
        g.fn = f, g.blocks = blocks, g.edges = edges;
        return g;
    }
};

// Facts about types and declarations, for the whole file.
struct OwnRules {
    Parser& p;
    int later_errors = 0; // told already, but Safe C finds them only once the ownership check runs
    Vec<OwnFnDecl> decls;
    UnorderedMap<const Func*, Vec<u32>> of;
    struct Object {
        const Var* v;
        SrcLoc loc;
        bool is_static_local, has_init, unsafe;
        const StrictDecl* d;
    };
    Vec<Object> globals;
    UnorderedMap<const Var*, u32> global_at;
    Vec<Unique<OwnBody>> bodies;
    UnorderedSet<const Var*> callback_users; // 'void *' parameters whose type every use of the callback agrees on
    UnorderedSet<const Func*> defined;
    UnorderedMap<const Func*, bool> calls_other; // does its body call more than 'write' and '_exit'?
    UnorderedSet<const StructDef*> described;    // a library's structs whose fields a types file annotates
    UnorderedSet<const StructDef*> restated;     // how a types file wrote them
    UnorderedSet<const Var*> vlas;               // already looked at
    UnorderedSet<const Var*> own_vars;           // defined in this file
    // How this file uses its functions as callbacks, for strict_callback.cpp.
    struct Use {
        const Expr *call, *user;
        u32 pos, skip; // ~0u: the function is called itself
        SrcLoc loc;
    };
    struct Handed {
        const Expr *call, *user;
        const Func* cb;
        u32 pos;
    };
    struct Turn {
        const Func* f;
        const Var* v;
        Type* to;
        SrcLoc loc;
        String text;
    };
    UnorderedMap<const Func*, Vec<Use>> uses;
    UnorderedSet<const Func*> escapes;
    UnorderedMap<const Var*, u32> reads, turned; // of a 'void *' variable: every use, and the uses that give it a type
    Vec<Handed> handed;
    Vec<Turn> turns; // a parameter's conversions from 'void *', and what is wrong with them
    bool collected = false;
    UnorderedMap<String, u32> dealloc_arg; // the parameter each deallocator frees

    explicit OwnRules(Parser& p) : p(p) {}

    static StringView name(const Func* f) { return interner().name(f->name); }
    static StringView name(const Var* v) { return interner().name(v->name); }
    static String field_name(const StructDef* sd, i32 i) { return String(interner().name(sd->fields[usize(i)].name)); }

    static const StrictLevel* level(OwnT a) { return a.s && a.l < a.s->levels.size() ? &a.s->levels[a.l] : nullptr; }
    static OwnT of_var(const StrictDecl* d, const Type* t) { return {t, d ? &d->type : nullptr, 0}; }
    static OwnT elem(OwnT a) {
        while (a.t && a.t->kind == TypeKind::Array) a.t = a.t->base;
        return a;
    }
    static OwnT to(OwnT a) { return {a.t ? a.t->base : nullptr, a.s, a.l + 1}; }
    static bool ptr(OwnT a) { return a.t && a.t->is_ptr(); }
    static bool fn_ptr(OwnT a) { return ptr(a) && a.t->base->kind == TypeKind::Func; }
    static bool ptr_ptr(OwnT a) { return ptr(a) && a.t->base->is_ptr(); }
    static bool to_const(OwnT a) { return a.t && a.t->base && (a.t->const_pointee || (a.t->pcv | a.t->base->cv | elem(to(a)).t->cv) & Type::cv_const); }
    static const StructDef* rec(const Type* t) { return t && t->kind == TypeKind::Struct ? t->sd : nullptr; }
    static bool byte(const Type* t) {
        return t && (t->kind == TypeKind::Void || (t->is_integer() && t->size == 1 && t->kind != TypeKind::Bool));
    }
    static bool same(const Type* a, const Type* b);

    static OwnKind kind(OwnT a);
    static bool owned(OwnT a) { return kind(a) == OwnKind::Owned; }
    static String owned_by(OwnT a);
    static String freed_by(OwnT a) {
        String s = owned_by(a);
        return s.empty() ? String("free") : s;
    }
    static bool nullable(OwnT a);
    static String mark(OwnT a);
    OwnT field(const StructDef* sd, usize i) const;

    bool mine(const StructDef* sd) const;
    bool mine(SrcLoc loc) const { return loc.line && !diag_line_in_system_header(loc.line); }
    bool mine(const Func* f) const;
    bool ours(const Func* f) const;
    bool has_body(const Func* f) const { return defined.contains(f); }

    bool has_owners(OwnT a) const;
    bool can_free(OwnT a) const;
    bool static_owns(OwnT a) const { return has_owners(a) && can_free(a); }
    bool holds_pointer(const Type* t, int depth = 0) const;
    bool change_frees(OwnT a) const { return has_owners(a) || (can_free(a) && holds_pointer(a.t)); }
    bool pool_field(const StructDef* sd, usize i) const { return kind(field(sd, i)) == OwnKind::InPool; }
    i32 pool_of(const StructDef* sd, usize i) const; // the field an '_In_pool_of' field names
    Vec<i32> pool_dependents(const StructDef* sd, i32 i) const;
    bool pool_rec(const StructDef* sd) const;
    bool pool_struct(const Type* t) const {
        while (t && t->kind == TypeKind::Array) t = t->base;
        return pool_rec(rec(t));
    }
    bool numbers_only(const Type* t, int depth = 0) const;
    bool bytes_struct(const Type* t, int depth = 0) const;
    const StructDef* view_rec(const StructDef* sd) const;
    const StructDef* view(const Type* t) const { return view_rec(rec(t)); }
    bool indirect_view(const Type* t) const;
    bool changes_view(OwnT a) const { return ptr(a) && !to_const(a) && view(a.t->base); }
    bool const_view(OwnT a) const { return ptr(a) && to_const(a) && view(a.t->base); }
    static Vec<i32> view_pointers(const StructDef* sd);
    bool marks(OwnT fp, Vec<String>& out) const; // fp: a pointer to a function
    bool marks(OwnT fp) const {
        Vec<String> v;
        return marks(fp, v);
    }
    bool shareable(OwnT a) const;
    bool table(OwnT a, bool is_const) const;
    bool all_atomic(const Type* t) const;
    bool holds_sync(const Type* t) const;
    bool capability(const Type* t) const;
    bool owned_everywhere(OwnT a) const;
    void check_local(const Var* v, SrcLoc loc);
    Pair<const StructDef*, i32> borrow_in(OwnT a, int depth = 0) const;
    static bool to_unchecked(OwnT a) { return ptr_ptr(a) && !a.t->base->base->is_ptr() && kind(to(a)) == OwnKind::Unchecked; }
    static bool to_static(OwnT a) {
        return ptr_ptr(a) && to_const(a) && byte(a.t->base->base) && kind(to(a)) == OwnKind::Static;
    }
    static bool owner_out(OwnT a) {
        return ptr_ptr(a) && !a.t->base->base->is_ptr() && a.t->base->base->kind != TypeKind::Func && !to_const(a) && owned(to(a));
    }

    OwnT ret(const Func* f) const { return {f->ty->base, p.strict_return(f), 0}; }
    usize params(const Func* f) const { return f->ty->params.size() - f->hidden; }
    OwnT param(const Func* f, usize i) const {
        const Type* t = f->ty->params[i + f->hidden];
        if (t->kind == TypeKind::Ref) t = t->base;
        return {t, p.strict_param(f, i), 0};
    }
    static OwnT ret(OwnT fp) { return {fp.t->base->base, fp.s && fp.s->fn ? &fp.s->fn->ret : nullptr, 0}; }
    static OwnT param(OwnT fp, usize i) {
        const Type* t = i < fp.t->base->params.size() ? fp.t->base->params[i] : nullptr;
        if (t && t->kind == TypeKind::Ref) t = t->base;
        return {t, fp.s && fp.s->fn && i < fp.s->fn->params.size() ? &fp.s->fn->params[i] : nullptr, 0};
    }
    template <class F>
    bool any_decl(const Func* f, F&& test) const {
        auto it = of.find(f);
        if (it == of.end()) return false;
        for (u32 i : it->second)
            if (test(decls[i])) return true;
        return false;
    }
    bool unsafe(const Func* f) const {
        return any_decl(f, [](const OwnFnDecl& d) { return d.unsafe; });
    }
    bool trusted(const Func* f) const {
        return unsafe(f) && !any_decl(f, [](const OwnFnDecl& d) { return d.must_check_body; });
    }
    // An annotation on a function may sit on it or on its result.
    bool fn_flag(const Func* f, Ann a) const {
        return p.strict_flag(f, a) || any_decl(f, [&](const OwnFnDecl& d) {
            if (!d.d) return false;
            const StrictType* t = d.d->type.fn ? &d.d->type.fn->ret : nullptr;
            return d.d->own.has(a) || (t && !t->levels.empty() && t->levels[0].has(a));
        });
    }
    bool until_next_call(const Func* f) const { return fn_flag(f, Ann::UntilNextCall); }
    bool pool_allocator(const Func* f) const;
    i32 pool_param(const Func* f, i32 i) const; // the parameter '_In_pool_of' names: -1 none, -2 not a parameter
    i32 pool_root(const Func* f, i32 i) const;
    bool pool_block_param(const Func* f, i32 k) const;
    bool named_pool(const Func* f, u32 i) const;
    bool contracted(const Func* f) const;
    Optional<OwnCallback> callback(const Func* f) const;

    static StringView plain(StringView n);
    static OwnLib library(StringView n);
    static StringView closer(StringView n);
    static bool errno_fn(StringView n);
    static bool compiler_knows(StringView n);
    OwnLib contract(const Func* f, u32& arg, Vec<String>& closers, String& family) const;
    bool returns_owner(const Func* f) const;
    bool no_rule(const Func* f, bool report);
    bool needs_unsafe(const Func* f) { return no_rule(f, false); }

    UnorderedMap<String, bool> pragma_files;
    bool pragma_file(SrcLoc loc, StringView word);
    bool types_file(SrcLoc loc) { return pragma_file(loc, "types"); }
    static bool legacy_file(SrcLoc loc) { return diag_line_in_legacy_file(loc.line); }
    struct Late {
        SrcLoc loc;
        SafeC code;
        String text;
    };
    Vec<Late> later; // found while parsing, reported if nothing else is wrong with the file
    void check_initializer(const Expr* e, SrcLoc loc);
    void declare(Func* f, usize from, const StrictDecl* d);
    void collect();
    void check_globals();
    void check_shared(const Object& g);
    struct Member {
        const StructDef* sd;
        u32 name;
        SrcLoc loc;
    };
    Vec<Member> members_;
    bool check_pool_field(const StructDef* sd, usize i, SrcLoc loc);
    void check_field(const Member& m);
    void check_fields();
    void check_declared(const OwnFnDecl& d);
    void check_function(const OwnFnDecl& d, const OwnFnDecl* before);
};

}
}
