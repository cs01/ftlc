// MIT License, see LICENSE
// --strict: Safe C's annotations as the checkers see them. Type is interned and
// full, so nothing here lives on it: Parser::strict_ holds one record per
// variable, field, function and typedef. Read them with the strict_* queries
// declared in parser_impl.h; strict_ann.cpp fills them in.

#pragma once
#include "front/strict_libc.h"
#include "front/strict_builtins.h"
#include "front/strict_codes.h"
#include "front/ast.h"
#include "front/lexer.h"

namespace Ftl {

// Where an annotation may be written.
enum class AnnPlace : u8 {
    Ptr,    // after a '*', after the declared name, or after a typedef of a pointer
    Entity, // the same places, and before the declaration
    Fn,     // on a function: before it or after its parameter list
    Obj,    // on a variable or field: after its name
    Rec,    // after 'struct' or 'union', or after the closing brace
    Unsafe, // before a function, declaration or statement
    Value,  // before a parenthesized expression (what the forge macros expand to)
};
enum class AnnArgs : u8 { None, Exprs, Text };

// X(kind, token after "__ftl_ann_", spelling in Safe C, place, arguments)
#define FTL_STRICT_ANNS(X)                                                             \
    X(Nullable, "nullable", "_Nullable", Ptr, None)                                    \
    X(Nonnull, "nonnull", "_Nonnull", Ptr, None)                                       \
    X(NullUnspecified, "null_unspecified", "_Null_unspecified", Ptr, None)             \
    X(Single, "single", "__single", Ptr, None)                                         \
    X(Indexable, "indexable", "__indexable", Ptr, None)                                \
    X(BidiIndexable, "bidi_indexable", "__bidi_indexable", Ptr, None)                  \
    X(UnsafeIndexable, "unsafe_indexable", "__unsafe_indexable", Ptr, None)            \
    X(CountedBy, "counted_by", "__counted_by", Ptr, Exprs)                             \
    X(CountedByOrNull, "counted_by_or_null", "__counted_by_or_null", Ptr, Exprs)       \
    X(SizedBy, "sized_by", "__sized_by", Ptr, Exprs)                                   \
    X(SizedByOrNull, "sized_by_or_null", "__sized_by_or_null", Ptr, Exprs)             \
    X(EndedBy, "ended_by", "__ended_by", Ptr, Exprs)                                   \
    X(NullTerminated, "null_terminated", "__null_terminated", Ptr, None)               \
    X(TerminatedBy, "terminated_by", "__terminated_by", Ptr, Exprs)                    \
    X(Owned, "owned", "_Owned", Ptr, None)                                             \
    X(OwnedBy, "owned_by", "_Owned_by", Ptr, Text)                                     \
    X(Static, "static", "_Static", Ptr, None)                                          \
    X(Unchecked, "unchecked", "_Unchecked", Ptr, None)                                 \
    X(Empties, "empties", "_Empties", Ptr, None)                                       \
    X(InPool, "in_pool", "_In_pool", Ptr, None)                                        \
    X(InPoolOf, "in_pool_of", "_In_pool_of", Ptr, Exprs)                               \
    X(ResetsPool, "resets_pool", "_Resets_pool", Ptr, None)                            \
    X(Noescape, "noescape", "_Noescape", Entity, None)                                 \
    X(UntilNextCall, "until_next_call", "_Until_next_call", Entity, None)              \
    X(Zeroed, "zeroed", "_Zeroed", Entity, None)                                       \
    X(Send, "send", "_Send", Entity, None)                                             \
    X(BoundsProven, "bounds_proven", "__bounds_proven", Fn, None)                      \
    X(BoundsUnproven, "bounds_unproven", "__bounds_unproven", Fn, None)                \
    X(NoBoundsChecks, "no_bounds_checks", "_No_bounds_checks", Fn, None)               \
    X(Pre, "pre", "_Pre", Fn, Exprs)                                                   \
    X(Requires, "requires", "_Requires", Fn, Exprs)                                    \
    X(Acquires, "acquires", "_Acquires", Fn, Exprs)                                    \
    X(Releases, "releases", "_Releases", Fn, Exprs)                                    \
    X(GuardedBy, "guarded_by", "_Guarded_by", Obj, Exprs)                              \
    X(PtGuardedBy, "pt_guarded_by", "_Pt_guarded_by", Obj, Exprs)                      \
    X(When, "when", "_When", Obj, Exprs)                                               \
    X(View, "view", "_View", Rec, None)                                                \
    X(Private, "private", "_Private", Rec, None)                                       \
    X(Capability, "capability", "_Capability", Rec, Text)                              \
    X(TaggedBy, "tagged_by", "_Tagged_by", Rec, Exprs)                                 \
    X(Unsafe, "unsafe", "__unsafe", Unsafe, None)                                      \
    X(ForgeSingle, "forge_single", "__unsafe_forge_single", Value, None)               \
    X(ForgeBidi, "forge_bidi", "__unsafe_forge_bidi_indexable", Value, Exprs)          \
    X(ForgeTerminated, "forge_terminated", "__unsafe_forge_null_terminated", Value, None) \
    X(ToIndexable, "to_indexable", "__null_terminated_to_indexable", Value, None)      \
    X(UnsafeToIndexable, "unsafe_to_indexable", "__unsafe_null_terminated_to_indexable", Value, None) \
    X(UnsafeFromIndexable, "unsafe_from_indexable", "__unsafe_null_terminated_from_indexable", Value, None) \
    X(Take, "take", "_Take", Value, None)

enum class Ann : u8 {
#define X(kind, tok, text, place, args) kind,
    FTL_STRICT_ANNS(X)
#undef X
    Count
};
static_assert(usize(Ann::Count) <= 64, "StrictLevel::set holds one bit per annotation");
struct AnnInfo {
    StringView tok, text;
    AnnPlace place;
    AnnArgs args;
};
const AnnInfo& ann_info(Ann a);
// The annotation this token spells, or Ann::Count.
Ann ann_token(u32 sym);
// The one '__attribute__((name))' means, or Ann::Count.
Ann ann_attribute(u32 sym);
// Turns the attributes Safe C's own macros expand to into the tokens above.
void ann_attributes(LexResult& lx, usize from);

// One annotation as written, with what its argument names.
struct StrictNote {
    Vec<Token> args;
    String text;
    // Parsed where the siblings are visible. A sibling parameter or field is a
    // Var node: see strict_param_index and strict_field_of.
    Vec<Expr*> exprs;
    SrcLoc loc{};
    Ann kind = Ann::Count;
    bool resolved = false;
    bool by_address = false; // '_Take(*(&s->p))': no longer a field by name
};

// The annotations of one pointer level (or of a declaration as a whole).
struct StrictLevel {
    u64 set = 0;
    Vec<StrictNote*> notes;
    // The pointee is 'char' by a typedef's name. As in Safe C, only a 'const char *' written as such is a string by default.
    bool renamed_char = false;
    bool has(Ann a) const { return set >> u32(a) & 1; }
    const StrictNote* get(Ann a) const {
        for (const StrictNote* n : notes)
            if (n->kind == a) return n;
        return nullptr;
    }
    bool empty() const { return !set && !renamed_char; }
    void add(StrictNote* n) { set |= u64{1} << u32(n->kind), notes.push_back(n); }
};

struct StrictFn;
// levels[0] is the outermost pointer of the declared type. Arrays add no
// level: 'int *_Nonnull a[3]' has the element pointer at level 0. A parameter
// written as an array or a function is a pointer, so there it does add one.
struct StrictType {
    Vec<StrictLevel> levels;
    StrictLevel array;      // '__counted_by' and the like on an array itself: 'int data[] __counted_by(n)'
    StrictFn* fn = nullptr; // the function type reached through all the levels
    bool empty() const;
};
struct StrictFn {
    StrictType ret;
    Vec<StrictType> params; // also for prototypes whose parameters have no names
    Vec<Var*> vars;         // what a count expression refers to: one per parameter
};

struct StrictDecl {
    StrictType type;
    StrictLevel own; // on the declaration: _Pre, __bounds_proven, _Guarded_by, _When, __unsafe
    SrcLoc loc{};
    u32 name = 0;
    Vec<u32> recs; // the records this takes from the token stream once it is attached
    bool empty() const { return own.empty() && type.empty(); }
};

struct StrictTables {
    bool on = false; // some annotation was written: without one every hook returns at once
    UnorderedMap<const Var*, StrictDecl*> vars;
    UnorderedMap<const Func*, StrictDecl*> funcs;
    UnorderedMap<const StructDef*, UnorderedMap<u32, StrictDecl*>> fields;
    UnorderedMap<const StructDef*, StrictLevel> structs;
    Vec<StrictDecl*> typedefs; // Entry::value holds the index: names are scoped, so the entry is the key
    UnorderedMap<const Expr*, const StrictDecl*> casts;
    UnorderedMap<const Expr*, const StrictNote*> forges;
    UnorderedMap<usize, const StrictDecl*> type_names; // by first token
    UnorderedMap<const Expr*, u32> union_names; // which member of a '_Tagged_by' union was named
    UnorderedMap<const Var*, i32> param_index;
    UnorderedMap<const Var*, Pair<const StructDef*, u32>> field_of;

    // The last declarator's record, until the variable, function or typedef it declares exists.
    StrictDecl* pending = nullptr;
    const StrictDecl* last_type_name = nullptr;
    const Var* last_var = nullptr;         // the last variable declared: an initializer being parsed is its
    const StrictDecl* last_cast = nullptr; // the type of the cast being checked

    struct Frame {
        Vec<StrictDecl*> decls;
        Vec<Pair<const StructDef*, StrictNote*>> tags; // _Tagged_by of a union inside: names a field out here
        Vec<Pair<u32, Var*>> names;
    };
    Vec<Frame> frames; // struct bodies being parsed

    usize flushed = 0; // records before this one are attached or reported

    Vec<const StrictDecl*> new_vars; // of the variables declared since the last function that was checked, its own among them
    UnorderedSet<const Expr*> lock_inits; // the zeros of PTHREAD_MUTEX_INITIALIZER
    UnorderedSet<const Expr*> zero_lists; // checked braced lists in which nobody wrote a null pointer
    // Null passed to a parameter with no annotation: an error unless the function takes null there.
    struct NullArg {
        const Func* fn;
        u32 param;
        SrcLoc loc;
        String what;
    };
    Vec<NullArg> null_args;
    UnorderedMap<const Func*, u64> takes_null; // by parameter, for the bodies checked so far
    UnorderedSet<const Func*> never_null;       // no 'return' of the body gives null, among the bodies checked so far
    UnorderedMap<const Var*, const Expr*> array_params; // the length of a parameter written as an array
    u32 last_line = 0; // the end of the file being compiled: library code is parsed after it on demand
    const Func* last_func = nullptr;
    UnorderedMap<const void*, SrcLoc> plain; // functions and globals declared so far with no annotation, and where first
    const Var* annotated = nullptr;          // the variable of the declaration being read, if that has annotations
    // What a body does with a string parameter: whether anything may keep it once
    // the call is over, and the parameters it is passed on to.
    UnorderedSet<const Expr*> star_texts, va_moves; // printed by '%.*s', so read for as long as a number says
    UnorderedSet<const Expr*> texts;                // printed by any '%s'
    UnorderedSet<const Expr*> asm_reads;  // '+' operands
    // The tree writes '&*p' as 'p', '&a[1]' as 'a + 1' and 'a->x' as 'a[0].x'. The rules need to know which was written.
    struct Address {
        const Expr *of, *address; // 'address' is null where an array was used as a pointer
        SrcLoc loc;
    };
    Vec<Address> addresses; // since the last function
    UnorderedMap<const Expr*, const Expr*> address_of; // the value of an '&' to its operand

    // C: 'const int n = 4;' is a variable to Safe C, though this parser puts its value where it is read.
    UnorderedSet<const Var*> const_vars;
    usize const_read_at = 0; // the token after the last such read
    UnorderedSet<const Expr*> const_offsets; // pointers that were worked out with one
    // What is left of a call the parser worked out or lowered. To Safe C it is a call that may write to any object.
    UnorderedSet<const Expr*> lowered_calls;
    usize lowered_at = ~usize{0}; // the call being parsed

    struct StringUse {
        bool kept = false;
        Vec<Pair<const Func*, u32>> passed;
    };
    UnorderedMap<const Func*, Vec<StringUse>> string_uses;
    int unsafe_depth = 0; // __unsafe statements being parsed

    UnorderedSet<const Stmt*> unsafe_stmts;
    UnorderedSet<const void*> unsafe_nodes; // statements and expressions of the body last indexed

    struct Shown {
        const char* kind;
        String name;
        SrcLoc loc;
        const StrictDecl* decl;
        const StrictLevel* level;
        String text;
    };
    Vec<Shown> shown; // --strict-dump
};

}
