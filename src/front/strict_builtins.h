// MIT License, see LICENSE
// --strict: the compiler builtins a program may call, by what comes after
// '__builtin_'. Everything else is refused: what takes a pointer without its
// bounds, what only GCC has, and what nobody has looked at.

#pragma once

namespace Ftl::Builtin {

enum class Kind : u8 {
    Refused,
    Value, // works out a value; to Safe C a call like any other
    First, // the same, and the value is its first argument
    Syntax, // no call: nothing is evaluated, or only an operand
};

// Sorted by name.
constexpr StringView values[] = {
    "COLUMN", "FILE", "FILE_NAME", "FUNCTION", "LINE", "abort", "abs", "acos", "acosf", "acosf16", "acosh", "acoshf", "acoshl", "acosl",
    "add_overflow", "addc", "addcb", "addcl", "addcll", "addcs", "addressof", "alloca", "alloca_uninitialized", "alloca_with_align_uninitialized",
    "allow_runtime_check", "allow_sanitize_check", "asin", "asinf", "asinf16", "asinh", "asinhf", "asinhl", "asinl", "assume",
    "assume_dereferenceable", "assume_separate_storage", "atan", "atan2", "atan2f", "atan2f16", "atan2l", "atanf", "atanf16", "atanh", "atanhf",
    "atanhl", "atanl", "bit_cast", "bitreverse16", "bitreverse32", "bitreverse64", "bitreverse8", "bitreverseg", "bswap16", "bswap32", "bswap64",
    "bswapg", "cabs", "cabsf", "cabsl", "cacos", "cacosf", "cacosh", "cacoshf", "cacoshl", "cacosl", "canonicalize", "canonicalizef",
    "canonicalizef16", "canonicalizel", "carg", "cargf", "cargl", "casin", "casinf", "casinh", "casinhf", "casinhl", "casinl", "catan", "catanf",
    "catanh", "catanhf", "catanhl", "catanl", "cbrt", "cbrtf", "cbrtl", "ccos", "ccosf", "ccosh", "ccoshf", "ccoshl", "ccosl", "ceil", "ceilf",
    "ceilf16", "ceill", "cexp", "cexpf", "cexpl", "cimag", "cimagf", "cimagl", "classify_type", "clog", "clogf", "clogl", "clrsb", "clrsbl",
    "clrsbll", "clz", "clzg", "clzl", "clzll", "clzs", "common_type", "complex", "conj", "conjf", "conjl", "constant_p", "copysign", "copysignf",
    "copysignf16", "copysignl", "cos", "cosf", "cosf16", "cosh", "coshf", "coshf16", "coshl", "cosl", "cpow", "cpowf", "cpowl", "cproj", "cprojf",
    "cprojl", "cpu_supports", "creal", "crealf", "creall", "csin", "csinf", "csinh", "csinhf", "csinhl", "csinl", "csqrt", "csqrtf", "csqrtl", "ctan",
    "ctanf", "ctanh", "ctanhf", "ctanhl", "ctanl", "ctz", "ctzg", "ctzl", "ctzll", "ctzs", "debugtrap", "dynamic_object_size", "elementwise_abs",
    "elementwise_acos", "elementwise_add_sat", "elementwise_asin", "elementwise_atan", "elementwise_atan2", "elementwise_bitreverse",
    "elementwise_canonicalize", "elementwise_ceil", "elementwise_clmul", "elementwise_clzg", "elementwise_copysign", "elementwise_cos",
    "elementwise_cosh", "elementwise_ctzg", "elementwise_exp", "elementwise_exp10", "elementwise_exp2", "elementwise_floor", "elementwise_fma",
    "elementwise_fmod", "elementwise_fshl", "elementwise_fshr", "elementwise_ldexp", "elementwise_log", "elementwise_log10", "elementwise_log2",
    "elementwise_max", "elementwise_maximum", "elementwise_maximumnum", "elementwise_maxnum", "elementwise_min", "elementwise_minimum",
    "elementwise_minimumnum", "elementwise_minnum", "elementwise_nearbyint", "elementwise_pdep", "elementwise_pext", "elementwise_popcount",
    "elementwise_pow", "elementwise_rint", "elementwise_round", "elementwise_roundeven", "elementwise_sin", "elementwise_sinh", "elementwise_sqrt",
    "elementwise_sub_sat", "elementwise_tan", "elementwise_tanh", "elementwise_trunc", "erf", "erfc", "erfcf", "erfcl", "erff", "erfl", "exp",
    "exp10", "exp10f", "exp10f16", "exp10l", "exp2", "exp2f", "exp2f16", "exp2l", "expf", "expf16", "expl", "expm1", "expm1f", "expm1l", "fabs",
    "fabsf", "fabsf16", "fabsl", "fdim", "fdimf", "fdiml", "ffs", "ffsl", "ffsll", "floor", "floorf", "floorf16", "floorl", "flt_rounds", "fma",
    "fmaf", "fmaf16", "fmal", "fmax", "fmaxf", "fmaxf16", "fmaximum_num", "fmaximum_numf", "fmaximum_numf16", "fmaximum_numl", "fmaxl", "fmin",
    "fminf", "fminf16", "fminimum_num", "fminimum_numf", "fminimum_numf16", "fminimum_numl", "fminl", "fmod", "fmodf", "fmodf16", "fmodl",
    "fpclassify", "huge_val", "huge_valf", "huge_valf16", "huge_vall", "hypot", "hypotf", "hypotl", "ilogb", "ilogbf", "ilogbl", "inf", "inff",
    "inff16", "infl", "is_constant_evaluated", "is_cpp_trivially_relocatable", "is_implicit_lifetime", "is_virtual_base_of", "is_within_lifetime",
    "iseqsig", "isfinite", "isfpclass", "isgreater", "isgreaterequal", "isinf", "isinf_sign", "isless", "islessequal", "islessgreater", "isnan",
    "isnormal", "issignaling", "issubnormal", "isunordered", "iszero", "labs", "ldexp", "ldexpf", "ldexpf16", "ldexpl", "lgamma", "lgammaf",
    "lgammal", "llabs", "llrint", "llrintf", "llrintl", "llround", "llroundf", "llroundl", "log", "log10", "log10f", "log10f16", "log10l", "log1p",
    "log1pf", "log1pl", "log2", "log2f", "log2f16", "log2l", "logb", "logbf", "logbl", "logf", "logf16", "logl", "lrint", "lrintf", "lrintl",
    "lround", "lroundf", "lroundl", "lt_synthesizes_from_spaceship", "matrix_transpose", "memcpy", "memmove", "memset", "mul_overflow", "nan", "nanf",
    "nanf16", "nanl", "nans", "nansf", "nansf16", "nansl", "nearbyint", "nearbyintf", "nearbyintl", "nextafter", "nextafterf", "nextafterl",
    "nexttoward", "nexttowardf", "nexttowardl", "nondeterministic_value", "object_size", "parity", "parityl", "parityll", "popcount", "popcountg",
    "popcountl", "popcountll", "pow", "powf", "powf16", "powi", "powif", "powil", "powl", "prefetch", "readcyclecounter", "readsteadycounter",
    "reduce_add", "reduce_and", "reduce_assoc_fadd", "reduce_in_order_fadd", "reduce_max", "reduce_maximum", "reduce_min", "reduce_minimum",
    "reduce_mul", "reduce_or", "reduce_xor", "remainder", "remainderf", "remainderl", "rint", "rintf", "rintf16", "rintl", "rotateleft16",
    "rotateleft32", "rotateleft64", "rotateleft8", "rotateright16", "rotateright32", "rotateright64", "rotateright8", "round", "roundeven",
    "roundevenf", "roundevenf16", "roundevenl", "roundf", "roundf16", "roundl", "sadd_overflow", "saddl_overflow", "saddll_overflow", "scalbln",
    "scalblnf", "scalblnl", "scalbn", "scalbnf", "scalbnl", "set_flt_rounds", "shufflevector", "signbit", "signbitf", "signbitl", "sin", "sinf",
    "sinf16", "sinh", "sinhf", "sinhf16", "sinhl", "sinl", "smul_overflow", "smull_overflow", "smulll_overflow", "source_location", "sqrt", "sqrtf",
    "sqrtf16", "sqrtl", "ssub_overflow", "ssubl_overflow", "ssubll_overflow", "stack_address", "stdc_bit_ceil", "stdc_bit_floor", "stdc_bit_width",
    "stdc_count_ones", "stdc_count_zeros", "stdc_first_leading_one", "stdc_first_leading_zero", "stdc_first_trailing_one", "stdc_first_trailing_zero",
    "stdc_has_single_bit", "stdc_leading_ones", "stdc_leading_zeros", "stdc_memreverse8", "stdc_rotate_left", "stdc_rotate_right",
    "stdc_trailing_ones", "stdc_trailing_zeros", "sub_overflow", "subc", "subcb", "subcl", "subcll", "subcs", "tan", "tanf", "tanf16", "tanh",
    "tanhf", "tanhf16", "tanhl", "tanl", "tgamma", "tgammaf", "tgammal", "thread_pointer", "trap", "trivially_relocate", "trunc", "truncf",
    "truncf16", "truncl", "type_order", "uadd_overflow", "uaddl_overflow", "uaddll_overflow", "umul_overflow", "umull_overflow", "umulll_overflow",
    "unpredictable", "unreachable", "usub_overflow", "usubl_overflow", "usubll_overflow", "vectorelements", "verbose_trap",
};

constexpr Kind kind(StringView name) {
    if (!name.starts_with("__builtin_")) return Kind::Refused;
    const StringView n = name.substr(10);
    if (n == "expect" || n == "expect_with_probability") return Kind::First;
    if (n == "offsetof" || n == "choose_expr" || n == "types_compatible_p" || n == "convertvector") return Kind::Syntax;
    // What these do with memory has rules of its own.
    if (n == "free" || n == "safec_take" || n.starts_with("va_") || n == "stdarg_start") return Kind::Value;
    return std::ranges::binary_search(values, n) ? Kind::Value : Kind::Refused;
}
// Does e stand for its first argument?
constexpr bool first(StringView name) { return kind(name) == Kind::First; }

static_assert(std::ranges::is_sorted(values));

}
