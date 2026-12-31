// MIT License, see LICENSE
// --strict: the number Safe C or Safe C++ gives a mistake, which their pages of errors explain. The code is named where
// the error is reported, so a message can change its words and keep it.

#pragma once
#include "front/lexer.h"

namespace Ftl {

// The names and numbers of Safe C's SafeCErrors.def.
enum class SafeC : u8 {
    None = 0, // a rule Safe C doesn't have
    UseAfterEnd = 1, // a pointer is used after what it points to was freed, moved or replaced
    PoolEnded = 2, // a pool could be freed or reset while pointers into it are in use
    OrderOfEvaluation = 3, // C doesn't say which side of this expression runs first
    MayLeak = 4, // memory may never be freed
    NotTheOwner = 5, // a pointer that doesn't own its memory is used as the owner
    WrongDeallocator = 6, // memory is given back by the wrong function
    CopiesOwner = 7, // a copy of a struct would leave two owners of one allocation
    OwnerOutArgument = 8, // an owner out parameter is given something other than an owner variable
    TakeOperand = 9, // '_Take' is used on something it can't move out of
    PoolContents = 10, // a pool block or pool struct holds something a pool can't
    OutlivesReferent = 11, // a pointer could outlive what it points to
    PoolLifetime = 12, // a pointer isn't known to be in the pool it is said to live in
    ReturnedBorrow = 13, // the result borrows from something the signature doesn't say
    StaticOnly = 14, // a '_Static' pointer is given something other than a literal or a global
    ViewUse = 15, // a '_View' is used in a way that loses track of what it borrows
    SharedOwnerArguments = 16, // two arguments of a call reach the same owner, and the call may change it
    Restrict = 17, // 'restrict' promises there is no alias, and nothing checks it
    ReadBeforeSet = 18, // memory is read before it is set
    NotZeroed = 19, // memory that will hold pointers doesn't start zeroed
    PartlyReplaced = 20, // an initializer replaces or repeats part of a value
    IgnoredResult = 21, // a result that says whether the call worked is ignored
    RunsBeforeMain = 22, // a function runs before or after 'main'
    MayBeNull = 23, // a pointer that may be null is used as one that isn't
    SharedMutable = 24, // any thread could change this without a lock
    Guarded = 25, // data guarded by a lock is reached without it, or could be after it is given back
    LockNotHeld = 26, // a lock isn't held, or is still held, where it must not be
    LockUnknown = 27, // a lock is used in a way that hides which lock it is
    AtomicBypassed = 28, // an '_Atomic' object or a lock is accessed without its atomic operations
    SignalHandler = 29, // a signal handler does something that isn't safe in the middle of other code
    SentBorrow = 30, // something sent to another thread isn't wholly its own
    NotProven = 31, // an access isn't proven in bounds, in code that can't have a run-time check
    OutOfBounds = 32, // an access or a conversion would go out of bounds
    CountChanged = 33, // a pointer and its count could stop matching
    LengthUnknown = 34, // nothing says or checks how long this memory is
    Terminator = 35, // a string could lose its terminator, or isn't known to have one
    UnionMember = 36, // a union member is used without knowing it is the live one
    UnionDeclaration = 37, // a union doesn't say which member is live, or can't
    PointerCast = 38, // a cast or a copy could make memory be read as the wrong type
    Misaligned = 39, // an address may not be aligned for its type
    ConstRemoved = 40, // memory that must not change could be written
    FormatString = 41, // a format and its arguments aren't checked against each other
    FunctionType = 42, // a function doesn't match the type or annotations it is called through
    UncheckedCall = 43, // nothing says what this function accesses, keeps or frees
    UncheckedPointer = 44, // an '_Unchecked' pointer is dereferenced in checked code
    KindNotChecked = 45, // Safe C has no rules for this kind of code
    NoOwnershipRule = 46, // the ownership check can't follow this value or this code
    TrustedPromise = 47, // a declaration makes a promise nothing checks
    TurnsOffChecks = 48, // this could turn off Safe C's checks
    PrivateField = 50, // a private field is used outside the code that keeps its promises
    UndefinedArithmetic = 51, // this arithmetic is always undefined
    MissingReturn = 52, // a function can end without returning a value, or returns when it said it wouldn't
};

inline String with_code(const String& text, StringView kind, int code) {
    const String n = std::to_string(code);
    return code ? text + " [" + String(kind) + String(4 - n.size(), '0') + n + "]" : text;
}
// C++ errors have numbers of their own (cxx_error), also where a rule serves both languages.
inline String with_code(const String& text, SafeC code) {
    if (strict_cxx) return with_code(text, "SCX", code == SafeC::TurnsOffChecks ? 225 : 0);
    return with_code(text, "SC", int(code));
}

inline void strict_error(SrcLoc at, SafeC code, const char* text) { error(at, "{}", with_code(text, code)); }
template <class T, class... Ts>
void strict_error(SrcLoc at, SafeC code, FmtFor<T, Ts...> fmt, const T& a, const Ts&... as) {
    error(at, "{}", with_code(fmt_args(fmt.text, {FmtArg(a), FmtArg(as)...}), code));
}

}
