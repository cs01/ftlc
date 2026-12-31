// An attribute or a pragma with no rule could change what the checked code does, so only known ones are accepted.
__attribute__((noinline)) int ok_noinline(int x) { return x; }
__attribute__((pure, warn_unused_result)) int ok_two(int x) { return x; }
typedef int __attribute__((may_alias)) aliased; // refused
__attribute__((returns_twice)) int twice(void); // refused
__attribute__((sentinel)) void ends_in_null(int n, ...); // refused
__attribute__((made_up_by_nobody)) int unknown(int x) { return x; } // refused
struct __attribute__((randomize_layout)) shuffled { int a, b; }; // refused
_Noreturn void stop(void);
_Noreturn void comes_back(int x) { if (x) return; stop(); } // refused
_Noreturn void never(int x) { if (x) stop(); stop(); }
#pragma once_upon_a_time // refused
#pragma scalar_storage_order big-endian // refused
#pragma GCC optimize ("O3") // refused
_Pragma("weak ok_two") // refused
#pragma GCC diagnostic push
#pragma GCC diagnostic pop
#pragma STDC FP_CONTRACT ON
__attribute__((optimize("O2"))) int faster(int x) { return x; } // nothing here reads it, and nor does Clang
