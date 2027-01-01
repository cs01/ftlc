// MIT License, see LICENSE
// --strict: what every rule family knows about the C library, one row per
// function. Headers don't say these things, and two lists of the same fact
// would drift apart, so a rule asks here and keeps no names of its own.

#pragma once
#include "front/strict_codes.h"

namespace Ftl {

// What a call does with the pointers it is given and returns.
enum class OwnLib : u8 {
    None, Reads, Stops, Frees, Reallocs, Callback, InsideFirst, InsideSecond, EndOut, OwnerOut, Owner, ZeroedOwner,
    UntilNextCall, Static,
};

namespace Libc {

enum Fact : u32 {
    MayBeNull = 1u << 0, // returns null on failure or when nothing is found; headers seldom say so
    Ends = 1u << 1, // never returns
    // Exactly the functions Safe C's prover believes this of: any other call may change every object others can reach.
    WritesNothing = 1u << 2, // changes no memory the program can name
    WritesArguments = 1u << 3, // writes only through its arguments
    TakesCharacter = 1u << 4, // takes a character or EOF, and indexes a table with it
    TakesStrings = 1u << 5, // a parameter with no annotation takes a string
    KeepsString = 1u << 6, // keeps a string it is given, or changes it later
    ReadsString = 1u << 7, // reads its strings during the call only
    Prints = 1u << 8, // reads its extra arguments during the call only
    OtherResult = 1u << 9, // its result does not point into a string it was given
    ReturnsString = 1u << 10, // returns a string or null
    ReturnsInside = 1u << 11, // its result ends where the string it was given does
    ReturnsCharacter = 1u << 12, // returns a character or EOF
    WantsEnd = 1u << 13, // reads to a terminator, and its limit is no promise that there is one
    CompilerKnows = 1u << 14, // the C library's whatever declares it
    HeaderDeclares = 1u << 15, // refused when the program declares it by hand
    ReadsOnly = 1u << 16, // leaves what an earlier call returned as it was
    AnyThread = 1u << 17, // takes and returns no pointer, and any thread may call it at any time
    NotYours = 1u << 18, // the program may not define one, as with every row that has an owner column
    ReturnsLength = 1u << 19, // returns where the terminator of its string is
    Terminates = 1u << 20, // ends the text it writes, unless it fails
    StopsAtEnd = 1u << 21, // stops at the terminator or at its limit, whichever comes first
    Scans = 1u << 22, // writes to its extra arguments what a format string says
    AnySize = 1u << 23, // takes back memory of any size
    SharedText = 1u << 24, // returns text any thread may be handed, so nobody may change it; headers leave out the 'const'
    MayCreate = 1u << 25, // its last named argument holds flags, and some of them make it read a file mode after that
    KeptApart = 1u << 26, // what its first two pointers reach must not overlap
};
// O_CREAT and what O_TMPFILE adds to O_DIRECTORY, on every Linux FTLC compiles for.
constexpr i64 creates = 0100 | 020000000;

// Why no call is allowed; the texts are in 'reasons'.
enum class Ban : u8 {
    None, AnyLength, WholePath, Remembers, TempName, Address, SharedTime, SharedResult, Setting, Conversion,
    Generator, Signgam, HashTable, SharedList, Environment, Transform, KeepsBuffer, Uncounted, NotZeroed,
    Vfork, Break, Reopen, Jumps, TooBig, ErrorText, Unlocked, NoEnd, Unsized,
};
struct Reason {
    StringView why, instead;
    SafeC code = SafeC::UncheckedCall;
};
constexpr Reason reasons[] = {
    {},
    {"writes text of any length into the buffer it is given", // AnyLength
     "use 'fgets' to read a line, or 'snprintf(buffer, sizeof buffer, ...)' to make text"},
    {"writes text of any length into the buffer it is given", // WholePath
     "use 'realpath(path, NULL)' and free the result, 'getcwd', or 'strftime'"},
    {"writes into the string and remembers it between calls", // Remembers
     "use 'strcspn' for where each word ends"},
    {"names a file that another program may create first", // TempName
     "use 'mkstemp'"},
    {"writes an address as long as '*len' says, past the end of a 'struct sockaddr'", // Address
     "pass NULL for the address and its length"},
    {"returns memory the whole program shares", // SharedTime
     "use 'localtime_r' or 'gmtime_r', and 'strftime'"},
    {"returns memory the next call changes", // SharedResult
     "use the function whose name ends in '_r', or copy what you need in a small '__unsafe' function"},
    {"changes a setting every thread is using", // Setting
     "set it before threads start, in a small '__unsafe' function"},
    {"keeps a conversion state the whole program shares", // Conversion
     "use 'mbrtowc', 'mbrlen' or 'wcrtomb' with a state of your own"},
    {"uses one generator the whole program shares", // Generator
     "use 'rand_r', 'erand48', 'nrand48' or 'jrand48' with a state of your own"},
    {"writes 'signgam', which the whole program shares", // Signgam
     "use 'lgamma_r'"},
    {"uses the one hash table the whole program shares", // HashTable
     "use a table of your own"},
    {"changes a list or file the whole program shares", // SharedList
     "call it from one thread, in a small '__unsafe' function"},
    {"changes the environment, which may free what 'getenv' returned", // Environment
     "call it before any 'getenv', in a small '__unsafe' function"},
    {"returns a length that may be more than it wrote", // Transform
     "use 'strcoll'"},
    {"keeps the buffer it is given", // KeepsBuffer
     "keep the buffer the stream has"},
    {"reads and writes a length nothing checks", // Uncounted
     "use a loop"},
    {"returns memory that is not zeroed", // NotZeroed
     "use 'calloc'"},
    {"shares the parent's memory", // Vfork
     "use 'posix_spawn' in a small '__unsafe' function"},
    {"takes memory away from under 'malloc'", // Break
     "use 'malloc'"},
    {"closes its stream even when it fails", // Reopen
     "use 'fclose' and 'fopen'"},
    {"goes back past frees and checks", // Jumps
     "return a result that says what failed"},
    {"is undefined for a number too big", // TooBig
     "use 'strtol'"},
    {"may write its text into one buffer every thread shares", // ErrorText
     "use 'strerror_r', or 'perror'", SafeC::SharedMutable},
    {"uses a stream without its lock, which another thread may be using", // Unlocked
     "use the function whose name doesn't end in '_unlocked'"},
    {"has a limit that is not the size of its buffer, and may leave the text without an end", // NoEnd
     "use 'strlcpy' or 'strlcat' with the size of the buffer"},
    {"reads and writes memory whose size no type says", // Unsized
     "call it from a small '__unsafe' function that checks the sizes"},
};

// What a call may reach through one of its pointers, as the header doesn't say it. A row has one for every pointer it is
// given except a 'const char *', which is a string, a 'FILE *' and a function: without one no call is
// allowed. A 'va_list' is a pointer here. No argument with a row may be null unless this says so.
struct Memory {
    enum Kind : u8 { One, Fixed, Bytes, Elements, Text } kind = One;
    i8 ptr = -1, size = -1, times = -1; // the parameter, the one holding its size, and one that multiplies it
    u8 fixed = 0;
    bool null = false;
};
constexpr Memory one(i8 ptr) { return {Memory::One, ptr}; }                                           // one object of its type
constexpr Memory fixed(i8 ptr, u8 bytes) { return {Memory::Fixed, ptr, -1, -1, bytes}; }              // that many bytes
constexpr Memory bytes(i8 ptr, i8 size, i8 times = -1) { return {Memory::Bytes, ptr, size, times}; }  // as many as an argument says
constexpr Memory elements(i8 ptr, i8 size) { return {Memory::Elements, ptr, size}; }                  // the same, of its type
constexpr Memory text(i8 ptr) { return {Memory::Text, ptr}; }                                         // up to a terminator
constexpr Memory or_null(Memory m) { return m.null = true, m; }

// The arguments that say, multiplied, how many bytes it returns.
struct Made {
    i8 size = -1, times = -1;
};

struct Fn {
    StringView name;
    u32 facts = 0;
    OwnLib own = OwnLib::None;
    Ban ban = Ban::None;
    StringView closer = ""; // frees what it returns
    Memory memory[3] = {};
    Made made = {};
    i8 most = -1; // returns -1, or no more than this argument
};

// Sorted by name.
constexpr Fn functions[] = {
    {"_Exit", Ends | CompilerKnows | AnyThread},
    {"___errno", 0, OwnLib::Static},
    {"___mb_cur_max", AnyThread},
    {"__assert_fail", 0, OwnLib::Stops},
    {"__assert_rtn", 0, OwnLib::Stops},
    {"__bswap_16", AnyThread}, {"__bswap_32", AnyThread}, {"__bswap_64", AnyThread}, {"__builtin_assume", AnyThread},
    {"__builtin_bswap32", AnyThread}, {"__builtin_bswap64", AnyThread}, {"__builtin_expect", AnyThread},
    {"__builtin_fabs", AnyThread}, {"__builtin_fabsf", AnyThread}, {"__builtin_fabsl", AnyThread},
    {"__builtin_inf", AnyThread}, {"__builtin_inff", AnyThread}, {"__builtin_infl", AnyThread},
    {"__builtin_trap", Ends},
    {"__builtin_unreachable", Ends},
    {"__ceilf16", AnyThread}, {"__copysignf16", AnyThread}, {"__cospi", AnyThread}, {"__cospif", AnyThread},
    {"__errno_location", WritesNothing, OwnLib::Static},
    {"__error", WritesNothing, OwnLib::Static},
    {"__exp10", AnyThread}, {"__exp10f", AnyThread}, {"__fabsf16", AnyThread}, {"__floorf16", AnyThread},
    {"__fmaf16", AnyThread}, {"__fmaxf16", AnyThread}, {"__fminf16", AnyThread}, {"__fpclassifyd", AnyThread},
    {"__fpclassifyf", AnyThread}, {"__fpclassifyl", AnyThread},
    {"__ftl_alloc", WritesNothing},
    {"__ftl_free", WritesNothing, OwnLib::None, Ban::None, "", {or_null(one(0))}},
    {"__hypotf16", AnyThread}, {"__inline_isfinited", AnyThread}, {"__inline_isfinitef", AnyThread},
    {"__inline_isfinitel", AnyThread}, {"__inline_isinfd", AnyThread}, {"__inline_isinff", AnyThread},
    {"__inline_isinfl", AnyThread}, {"__inline_isnand", AnyThread}, {"__inline_isnanf", AnyThread},
    {"__inline_isnanl", AnyThread}, {"__inline_isnormald", AnyThread}, {"__inline_isnormalf", AnyThread},
    {"__inline_isnormall", AnyThread}, {"__inline_signbitd", AnyThread}, {"__inline_signbitf", AnyThread},
    {"__inline_signbitl", AnyThread}, {"__nextafterf16", AnyThread}, {"__rintf16", AnyThread}, {"__roundf16", AnyThread},
    {"__sigbits", AnyThread}, {"__sincos_stret", AnyThread}, {"__sincosf_stret", AnyThread}, {"__sincospi_stret", AnyThread},
    {"__sincospif_stret", AnyThread}, {"__sinpi", AnyThread}, {"__sinpif", AnyThread}, {"__sqrtf16", AnyThread},
    {"__tanpi", AnyThread}, {"__tanpif", AnyThread}, {"__truncf16", AnyThread}, {"__uint16_identity", AnyThread},
    {"__uint32_identity", AnyThread}, {"__uint64_identity", AnyThread},
    {"_exit", Ends | CompilerKnows | AnyThread, OwnLib::Stops},
    {"_int_to_time", AnyThread}, {"_long_to_time", AnyThread}, {"_time32_to_time", AnyThread}, {"_time64_to_time", AnyThread},
    {"_time_to_int", AnyThread}, {"_time_to_long", AnyThread}, {"_time_to_time32", AnyThread}, {"_time_to_time64", AnyThread},
    {"abort", Ends | CompilerKnows | AnyThread, OwnLib::Stops},
    {"abs", WritesNothing | CompilerKnows | AnyThread | NotYours},
    {"accept", 0, OwnLib::Reads, Ban::Address, "", {or_null(one(1)), or_null(one(2))}},
    {"accept4", 0, OwnLib::None, Ban::Address, "", {or_null(one(1)), or_null(one(2))}},
    {"access", ReadsString, OwnLib::Reads},
    {"acos", AnyThread}, {"acosf", AnyThread}, {"acosh", AnyThread}, {"acoshf", AnyThread}, {"acoshl", AnyThread},
    {"acosl", AnyThread}, {"alarm", AnyThread},
    {"aligned_alloc", MayBeNull | WritesNothing | CompilerKnows | NotYours, OwnLib::None, Ban::None, "", {}, {1}},
    {"alloca", CompilerKnows},
    {"arc4random", AnyThread}, {"arc4random_stir", AnyThread}, {"arc4random_uniform", AnyThread},
    {"asctime", ReturnsString, OwnLib::UntilNextCall, Ban::SharedTime},
    {"asctime_r", 0, OwnLib::None, Ban::WholePath},
    {"asin", AnyThread}, {"asinf", AnyThread}, {"asinh", AnyThread}, {"asinhf", AnyThread}, {"asinhl", AnyThread},
    {"asinl", AnyThread},
    {"asprintf", 0, OwnLib::OwnerOut, Ban::None, "", {one(0)}},
    {"atan", AnyThread}, {"atan2", AnyThread}, {"atan2f", AnyThread}, {"atan2l", AnyThread}, {"atanf", AnyThread},
    {"atanh", AnyThread}, {"atanhf", AnyThread}, {"atanhl", AnyThread}, {"atanl", AnyThread},
    {"atexit", 0, OwnLib::Callback},
    {"atof", TakesStrings | ReadsString, OwnLib::Reads},
    {"atoi", TakesStrings | ReadsString, OwnLib::Reads, Ban::TooBig},
    {"atol", TakesStrings | ReadsString, OwnLib::Reads, Ban::TooBig},
    {"atoll", ReadsString, OwnLib::None, Ban::TooBig},
    {"atomic_signal_fence", AnyThread}, {"atomic_thread_fence", AnyThread},
    {"bcmp", CompilerKnows, OwnLib::None, Ban::None, "", {bytes(0, 2), bytes(1, 2)}},
    {"bcopy", CompilerKnows | HeaderDeclares, OwnLib::None, Ban::None, "", {bytes(0, 2), bytes(1, 2)}},
    {"bind", 0, OwnLib::Reads, Ban::None, "", {bytes(1, 2)}},
    {"brk", 0, OwnLib::None, Ban::Break},
    {"bsearch", MayBeNull, OwnLib::InsideSecond, Ban::None, "", {one(0), bytes(1, 2, 3)}},
    {"btowc", AnyThread},
    {"bzero", CompilerKnows | HeaderDeclares, OwnLib::Reads, Ban::None, "", {bytes(0, 1)}},
    {"calloc", MayBeNull | WritesNothing | CompilerKnows, OwnLib::ZeroedOwner, Ban::None, "free", {}, {0, 1}},
    {"cbrt", AnyThread}, {"cbrtf", AnyThread}, {"cbrtl", AnyThread}, {"ceil", AnyThread}, {"ceilf", AnyThread},
    {"ceill", AnyThread},
    {"chdir", ReadsString},
    {"clearerr", 0, OwnLib::Reads},
    {"clearerr_unlocked", 0, OwnLib::None, Ban::Unlocked},
    {"clock", AnyThread},
    {"clock_gettime", 0, OwnLib::Reads, Ban::None, "", {one(1)}},
    {"clock_gettime_nsec_np", AnyThread},
    {"close", AnyThread, OwnLib::Reads},
    {"closedir", 0, OwnLib::Frees, Ban::None, "", {one(0)}},
    {"closelog", AnyThread},
    {"connect", 0, OwnLib::Reads, Ban::None, "", {bytes(1, 2)}},
    {"copysign", AnyThread}, {"copysignf", AnyThread}, {"copysignl", AnyThread}, {"cos", AnyThread}, {"cosf", AnyThread},
    {"cosh", AnyThread}, {"coshf", AnyThread}, {"coshl", AnyThread}, {"cosl", AnyThread},
    {"ctime", ReturnsString, OwnLib::UntilNextCall, Ban::SharedTime},
    {"ctime_r", 0, OwnLib::None, Ban::WholePath},
    {"daemon", AnyThread}, {"difftime", AnyThread}, {"digittoint", AnyThread}, {"disconnectx", AnyThread}, {"div", AnyThread},
    {"dprintf", ReadsString | Prints, OwnLib::Reads},
    {"drand48", 0, OwnLib::None, Ban::Generator},
    {"dup", AnyThread}, {"dup2", AnyThread}, {"dup3", AnyThread},
    {"endfsent", 0, OwnLib::None, Ban::SharedList},
    {"endgrent", 0, OwnLib::None, Ban::SharedList},
    {"endhostent", 0, OwnLib::None, Ban::SharedList},
    {"endnetent", 0, OwnLib::None, Ban::SharedList},
    {"endnetgrent", 0, OwnLib::None, Ban::SharedList},
    {"endprotoent", 0, OwnLib::None, Ban::SharedList},
    {"endpwent", 0, OwnLib::None, Ban::SharedList},
    {"endservent", 0, OwnLib::None, Ban::SharedList},
    {"endttyent", 0, OwnLib::None, Ban::SharedList},
    {"endusershell", 0, OwnLib::None, Ban::SharedList},
    {"endutxent", 0, OwnLib::None, Ban::SharedList},
    {"epoll_create", AnyThread}, {"epoll_create1", AnyThread}, {"erf", AnyThread}, {"erfc", AnyThread}, {"erfcf", AnyThread},
    {"erfcl", AnyThread}, {"erff", AnyThread}, {"erfl", AnyThread}, {"eventfd", AnyThread},
    {"exit", Ends | CompilerKnows | AnyThread, OwnLib::Stops},
    {"exp", AnyThread}, {"exp2", AnyThread}, {"exp2f", AnyThread}, {"exp2l", AnyThread}, {"expf", AnyThread},
    {"expl", AnyThread}, {"expm1", AnyThread}, {"expm1f", AnyThread}, {"expm1l", AnyThread}, {"fabs", AnyThread},
    {"fabsf", AnyThread}, {"fabsl", AnyThread}, {"fallocate", AnyThread}, {"fchdir", AnyThread}, {"fchflags", AnyThread},
    {"fchmod", AnyThread}, {"fchown", AnyThread},
    {"fclose", WritesArguments, OwnLib::Frees},
    {"fdatasync", AnyThread}, {"fdim", AnyThread}, {"fdimf", AnyThread}, {"fdiml", AnyThread},
    {"fdopen", 0, OwnLib::Owner, Ban::None, "fclose"},
    {"feclearexcept", AnyThread}, {"fegetround", AnyThread},
    {"feof", 0, OwnLib::Reads},
    {"feof_unlocked", 0, OwnLib::None, Ban::Unlocked},
    {"feraiseexcept", AnyThread},
    {"ferror", 0, OwnLib::Reads},
    {"ferror_unlocked", 0, OwnLib::None, Ban::Unlocked},
    {"fesetround", AnyThread}, {"fetestexcept", AnyThread},
    {"fflush", WritesArguments, OwnLib::Reads, Ban::None, "", {or_null(one(0))}},
    {"fflush_unlocked", 0, OwnLib::None, Ban::Unlocked},
    {"ffs", AnyThread}, {"ffsl", AnyThread}, {"ffsll", AnyThread},
    {"fgetc", ReturnsCharacter, OwnLib::Reads},
    {"fgetc_unlocked", 0, OwnLib::None, Ban::Unlocked},
    {"fgetpos", 0, OwnLib::Reads, Ban::None, "", {one(1)}},
    {"fgets", 0, OwnLib::InsideFirst, Ban::None, "", {bytes(0, 1)}},
    {"fgets_unlocked", 0, OwnLib::None, Ban::Unlocked},
    {"fgetwc_unlocked", 0, OwnLib::None, Ban::Unlocked},
    {"fgetws_unlocked", 0, OwnLib::None, Ban::Unlocked},
    {"fileno", 0, OwnLib::Reads},
    {"fileno_unlocked", 0, OwnLib::None, Ban::Unlocked},
    {"flock", AnyThread}, {"floor", AnyThread}, {"floorf", AnyThread}, {"floorl", AnyThread}, {"fls", AnyThread},
    {"flsl", AnyThread}, {"flsll", AnyThread}, {"fma", AnyThread}, {"fmaf", AnyThread}, {"fmal", AnyThread},
    {"fmax", AnyThread}, {"fmaxf", AnyThread}, {"fmaxl", AnyThread}, {"fmin", AnyThread}, {"fminf", AnyThread},
    {"fminl", AnyThread}, {"fmod", AnyThread}, {"fmodf", AnyThread}, {"fmodl", AnyThread},
    {"fopen", MayBeNull | WritesNothing | TakesStrings | ReadsString | CompilerKnows, OwnLib::Owner, Ban::None, "fclose"},
    {"fork", AnyThread}, {"fpathconf", AnyThread},
    {"fprintf", TakesStrings | ReadsString | Prints | CompilerKnows, OwnLib::Reads},
    {"fputc", WritesArguments, OwnLib::Reads},
    {"fputc_unlocked", 0, OwnLib::None, Ban::Unlocked},
    {"fputs", WritesArguments | TakesStrings | ReadsString, OwnLib::Reads},
    {"fputs_unlocked", 0, OwnLib::None, Ban::Unlocked},
    {"fputwc_unlocked", 0, OwnLib::None, Ban::Unlocked},
    {"fputws_unlocked", 0, OwnLib::None, Ban::Unlocked},
    {"fread", WritesArguments | CompilerKnows, OwnLib::Reads, Ban::None, "", {bytes(0, 1, 2)}, {}, 2},
    {"fread_unlocked", 0, OwnLib::None, Ban::Unlocked},
    {"free", WritesNothing | CompilerKnows | AnySize, OwnLib::Frees, Ban::None, "", {or_null(one(0))}},
    {"freopen", MayBeNull | ReadsString, OwnLib::None, Ban::Reopen},
    {"frexp", CompilerKnows, OwnLib::Reads, Ban::None, "", {one(1)}},
    {"fscanf", CompilerKnows | Scans, OwnLib::Reads},
    {"fseek", 0, OwnLib::Reads},
    {"fsetpos", 0, OwnLib::Reads, Ban::None, "", {one(1)}},
    {"fstat", 0, OwnLib::Reads, Ban::None, "", {one(1)}},
    {"fsync", AnyThread}, {"fsync_volume_np", AnyThread},
    {"ftell", 0, OwnLib::Reads},
    {"ftruncate", AnyThread}, {"funmount", AnyThread},
    {"fwrite", WritesArguments | CompilerKnows, OwnLib::Reads, Ban::None, "", {bytes(0, 1, 2)}, {}, 2},
    {"fwrite_unlocked", 0, OwnLib::None, Ban::Unlocked},
    {"gai_strerror", ReturnsString},
    {"getc", ReturnsCharacter, OwnLib::Reads},
    {"getc_unlocked", NotYours, OwnLib::None, Ban::Unlocked},
    {"getchar", ReturnsCharacter | AnyThread | NotYours},
    {"getchar_unlocked", NotYours, OwnLib::None, Ban::Unlocked},
    {"getcwd", 0, OwnLib::InsideFirst, Ban::None, "", {or_null(bytes(0, 1))}},
    {"getdtablesize", AnyThread}, {"getegid", AnyThread},
    {"getenv", MayBeNull | ReadsString | OtherResult | ReturnsString | SharedText, OwnLib::UntilNextCall},
    {"geteuid", AnyThread}, {"getgid", AnyThread},
    {"gethostbyaddr", 0, OwnLib::None, Ban::SharedResult},
    {"gethostbyname", 0, OwnLib::None, Ban::SharedResult},
    {"gethostid", AnyThread}, {"getiopolicy_np", AnyThread},
    {"getlogin", 0, OwnLib::None, Ban::SharedResult},
    {"getlogin_r", 0, OwnLib::Reads, Ban::None, "", {bytes(0, 1)}},
    {"getpagesize", AnyThread}, {"getpgid", AnyThread}, {"getpgrp", AnyThread}, {"getpid", AnyThread}, {"getppid", AnyThread},
    {"getpriority", AnyThread},
    {"gets", 0, OwnLib::None, Ban::AnyLength},
    {"getsid", AnyThread},
    {"getsockopt", 0, OwnLib::Reads, Ban::Unsized},
    {"gettid", AnyThread},
    {"gettimeofday", 0, OwnLib::Reads, Ban::None, "", {one(0), or_null(fixed(1, 8))}},
    {"getuid", AnyThread}, {"getumask", AnyThread},
    {"getwc_unlocked", 0, OwnLib::None, Ban::Unlocked},
    {"getwchar", AnyThread},
    {"getwchar_unlocked", 0, OwnLib::None, Ban::Unlocked},
    {"getwd", 0, OwnLib::None, Ban::WholePath},
    {"gmtime", 0, OwnLib::UntilNextCall, Ban::SharedTime},
    {"gmtime_r", 0, OwnLib::InsideSecond, Ban::None, "", {one(0), one(1)}},
    {"gnu_dev_major", AnyThread}, {"gnu_dev_makedev", AnyThread}, {"gnu_dev_minor", AnyThread}, {"grantpt", AnyThread},
    {"hcreate", 0, OwnLib::None, Ban::HashTable},
    {"hdestroy", 0, OwnLib::None, Ban::HashTable},
    {"hsearch", 0, OwnLib::None, Ban::HashTable},
    {"htonl", AnyThread}, {"htons", AnyThread}, {"hypot", AnyThread}, {"hypotf", AnyThread}, {"hypotl", AnyThread},
    {"ilogb", AnyThread}, {"ilogbf", AnyThread}, {"ilogbl", AnyThread}, {"imaxabs", AnyThread}, {"imaxdiv", AnyThread},
    {"index", CompilerKnows},
    {"inet6_option_space", AnyThread}, {"inet6_rth_space", AnyThread}, {"inet6_rthdr_space", AnyThread},
    {"inet_lnaof", AnyThread}, {"inet_makeaddr", AnyThread}, {"inet_netof", AnyThread},
    {"inet_ntoa", 0, OwnLib::None, Ban::SharedResult},
    {"inotify_init", AnyThread}, {"inotify_init1", AnyThread}, {"inotify_rm_watch", AnyThread},
    {"isalnum", WritesNothing | TakesCharacter | CompilerKnows | AnyThread | NotYours},
    {"isalpha", WritesNothing | TakesCharacter | CompilerKnows | AnyThread | NotYours},
    {"isascii", AnyThread}, {"isatty", AnyThread},
    {"isblank", WritesNothing | TakesCharacter | CompilerKnows | AnyThread | NotYours},
    {"iscntrl", WritesNothing | TakesCharacter | CompilerKnows | AnyThread | NotYours},
    {"isdigit", WritesNothing | TakesCharacter | CompilerKnows | AnyThread | NotYours},
    {"isgraph", WritesNothing | TakesCharacter | CompilerKnows | AnyThread | NotYours},
    {"ishexnumber", AnyThread}, {"isideogram", AnyThread},
    {"islower", WritesNothing | TakesCharacter | CompilerKnows | AnyThread | NotYours},
    {"isnumber", AnyThread}, {"isphonogram", AnyThread},
    {"isprint", WritesNothing | TakesCharacter | CompilerKnows | AnyThread | NotYours},
    {"ispunct", WritesNothing | TakesCharacter | CompilerKnows | AnyThread | NotYours},
    {"isrune", AnyThread}, {"issetugid", AnyThread},
    {"isspace", WritesNothing | TakesCharacter | CompilerKnows | AnyThread | NotYours},
    {"isspecial", AnyThread},
    {"isupper", WritesNothing | TakesCharacter | CompilerKnows | AnyThread | NotYours},
    {"iswalnum", AnyThread}, {"iswalpha", AnyThread}, {"iswascii", AnyThread}, {"iswblank", AnyThread},
    {"iswcntrl", AnyThread}, {"iswdigit", AnyThread}, {"iswgraph", AnyThread}, {"iswhexnumber", AnyThread},
    {"iswideogram", AnyThread}, {"iswlower", AnyThread}, {"iswnumber", AnyThread}, {"iswphonogram", AnyThread},
    {"iswprint", AnyThread}, {"iswpunct", AnyThread}, {"iswrune", AnyThread}, {"iswspace", AnyThread},
    {"iswspecial", AnyThread}, {"iswupper", AnyThread}, {"iswxdigit", AnyThread},
    {"isxdigit", WritesNothing | TakesCharacter | CompilerKnows | AnyThread | NotYours},
    {"j0", AnyThread}, {"j1", AnyThread}, {"jn", AnyThread}, {"kdebug_signpost", AnyThread},
    {"kdebug_signpost_end", AnyThread}, {"kdebug_signpost_start", AnyThread}, {"kill", AnyThread}, {"killpg", AnyThread},
    {"kqueue", AnyThread},
    {"labs", WritesNothing | CompilerKnows | AnyThread | NotYours},
    {"ldexp", AnyThread}, {"ldexpf", AnyThread}, {"ldexpl", AnyThread}, {"ldiv", AnyThread},
    {"lgamma", 0, OwnLib::None, Ban::Signgam},
    {"lgammaf", 0, OwnLib::None, Ban::Signgam},
    {"lgammal", 0, OwnLib::None, Ban::Signgam},
    {"listen", AnyThread, OwnLib::Reads},
    {"llabs", WritesNothing | CompilerKnows | AnyThread | NotYours},
    {"lldiv", AnyThread}, {"llrint", AnyThread}, {"llrintf", AnyThread}, {"llrintl", AnyThread}, {"llround", AnyThread},
    {"llroundf", AnyThread}, {"llroundl", AnyThread},
    {"localeconv", 0, OwnLib::None, Ban::SharedResult},
    {"localtime", 0, OwnLib::UntilNextCall, Ban::SharedTime},
    {"localtime_r", 0, OwnLib::InsideSecond, Ban::None, "", {one(0), one(1)}},
    {"lockf", AnyThread}, {"log", AnyThread}, {"log10", AnyThread}, {"log10f", AnyThread}, {"log10l", AnyThread},
    {"log1p", AnyThread}, {"log1pf", AnyThread}, {"log1pl", AnyThread}, {"log2", AnyThread}, {"log2f", AnyThread},
    {"log2l", AnyThread}, {"logb", AnyThread}, {"logbf", AnyThread}, {"logbl", AnyThread}, {"logf", AnyThread},
    {"login_tty", AnyThread}, {"logl", AnyThread},
    {"longjmp", CompilerKnows, OwnLib::None, Ban::Jumps},
    {"longjmperror", AnyThread},
    {"lrand48", 0, OwnLib::None, Ban::Generator},
    {"lrint", AnyThread}, {"lrintf", AnyThread}, {"lrintl", AnyThread}, {"lround", AnyThread}, {"lroundf", AnyThread},
    {"lroundl", AnyThread}, {"lseek", AnyThread},
    {"lstat", ReadsString, OwnLib::Reads, Ban::None, "", {one(1)}},
    {"mach_absolute_time", AnyThread}, {"mach_approximate_time", AnyThread}, {"mach_continuous_approximate_time", AnyThread},
    {"mach_continuous_time", AnyThread}, {"mach_wait_until", AnyThread},
    {"malloc", MayBeNull | WritesNothing | CompilerKnows, OwnLib::Owner, Ban::None, "free", {}, {0}},
    {"malloc_good_size", AnyThread},
    {"mblen", 0, OwnLib::Reads, Ban::Conversion},
    {"mbstowcs", 0, OwnLib::Reads, Ban::None, "", {or_null(elements(0, 2))}},
    {"mbtowc", 0, OwnLib::Reads, Ban::Conversion},
    {"memccpy", CompilerKnows, OwnLib::None, Ban::Uncounted},
    {"memchr", MayBeNull | WritesNothing | CompilerKnows | HeaderDeclares | ReadsOnly, OwnLib::InsideFirst, Ban::None, "", {bytes(0, 2)}},
    {"memcmp", WritesNothing | CompilerKnows | HeaderDeclares | ReadsOnly, OwnLib::Reads, Ban::None, "", {bytes(0, 2), bytes(1, 2)}},
    {"memcpy", WritesArguments | CompilerKnows | HeaderDeclares | KeptApart, OwnLib::InsideFirst, Ban::None, "", {bytes(0, 2), bytes(1, 2)}},
    {"memmove", WritesArguments | CompilerKnows | HeaderDeclares, OwnLib::InsideFirst, Ban::None, "", {bytes(0, 2), bytes(1, 2)}},
    {"mempcpy", CompilerKnows},
    {"memset", WritesArguments | CompilerKnows | HeaderDeclares, OwnLib::InsideFirst, Ban::None, "", {bytes(0, 2)}},
    {"mkdir", ReadsString, OwnLib::Reads},
    {"mkstemp", 0, OwnLib::Reads, Ban::None, "", {text(0)}},
    {"mktemp", 0, OwnLib::None, Ban::TempName},
    {"mktime", 0, OwnLib::Reads, Ban::None, "", {one(0)}},
    {"mlockall", AnyThread},
    {"mrand48", 0, OwnLib::None, Ban::Generator},
    {"msgget", AnyThread}, {"mstats", AnyThread}, {"munlockall", AnyThread}, {"nearbyint", AnyThread},
    {"nearbyintf", AnyThread}, {"nearbyintl", AnyThread}, {"nextafter", AnyThread}, {"nextafterf", AnyThread},
    {"nextafterl", AnyThread}, {"nexttoward", AnyThread}, {"nexttowardf", AnyThread}, {"nexttowardl", AnyThread},
    {"nice", AnyThread}, {"ntohl", AnyThread}, {"ntohs", AnyThread},
    {"open", ReadsString | MayCreate, OwnLib::Reads},
    {"opendir", 0, OwnLib::Owner, Ban::None, "closedir"},
    {"pause", AnyThread},
    {"pclose", 0, OwnLib::Frees},
    {"perror", ReadsString, OwnLib::Reads, Ban::None, "", {or_null(text(0))}},
    {"pidfd_open", AnyThread},
    {"pipe", 0, OwnLib::Reads, Ban::None, "", {fixed(0, 8)}},
    {"poll", 0, OwnLib::Reads, Ban::Unsized},
    {"popen", 0, OwnLib::Owner, Ban::None, "pclose"},
    {"posix2time", AnyThread}, {"posix_fadvise", AnyThread}, {"posix_fallocate", AnyThread}, {"posix_openpt", AnyThread},
    {"pow", AnyThread}, {"powf", AnyThread}, {"powl", AnyThread},
    {"pread", 0, OwnLib::Reads, Ban::None, "", {bytes(1, 2)}, {}, 2},
    {"printf", TakesStrings | ReadsString | Prints | CompilerKnows, OwnLib::Reads},
    {"pthread_getconcurrency", AnyThread}, {"pthread_is_threaded_np", AnyThread},
    {"pthread_jit_write_protect_supported_np", AnyThread}, {"pthread_main_np", AnyThread},
    {"pthread_mutex_lock", 0, OwnLib::Reads, Ban::None, "", {one(0)}},
    {"pthread_mutex_trylock", 0, OwnLib::Reads, Ban::None, "", {one(0)}},
    {"pthread_mutex_unlock", 0, OwnLib::Reads, Ban::None, "", {one(0)}},
    {"pthread_set_qos_class_self_np", AnyThread}, {"pthread_setconcurrency", AnyThread}, {"pthread_setugid_np", AnyThread},
    {"pthread_testcancel", AnyThread}, {"pthread_yield_np", AnyThread},
    {"ptsname", 0, OwnLib::None, Ban::SharedResult},
    {"ptsname_r", 0, OwnLib::Reads, Ban::None, "", {bytes(1, 2)}},
    {"putc", WritesArguments, OwnLib::Reads},
    {"putc_unlocked", 0, OwnLib::None, Ban::Unlocked},
    {"putchar", AnyThread},
    {"putchar_unlocked", 0, OwnLib::None, Ban::Unlocked},
    {"putenv", KeepsString, OwnLib::None, Ban::Environment},
    {"puts", TakesStrings | ReadsString, OwnLib::Reads},
    {"putwc_unlocked", 0, OwnLib::None, Ban::Unlocked},
    {"putwchar", AnyThread},
    {"putwchar_unlocked", 0, OwnLib::None, Ban::Unlocked},
    {"pwrite", 0, OwnLib::Reads, Ban::None, "", {bytes(1, 2)}},
    {"qos_class_main", AnyThread}, {"qos_class_self", AnyThread},
    {"qsort", 0, OwnLib::Callback, Ban::None, "", {bytes(0, 1, 2)}},
    {"quick_exit", Ends | AnyThread},
    {"raise", AnyThread},
    {"rand", 0, OwnLib::None, Ban::Generator},
    {"random", 0, OwnLib::None, Ban::Generator},
    {"read", 0, OwnLib::Reads, Ban::None, "", {bytes(1, 2)}, {}, 2},
    {"readahead", AnyThread},
    {"readdir", 0, OwnLib::UntilNextCall, Ban::None, "", {one(0)}},
    {"realloc", MayBeNull | CompilerKnows, OwnLib::Reallocs, Ban::None, "free", {or_null(one(0))}, {1}},
    {"realpath", ReturnsString, OwnLib::Owner, Ban::WholePath, "free", {or_null(one(1))}},
    {"reboot", AnyThread},
    {"recv", 0, OwnLib::Reads, Ban::None, "", {bytes(1, 2)}, {}, 2},
    {"recvfrom", 0, OwnLib::Reads, Ban::Address, "", {bytes(1, 2), or_null(one(4)), or_null(one(5))}, {}, 2},
    {"remainder", AnyThread}, {"remainderf", AnyThread}, {"remainderl", AnyThread},
    {"remove", WritesNothing | TakesStrings | ReadsString, OwnLib::Reads},
    {"rename", WritesNothing | TakesStrings | ReadsString, OwnLib::Reads},
    {"res_init", 0, OwnLib::None, Ban::SharedList},
    {"rewind", 0, OwnLib::Reads},
    {"rindex", CompilerKnows},
    {"rint", AnyThread}, {"rintf", AnyThread}, {"rintl", AnyThread},
    {"rmdir", ReadsString, OwnLib::Reads},
    {"round", AnyThread}, {"roundf", AnyThread}, {"roundl", AnyThread},
    {"sbrk", 0, OwnLib::None, Ban::Break},
    {"scalb", AnyThread}, {"scalbln", AnyThread}, {"scalblnf", AnyThread}, {"scalblnl", AnyThread}, {"scalbn", AnyThread},
    {"scalbnf", AnyThread}, {"scalbnl", AnyThread},
    {"scanf", CompilerKnows | Scans, OwnLib::Reads},
    {"sched_get_priority_max", AnyThread}, {"sched_get_priority_min", AnyThread}, {"sched_yield", AnyThread},
    {"select", 0, OwnLib::Reads, Ban::Unsized},
    {"semget", AnyThread},
    {"send", 0, OwnLib::Reads, Ban::None, "", {bytes(1, 2)}},
    {"sendto", 0, OwnLib::Reads, Ban::None, "", {bytes(1, 2), or_null(bytes(4, 5))}},
    {"setbuf", KeepsString, OwnLib::None, Ban::KeepsBuffer},
    {"setbuffer", 0, OwnLib::None, Ban::KeepsBuffer},
    {"setegid", AnyThread},
    {"setenv", KeepsString, OwnLib::Reads, Ban::Environment},
    {"seteuid", AnyThread},
    {"setfsent", 0, OwnLib::None, Ban::SharedList},
    {"setgid", AnyThread},
    {"setgrent", 0, OwnLib::None, Ban::SharedList},
    {"sethostent", 0, OwnLib::None, Ban::SharedList},
    {"sethostid", AnyThread}, {"setiopolicy_np", AnyThread},
    {"setjmp", CompilerKnows, OwnLib::None, Ban::Jumps},
    {"setlocale", MayBeNull | ReturnsString | SharedText, OwnLib::UntilNextCall, Ban::Setting, "", {or_null(text(1))}},
    {"setlogmask", 0, OwnLib::None, Ban::Setting},
    {"setnetent", 0, OwnLib::None, Ban::SharedList},
    {"setnetgrent", 0, OwnLib::None, Ban::SharedList},
    {"setpgid", AnyThread}, {"setpgrp", AnyThread}, {"setpriority", AnyThread},
    {"setprotoent", 0, OwnLib::None, Ban::SharedList},
    {"setpwent", 0, OwnLib::None, Ban::SharedList},
    {"setregid", AnyThread}, {"setresgid", AnyThread}, {"setresuid", AnyThread}, {"setreuid", AnyThread},
    {"setrgid", AnyThread}, {"setruid", AnyThread},
    {"setservent", 0, OwnLib::None, Ban::SharedList},
    {"setsid", AnyThread},
    {"setsockopt", 0, OwnLib::Reads, Ban::Unsized},
    {"setttyent", 0, OwnLib::None, Ban::SharedList},
    {"setuid", AnyThread},
    {"setusershell", 0, OwnLib::None, Ban::SharedList},
    {"setutxent", 0, OwnLib::None, Ban::SharedList},
    {"setvbuf", KeepsString, OwnLib::None, Ban::KeepsBuffer},
    {"shmget", AnyThread}, {"shutdown", AnyThread},
    {"sigaddset", 0, OwnLib::Reads, Ban::None, "", {one(0)}},
    {"sigblock", AnyThread},
    {"sigemptyset", 0, OwnLib::Reads, Ban::None, "", {one(0)}},
    {"sigfillset", 0, OwnLib::Reads, Ban::None, "", {one(0)}},
    {"sighold", AnyThread}, {"sigignore", AnyThread}, {"siginterrupt", AnyThread},
    {"signal", 0, OwnLib::Callback, Ban::None, "", {or_null(one(1))}},
    {"sigpause", AnyThread}, {"sigrelse", AnyThread}, {"sigsetmask", AnyThread}, {"sin", AnyThread}, {"sinf", AnyThread},
    {"sinh", AnyThread}, {"sinhf", AnyThread}, {"sinhl", AnyThread}, {"sinl", AnyThread}, {"sleep", AnyThread},
    {"snprintf", WritesArguments | Terminates | ReadsString | Prints | CompilerKnows, OwnLib::Reads, Ban::None, "", {or_null(bytes(0, 1))}},
    {"sockatmark", AnyThread}, {"socket", AnyThread},
    {"sprintf", ReadsString | Prints | CompilerKnows, OwnLib::Reads, Ban::AnyLength},
    {"sqrt", AnyThread}, {"sqrtf", AnyThread}, {"sqrtl", AnyThread},
    {"srand", 0, OwnLib::None, Ban::Generator},
    {"srand48", 0, OwnLib::None, Ban::Generator},
    {"sranddev", 0, OwnLib::None, Ban::Generator},
    {"srandom", 0, OwnLib::None, Ban::Generator},
    {"srandomdev", 0, OwnLib::None, Ban::Generator},
    {"sscanf", ReadsString | Prints | CompilerKnows | Scans, OwnLib::Reads},
    {"stat", ReadsString, OwnLib::Reads, Ban::None, "", {one(1)}},
    {"stpcpy", CompilerKnows, OwnLib::None, Ban::AnyLength},
    {"stpncpy", CompilerKnows, OwnLib::None, Ban::NoEnd},
    {"strcasecmp", TakesStrings | ReadsString | CompilerKnows, OwnLib::Reads},
    {"strcat", ReadsString | OtherResult | CompilerKnows | HeaderDeclares, OwnLib::InsideFirst, Ban::AnyLength},
    {"strchr", MayBeNull | WritesNothing | TakesStrings | ReadsString | ReturnsInside | CompilerKnows | HeaderDeclares | ReadsOnly, OwnLib::InsideFirst},
    {"strcmp", WritesNothing | TakesStrings | ReadsString | CompilerKnows | HeaderDeclares | ReadsOnly, OwnLib::Reads},
    {"strcoll", ReadsString, OwnLib::Reads},
    {"strcpy", ReadsString | OtherResult | CompilerKnows | HeaderDeclares, OwnLib::InsideFirst, Ban::AnyLength},
    {"strcspn", TakesStrings | ReadsString | CompilerKnows | ReadsOnly, OwnLib::Reads},
    {"strdup", ReadsString | OtherResult | ReturnsString | CompilerKnows, OwnLib::Owner, Ban::None, "free"},
    {"strerror", ReturnsString | CompilerKnows, OwnLib::UntilNextCall, Ban::ErrorText},
    {"strftime", 0, OwnLib::Reads, Ban::None, "", {bytes(0, 1), one(3)}},
    {"strlcat", ReadsString | CompilerKnows | HeaderDeclares, OwnLib::Reads, Ban::None, "", {bytes(0, 2)}},
    {"strlcpy", ReadsString | CompilerKnows | HeaderDeclares, OwnLib::Reads, Ban::None, "", {bytes(0, 2)}},
    {"strlen", WritesNothing | ReturnsLength | TakesStrings | ReadsString | CompilerKnows | HeaderDeclares | ReadsOnly, OwnLib::Reads},
    {"strncasecmp", WantsEnd | TakesStrings | ReadsString | CompilerKnows, OwnLib::Reads},
    {"strncat", CompilerKnows | HeaderDeclares, OwnLib::InsideFirst, Ban::NoEnd},
    {"strncmp", WritesNothing | WantsEnd | TakesStrings | ReadsString | CompilerKnows | HeaderDeclares | ReadsOnly, OwnLib::Reads},
    {"strncpy", CompilerKnows | HeaderDeclares, OwnLib::InsideFirst, Ban::NoEnd},
    {"strndup", ReadsString | OtherResult | ReturnsString | CompilerKnows, OwnLib::Owner, Ban::None, "free"},
    {"strnlen", WritesNothing | StopsAtEnd | TakesStrings | ReadsString, OwnLib::Reads, Ban::None, "", {bytes(0, 1)}, {}, 1},
    {"strpbrk", MayBeNull | TakesStrings | ReadsString | ReturnsInside | CompilerKnows | ReadsOnly, OwnLib::InsideFirst},
    {"strrchr", MayBeNull | WritesNothing | TakesStrings | ReadsString | ReturnsInside | CompilerKnows | HeaderDeclares | ReadsOnly, OwnLib::InsideFirst},
    {"strsep", KeepsString, OwnLib::None, Ban::Remembers},
    {"strsignal", ReturnsString},
    {"strspn", TakesStrings | ReadsString | CompilerKnows | ReadsOnly, OwnLib::Reads},
    {"strstr", MayBeNull | WritesNothing | TakesStrings | ReadsString | ReturnsInside | CompilerKnows | HeaderDeclares | ReadsOnly, OwnLib::InsideFirst},
    {"strtod", WritesArguments | TakesStrings | ReadsString | CompilerKnows, OwnLib::EndOut, Ban::None, "", {or_null(one(1))}},
    {"strtof", WritesArguments | TakesStrings | ReadsString | CompilerKnows, OwnLib::EndOut, Ban::None, "", {or_null(one(1))}},
    {"strtok", MayBeNull | KeepsString | CompilerKnows, OwnLib::None, Ban::Remembers},
    {"strtok_r", KeepsString, OwnLib::None, Ban::Remembers},
    {"strtol", WritesArguments | TakesStrings | ReadsString | CompilerKnows, OwnLib::EndOut, Ban::None, "", {or_null(one(1))}},
    {"strtold", ReadsString | CompilerKnows, OwnLib::EndOut, Ban::None, "", {or_null(one(1))}},
    {"strtoll", WritesArguments | TakesStrings | ReadsString | CompilerKnows, OwnLib::EndOut, Ban::None, "", {or_null(one(1))}},
    {"strtoul", WritesArguments | TakesStrings | ReadsString | CompilerKnows, OwnLib::EndOut, Ban::None, "", {or_null(one(1))}},
    {"strtoull", WritesArguments | TakesStrings | ReadsString | CompilerKnows, OwnLib::EndOut, Ban::None, "", {or_null(one(1))}},
    {"strxfrm", CompilerKnows, OwnLib::None, Ban::Transform},
    {"swab", 0, OwnLib::None, Ban::Uncounted},
    {"sync", AnyThread}, {"sync_file_range", AnyThread}, {"syncfs", AnyThread}, {"sysconf", AnyThread},
    {"system", ReadsString, OwnLib::Reads, Ban::None, "", {or_null(text(0))}},
    {"tan", AnyThread}, {"tanf", AnyThread}, {"tanh", AnyThread}, {"tanhf", AnyThread}, {"tanhl", AnyThread},
    {"tanl", AnyThread}, {"tcdrain", AnyThread}, {"tcflow", AnyThread}, {"tcflush", AnyThread}, {"tcgetpgrp", AnyThread},
    {"tcgetsid", AnyThread}, {"tcsendbreak", AnyThread}, {"tcsetpgrp", AnyThread},
    {"tempnam", 0, OwnLib::None, Ban::TempName},
    {"tgamma", AnyThread}, {"tgammaf", AnyThread}, {"tgammal", AnyThread}, {"tgkill", AnyThread},
    {"time", 0, OwnLib::Reads, Ban::None, "", {or_null(one(0))}},
    {"time2posix", AnyThread},
    {"timegm", 0, OwnLib::Reads, Ban::None, "", {one(0)}},
    {"timerfd_create", AnyThread},
    {"tmpfile", MayBeNull, OwnLib::Owner, Ban::None, "fclose"},
    {"tmpnam", MayBeNull, OwnLib::None, Ban::TempName},
    {"toascii", AnyThread},
    {"tolower", WritesNothing | TakesCharacter | CompilerKnows | AnyThread | NotYours},
    {"toupper", WritesNothing | TakesCharacter | CompilerKnows | AnyThread | NotYours},
    {"towlower", AnyThread}, {"towupper", AnyThread}, {"trunc", AnyThread}, {"truncf", AnyThread}, {"truncl", AnyThread},
    {"ttyname", 0, OwnLib::None, Ban::SharedResult},
    {"ttyname_r", 0, OwnLib::Reads, Ban::None, "", {bytes(1, 2)}},
    {"ttyslot", 0, OwnLib::None, Ban::SharedList},
    {"tzset", AnyThread}, {"tzsetwall", AnyThread}, {"ualarm", AnyThread}, {"umask", AnyThread},
    {"ungetc", 0, OwnLib::Reads},
    {"unlink", ReadsString, OwnLib::Reads},
    {"unlockpt", AnyThread},
    {"unsetenv", 0, OwnLib::Reads, Ban::Environment},
    {"usleep", AnyThread},
    {"valloc", 0, OwnLib::None, Ban::NotZeroed},
    {"vfork", CompilerKnows, OwnLib::None, Ban::Vfork},
    {"vfprintf", ReadsString | CompilerKnows, OwnLib::None, Ban::None, "", {one(2)}},
    {"vfscanf", CompilerKnows | Scans, OwnLib::None, Ban::None, "", {one(2)}},
    {"vprintf", ReadsString | CompilerKnows, OwnLib::None, Ban::None, "", {one(1)}},
    {"vscanf", CompilerKnows | Scans, OwnLib::None, Ban::None, "", {one(1)}},
    {"vsnprintf", ReadsString | CompilerKnows, OwnLib::None, Ban::None, "", {or_null(bytes(0, 1)), one(3)}},
    {"vsprintf", CompilerKnows, OwnLib::None, Ban::AnyLength},
    {"vsscanf", CompilerKnows | Scans, OwnLib::None, Ban::None, "", {one(2)}},
    {"waitpid", 0, OwnLib::Reads, Ban::None, "", {or_null(one(1))}},
    {"wcscmp", CompilerKnows, OwnLib::None, Ban::None, "", {text(0), text(1)}},
    {"wcslen", CompilerKnows, OwnLib::None, Ban::None, "", {text(0)}},
    {"wcsncmp", CompilerKnows, OwnLib::None, Ban::None, "", {text(0), text(1)}},
    {"wcstombs", 0, OwnLib::Reads, Ban::None, "", {or_null(bytes(0, 2)), text(1)}},
    {"wctob", AnyThread},
    {"wctomb", 0, OwnLib::Reads, Ban::Conversion},
    {"wcwidth", AnyThread},
    {"wmemchr", CompilerKnows, OwnLib::None, Ban::None, "", {elements(0, 2)}},
    {"wmemcmp", CompilerKnows, OwnLib::Reads, Ban::None, "", {elements(0, 2), elements(1, 2)}},
    {"wmemcpy", CompilerKnows | KeptApart, OwnLib::InsideFirst, Ban::None, "", {elements(0, 2), elements(1, 2)}},
    {"wmemmove", CompilerKnows, OwnLib::InsideFirst, Ban::None, "", {elements(0, 2), elements(1, 2)}},
    {"wmemset", 0, OwnLib::InsideFirst, Ban::None, "", {elements(0, 2)}},
    {"write", 0, OwnLib::Reads, Ban::None, "", {bytes(1, 2)}},
    {"xdr_void", AnyThread}, {"y0", AnyThread}, {"y1", AnyThread}, {"yn", AnyThread},
};

constexpr const Fn* find(StringView n) {
    usize lo = 0, hi = std::size(functions);
    while (lo < hi) {
        const usize mid = (lo + hi) / 2;
        if (functions[mid].name < n) lo = mid + 1;
        else hi = mid;
    }
    return lo < std::size(functions) && functions[lo].name == n ? &functions[lo] : nullptr;
}
constexpr const Memory* memory(const Fn* f, usize i) {
    for (const Memory& m : f->memory)
        if (m.ptr >= 0 && usize(m.ptr) == i) return &m;
    return nullptr;
}
constexpr bool has(StringView n, u32 facts) {
    const Fn* f = find(n);
    return f && (f->facts & facts);
}
// Does it return memory nothing points to yet? 'realloc' may return what it was given.
constexpr bool new_memory(StringView n) {
    const Fn* f = find(n);
    return f && f->made.size >= 0 && f->own != OwnLib::Reallocs;
}

// The struct behind 'FILE', by the names C libraries give it. It holds no text of the program.
constexpr bool file(StringView tag) { return tag == "FILE" || tag == "_IO_FILE" || tag == "__sFILE" || tag == "__ftl_FILE"; }

// What FTLC itself turns the source into: its runtime's names, which no program can use.
// The C library's variables, whoever declares them. Those a thread has to itself or nobody changes are not here.
constexpr StringView variables[] = {"daylight", "environ", "h_errno", "optarg", "opterr", "optind", "optopt", "signgam", "timezone", "tzname"};

namespace Runtime {
constexpr StringView alloc = "__ftl_alloc";                                                 // the memory of a variable-length array
constexpr StringView sink_open = "__ftl_sink_open", sink_close = "__ftl_sink_close";        // around what one printf writes
constexpr StringView scan = "__ftl_scanf";                                                 // a scanf whose format says more than simple numbers
constexpr bool puts(StringView n) { return n.starts_with("__ftl_put_"); }                   // one argument of a printf
constexpr bool prints(StringView n) { return puts(n) || n.starts_with("__ftl_sink_"); }     // writes only to the buffer sink_open is given
// What a printf runs before its last argument is read: opening the output, and writing one argument.
constexpr bool before_last(StringView n) { return puts(n) || n == "__ftl_out_begin" || n == "__ftl_fprint_open" || n.starts_with(sink_open); }
// One of the calls a 'printf' becomes, which all have its place in the source.
constexpr bool printf_part(StringView n) { return prints(n) || n == "__ftl_out_begin" || n.starts_with("__ftl_fprint_"); }
constexpr bool wide(StringView n) { return n.starts_with("__ftl_u128_"); }                  // arithmetic on 128-bit integers
constexpr bool wide_type(StringView n) { return n == "__ftl_u128" || n == "__ftl_i128"; }
constexpr bool wide_compares(StringView n) { return wide(n) && n.ends_with("cmp"); }
constexpr bool wide_unsigned(StringView n) { return n.ends_with("ucmp"); }
constexpr StringView wide_from = "__ftl_u128_from";
}

consteval bool sorted() {
    for (usize i = 1; i < std::size(functions); ++i)
        if (!(functions[i - 1].name < functions[i].name)) return false;
    return true;
}
static_assert(sorted(), "'find' needs the rows in order, each name once");

}
}
