// Safe C's annotations, spelled the way this compiler reads them.
// Until a check reads an annotation it expands to nothing.
#ifndef FTLC_STRICT_SAFEC_H
#define FTLC_STRICT_SAFEC_H
#define __SAFE_C__ 1
#define __single
#define __indexable
#define __bidi_indexable
#define __unsafe_indexable
#define __counted_by(N)
#define __counted_by_or_null(N)
#define __sized_by(N)
#define __sized_by_or_null(N)
#define __ended_by(E)
#define __terminated_by(T)
#define __null_terminated
#define __unsafe_forge_single(T, P) ((T)(P))
#define __unsafe_forge_bidi_indexable(T, P, S) ((T)(P))
#define __unsafe_forge_null_terminated(T, P) ((T)(P))
#define __null_terminated_to_indexable(P) (P)
#define __unsafe_null_terminated_to_indexable(P) (P)
#define __unsafe_null_terminated_from_indexable(P, ...) (P)
#define __unsafe
#define _No_bounds_checks
#define __bounds_proven
#define __bounds_unproven
#define _Pre(...)
#define _Noescape
#define _Owned
#define _Owned_by(f)
#define _Static
#define _Empties
#define _Until_next_call
#define _In_pool
#define _In_pool_of(p)
#define _Resets_pool
#define _Zeroed
#define _Send
#define _Unchecked
#define _View
#define _Private
#define _Take(lv) (lv)
#define _Nonnull
#define _Nullable
#define _Null_unspecified
#endif
