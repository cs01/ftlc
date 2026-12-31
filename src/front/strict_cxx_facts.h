// MIT License, see LICENSE
#pragma once
// --strict on C++ input: what the declarations say (their attributes and
// annotations) and what is known of the standard library.

#include "front/lexer.h"
#include "front/strict_codes.h"
#include "front/ast.h"

namespace Ftl {

// What one member function does to the object it is called on.
enum class CxxEffect : u8 {
    Unknown,
    Allowed,     // may change the object unless it is const
    Reads,       // hands out or reads elements, changes nothing
    Keeps,       // adds elements, destroys and moves none
    Invalidates, // ends every borrow into the object
    Banned,
};

struct CxxFnFacts {
    bool unsafe = false, nullable = false, nonnull = false, buffer = false, trusted = false, reinit = false;
    bool proven = false, unproven = false; // __bounds_proven, __bounds_unproven
    bool pre = false; // a _Pre, which nothing proves for C++
    CxxEffect effect = CxxEffect::Unknown;
    u64 bound = 0;              // [[clang::lifetimebound]]: bit 0 is 'this', bit i + 1 parameter i
    u64 nullable_params = 0;    // bit i + 1: parameter i is _Nullable
    Vec<Pair<u32, u32>> binds;  // [[clang::lifetimes(name = parameter)]], as symbols
    u64 noescape = 0;           // bit i: parameter i is [[clang::noescape]]
    Vec<Pair<int, u32>> stores; // parameter i, [[clang::lifetime_capture_by(name)]]; S_this for ..._by_this
    Vec<u32> params;            // the parameters' names
    Vec<SrcLoc> param_locs;
    // Whether the annotations say what the result borrows, and whether that is from the object (0) or parameter i - 1.
    bool says_borrows() const { return bound || !binds.empty(); }
    bool borrows_from(usize i) const {
        const u32 name = !i ? u32(S_this) : i <= params.size() ? params[i - 1] : 0;
        if (!i && std::ranges::any_of(binds, [&](auto& b) { return of_class(b.second); })) return true;
        return (bound >> min(i, usize(63)) & 1) || (name && std::ranges::any_of(binds, [&](auto& b) { return b.second == name; }));
    }
    // Whether a name in 'binds' is a lifetime of the method's class, for what its object borrows for it.
    bool of_class(u32 name) const { return name != S_this && !std::ranges::contains(params, name); }
    // Takes on what API notes say as well.
    void add(const CxxFnFacts& n) {
        nullable |= n.nullable, nonnull |= n.nonnull, buffer |= n.buffer, trusted |= n.trusted;
        bound |= n.bound, nullable_params |= n.nullable_params;
        if (effect == CxxEffect::Unknown) effect = n.effect;
    }
};

struct CxxClassFacts {
    bool owner = false, view = false, unsafe = false, trusted = false, shareable = false, one_thread = false, noted = false;
    Vec<u32> lifetimes; // [[clang::lifetime_params(...)]]
    UnorderedMap<u32, u32> field_lifetime;
    UnorderedSet<u32> nullable_fields, unsafe_fields;
};

struct CxxUnit {
    UnorderedMap<const void*, UnorderedSet<u32>> empties; // for a lambda's class whose body has been walked, the names of the captures it may leave empty
    UnorderedMap<const void*, u64> returned; // for a function whose body has been walked, the arguments its result borrows from
    Vec<CxxFnFacts> fns;
    UnorderedMap<u64, u32> fn_at; // into fns, by the place of the name and of the token after the declarator
    // Where the unit's own tokens stand. The built-in library's code is expanded into
    // function bodies, and its lines are counted from 1 like the unit's.
    UnorderedSet<u64> sites;    // the unit's own token positions: built-in library code can have the same line and column
    UnorderedMap<u64, u32> names; // the word at each
    UnorderedSet<u64> signs; // of + and -, written in the unit
    UnorderedSet<const Var*> declared_alone; // globals first declared without a value: another file could have defined them
    // Uses of a class as a range, checked once its begin() and end() are parsed.
    struct Range {
        SrcLoc at;
        const StructDef* sd;
    };
    Vec<Range> ranges;
    Vec<Pair<SrcLoc, const Func*>> unseen; // calls whose result is judged by type unless the function's body is checked
    UnorderedSet<const Expr*> letters; // where s[i] is, for a std::string s that is not const
    // Members of std::string and std::vector as called, which become calls of the runtime.
    struct Named {
        StringView name;
        const Expr* obj;
        Vec<const Expr*> args;
        u64 moved = 0; // which arguments were std::move(x), which the tree forgets
    };
    UnorderedMap<u64, Named> named; // by the place of the call
    UnorderedSet<u64> writable; // where a built-in string or vector is named to call a method that hands out writable elements
    UnorderedSet<u64> taken; // where a variable is named in std::move() or a cast to T&&, which the tree may not show
    UnorderedSet<String> coroutine_types; // classes with a promise_type
    // Verdicts of the rules run at each member access and braced list, once a class is complete. Working them out each time doubled the check's time on a large unit.
    UnorderedMap<const StructDef*, UnorderedMap<u32, bool>> closed_fields;
    UnorderedMap<const StructDef*, bool> needs_ctor;
    UnorderedSet<String> own_std; // the classes the unit's own standard headers declare
    StringMap<CxxFnFacts> noted; // by qualified name, from API notes
    StringMap<CxxClassFacts> classes;  // by qualified name, see cxx_plain_name
    Vec<Pair<u64, u64>> unsafe;        // from key to key, what __unsafe covers
    bool in_unsafe(SrcLoc l) const {
        return std::ranges::any_of(unsafe, [&](auto& r) { return r.first <= key(l) && key(l) <= r.second; });
    }
    UnorderedSet<u64> nullable_vars;   // by the place of the name
    const CxxFnFacts* fn(SrcLoc l) const {
        auto it = fn_at.find(key(l));
        return it == fn_at.end() ? nullptr : &fns[it->second];
    }
    static u64 key(SrcLoc l) { return u64{l.line} << 32 | l.col; }
};
extern thread_local CxxUnit cxx_unit;

// ---- What is known of the library. Rules ask for these, never for a name: the tables in strict_cxx_lib.cpp say which
// names each holds for, and a call or class of the library that no table has is refused.

// Which operator a function is.
enum class CxxOp : u8 { None, Assign, Index, Star, Arrow, Call, Equal, Unequal, Order, Step /* ++ -- += -= */, In /* >> */, Bool, Plus, Other };
CxxOp cxx_operator(StringView member);

// What a call does.
enum class CxxAct : u8 {
    // Positions in a container
    First, Last,     // its first position, and the one past its last
    Walks,           // makes a position from another, and reads no element
    Wraps,           // makes an iterator that stands where the one it is given does
    AppendsTo,       // makes an iterator that adds to the container
    Finds,           // its result is a position, which may be the end
    TakesRange,      // a member whose iterators are a range of another container
    Inserts,         // puts elements before the position it is given first
    Cuts,            // takes out what is at a position, or from one to another
    Middle,          // its second iterator is inside the range of the other two
    SwapsAt,         // swaps the elements at two positions
    // Elements
    At,              // hands out the element at an index, which it checks
    Ends,            // hands out the first or last element
    Data,            // hands out a raw pointer to the elements
    Size, Empty,     // says how many there are, and whether there is none
    Adds, AddsCount, // there is one after it; as many as its first number says
    TakesOne,        // takes the first or last one out
    ShrinksTo,       // makes a string as long as it is told, for pop_back() by one less
    Resizes, Fills,  // makes copies of one value, as many as it is told or as there are
    Removes,         // takes elements out, and reads none it is given
    Splices,         // moves elements from one container to another
    Builds,          // makes an element from its arguments
    Checks,          // stops the program when an index is not less than a size
    AssignsRange,    // the range its last two arguments make replaces the elements
    Part, Shortens,  // a view of some of a view; makes the view itself shorter
    Compacts,        // leaves moved-from elements at the end
    // The object
    Moves,           // std::move and std::forward
    Same,            // gives back its argument
    Swaps, Exchanges,
    Empties, Resets, Releases, // leaves it with nothing; with nothing or a new value; gives what it owned away
    Reaches,         // hands out what a smart pointer points to
    PointsAt,        // hands out a raw pointer to an object or a text, which is no position
    OfSome, // picks one element of a range, which has to hold one
    Classifies, // looks a character up in a table that has only 0 to 255 and EOF
    Starts, // gives its arguments to threads
    Fails, // reads the error of an object that holds one instead of a value
    HasValue, MayBeEmpty, // says whether the object holds something; its result may hold nothing
    Terminated,      // its result is text that ends in a zero
    Lasting,         // ... and that nothing the program does with its objects frees
    Address,         // the address of its argument
    Makes,           // makes an object from its arguments
    Selects,         // hands out a part of a tuple or variant
    // What it is given
    UsesOnce,        // calls the function, or uses the lock, that it is given before it returns, and keeps neither
    Writes,          // writes through an iterator or a reference it is given
    Calm,            // runs no code of the elements
    Folds,           // stores what the function returns, and gives it back to the function
    ThroughPointer,  // calls what a function pointer is to
    StoresValue,     // copies its last argument into the elements
    StoresResult,    // puts what the function returns into the elements
    Each,            // calls the function with one element at a time
    Picks,           // gives back a reference to one of its arguments
    Binds,           // copies its arguments into its result, and nothing says which
    Throws,          // copies its argument into an exception
    Truncates,       // makes a whole number of its argument
    BitCast, AsBytes,
    SetsLoad,        // sets how full a hash table gets, when it is given an argument
    Waits,           // for a condition variable
    LooksFrom,       // a search in text, with the place to start at before the length
    DefaultResource,
    // C
    Raw,             // reads or writes through a raw pointer
    Closes,          // a descriptor
    Leaves,          // throws
    Coroutine,       // a member of a promise or an awaiter, which the compiler calls
};

// What a class is.
enum class CxxIs : u8 {
    View,          // points into something else
    Iterator, Unchecked, Listing, // an iterator; one that does not check its own bounds; one of a directory
    Inserter, StreamIterator,
    InitList,
    Holder,        // has elements of the type it is made for
    Counted,       // checks an index against its size(), which tests are followed for
    Array, Span, Text, TextView, Map,
    PointerMade,   // can be made from a raw pointer or a pair of iterators
    Smart, Shared, Weak, // owns through a pointer; with other owners; without keeping it alive
    Fallible,      // may hold no value
    Pair, Tuple,
    Inline,        // has its elements in itself, so changing it frees only what they free
    Single,        // holds one value at most
    Choice,        // holds one of several
    Function,      // keeps something to call
    Erased,        // holds a value of any type
    Traits,        // says what the library is to believe about its elements
    OneThread,     // holds what nothing says the type of, so it stays on its thread
    Movable,       // goes to another thread when the types it is made for may, whatever its fields are
    BuildsPart,    // hands its constructor's arguments to a constructor of what it holds
    Repointed,     // assigning to it can make a view in it point elsewhere
    Followed,      // what the views in it point to is followed
    NoViews,       // a view in its type is not one it holds
    Refused,       // on no list
    Unset,         // starts as whatever was in memory
    Storage,       // what it holds is in its fields, and is destroyed when it is given a new value
    OpenFields,    // the front end reads and writes its fields
    Tag,           // says which constructor is meant
    NullValue,     // stands for no value
    Lock, HandedOn, // a lock on a mutex; one that can be handed on
    TakesTurns,    // locks itself for each use
    SharesReads,   // ... except that several may read at once
    Guard,         // holds the lock of what it hands out
    Mutex, Condition, Thread, Atomic,
    Stream, Allocator, Resource, Arena, // Arena: a memory resource that frees everything at once
    CoroutineHandle, Task, Fixed, // Fixed: its members' results borrow nothing
    MakesAll, MakesFirst, // made of nothing, it makes a value of each type it is given, or of the first
};

template <class E> struct CxxSet {
    u128 bits = 0;
    static constexpr u128 bit(E e) { return u128{1} << u8(e); }
    void add(E e) { bits |= bit(e); }
    bool any(auto... e) const { return (bits & (bit(e) | ...)) != 0; }
};
static_assert(u8(CxxAct::Coroutine) < 128 && u8(CxxIs::MakesFirst) < 128, "a set has one bit for each");
using CxxActs = CxxSet<CxxAct>;
using CxxTraits = CxxSet<CxxIs>;
// cls is the class's name without 'std::', and empty for a function that is no member.
CxxActs cxx_lib_acts(StringView cls, StringView name);
inline CxxActs cxx_lib_acts(StringView function) { return cxx_lib_acts({}, function); }
CxxTraits cxx_lib_traits(StringView full);
// The methods a range-for calls, on a class of the program too.
inline constexpr StringView cxx_range_begin = "begin", cxx_range_end = "end";
// What says how much there is in a range of the program's own.
inline constexpr StringView cxx_range_members[] = {cxx_range_begin, cxx_range_end, "cbegin", "cend", "rbegin", "rend", "crbegin", "crend", "size", "ssize", "data", "cdata", "empty"};

struct CxxLibClass {
    char kind = '?'; // o owns what it holds, n holds a borrow, v a view, w a view of what never changes, ? nothing known
    UnorderedMap<u32, CxxEffect> members;
};
const CxxLibClass* cxx_lib_class(StringView name);
// The standard name of what the built-in library calls something else, or empty.
StringView cxx_public_class(StringView name);
StringView cxx_public_function(StringView name);
// The name of the algorithm of std::ranges that a call is to, or empty.
StringView cxx_range_algorithm(StringView cls, StringView member);
// A function in this namespace is what checked code is to call.
bool cxx_vouched_namespace(StringView name);
// What the runtime function a string or vector operation became does with each argument (strict_cxx_lib.cpp), or empty.
bool cxx_builtin_known(StringView cls, StringView member);
StringView cxx_runtime_effects(StringView name);
struct CxxSays {
    int code;
    const char* text;
};
struct CxxArgument {
    bool constant, number;
    i64 value;
    StringView name;
};
// The only arguments a program may give this function, and which rule says so; none when it may give any. A list has a word for
// each argument, and '; ' comes before another list. A word is a number, 0..9 for one from 0 to 9, names of variables with '|'
// between them, '#' for any number or '_' for anything. 'alone' is for a call whose result nothing may use.
struct CxxOnlyWith {
    StringView name, arguments;
    CxxSays says;
    bool alone = false;
    bool allows(const Vec<CxxArgument>& given) const;
};
const CxxOnlyWith* cxx_only_with(StringView name);
bool cxx_lib_writable_form(StringView member);
bool cxx_lib_type_listed(StringView name);
bool cxx_lib_function_listed(StringView name);
// Safe C++'s number for the mistake (SafeCXXErrors.def there), which its page of errors explains; 0 when it has none.
inline void cxx_error(SrcLoc at, int code, const String& text) {
    error(at, "{}", with_code(text, "SCX", code));
}

inline bool cxx_reserved(StringView n) { return n.starts_with("__") || (n.size() > 1 && n[0] == '_' && n[1] >= 'A' && n[1] <= 'Z'); }

// A qualified name with the unit's own library back under its real name and inline namespaces left out.
String cxx_plain_name(String s);

// Whether tokens[at] is inside __unsafe (strict_ban.cpp).
bool strict_covered(const LexResult& lx, usize from, usize at);

// Constructs that are refused by how they are written.
void strict_cxx_tokens(LexResult& lx, usize from);
void strict_cxx_facts(LexResult& lx, usize from);

}
