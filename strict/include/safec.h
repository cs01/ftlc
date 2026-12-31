// Safe C's annotations, spelled the way this compiler reads them: under
// --strict each is a token the parser keeps for the checkers
// (src/front/strict_ann.h lists them). Without --strict they expand to
// nothing and the code compiles as ordinary C.
// The guard is the one of Safe C's own header, so a project's copy of that header is empty after this one and its
// definitions never count.
#ifndef __SAFEC_H
#define __SAFEC_H
#define __SAFE_C__ 1

// Moves an owned pointer out, leaving null.
#define __safec_take(lv) ({ __typeof__(lv) *__safec_p = &(lv); \
    __typeof__(lv) __safec_t = *__safec_p; *__safec_p = 0; __safec_t; })
#define _Set(ptr, count, new_ptr, new_count) \
  ((void)((ptr) = (new_ptr), (count) = (new_count)))
#define _Slice(T, name, base, start, n) \
  __SIZE_TYPE__ name##_n = (n);         \
  T *__counted_by(name##_n) name = (base) + (start)

#ifdef __FTLC_STRICT__
#define __single __ftl_ann_single
#define __indexable __ftl_ann_indexable
#define __bidi_indexable __ftl_ann_bidi_indexable
#define __unsafe_indexable __ftl_ann_unsafe_indexable
#define __counted_by(N) __ftl_ann_counted_by(N)
#define __counted_by_or_null(N) __ftl_ann_counted_by_or_null(N)
#define __sized_by(N) __ftl_ann_sized_by(N)
#define __sized_by_or_null(N) __ftl_ann_sized_by_or_null(N)
#define __ended_by(E) __ftl_ann_ended_by(E)
#define __terminated_by(T) __ftl_ann_terminated_by(T)
#define __null_terminated __ftl_ann_null_terminated
#define __unsafe_forge_single(T, P) __ftl_ann_forge_single ((T)(P))
#define __unsafe_forge_bidi_indexable(T, P, S) __ftl_ann_forge_bidi(S) ((T)(P))
#define __unsafe_forge_null_terminated(T, P) __ftl_ann_forge_terminated ((T)(P))
#define __null_terminated_to_indexable(P) __ftl_ann_to_indexable (P)
#define __unsafe_null_terminated_to_indexable(P) __ftl_ann_unsafe_to_indexable (P)
#define __unsafe_null_terminated_from_indexable(P, ...) __ftl_ann_unsafe_from_indexable (P)
#define __unsafe __ftl_ann_unsafe
#define _No_bounds_checks __ftl_ann_no_bounds_checks
#define __bounds_proven __ftl_ann_bounds_proven
#define __bounds_unproven __ftl_ann_bounds_unproven
#define _Pre(...) __ftl_ann_pre(__VA_ARGS__)
#define _Noescape __ftl_ann_noescape
#define _Owned __ftl_ann_owned
#define _Owned_by(f) __ftl_ann_owned_by(f)
#define _Static __ftl_ann_static
#define _Empties __ftl_ann_empties
#define _Until_next_call __ftl_ann_until_next_call
#define _In_pool __ftl_ann_in_pool
#define _In_pool_of(p) __ftl_ann_in_pool_of(p)
#define _Resets_pool __ftl_ann_resets_pool
#define _Zeroed __ftl_ann_zeroed
#define _Send __ftl_ann_send
#define _Unchecked __ftl_ann_unchecked
#define _View __ftl_ann_view
#define _Private __ftl_ann_private
#define _Take(lv) __ftl_ann_take (__safec_take(lv))
#define __builtin_safec_take(lv) __ftl_ann_take (__safec_take(lv))
#define _Nonnull __ftl_ann_nonnull
#define _Nullable __ftl_ann_nullable
#define _Null_unspecified __ftl_ann_null_unspecified
#define _Tagged_by(f) __ftl_ann_tagged_by(f)
#define _When(...) __ftl_ann_when(__VA_ARGS__)
#define _Capability(name) __ftl_ann_capability(name)
#define _Guarded_by(m) __ftl_ann_guarded_by(m)
#define _Pt_guarded_by(m) __ftl_ann_pt_guarded_by(m)
#define _Requires(...) __ftl_ann_requires(__VA_ARGS__)
#define _Acquires(...) __ftl_ann_acquires(__VA_ARGS__)
#define _Releases(...) __ftl_ann_releases(__VA_ARGS__)
#else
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
#define _Take(lv) __safec_take(lv)
#define _Nonnull
#define _Nullable
#define _Null_unspecified
#define _Tagged_by(f)
#define _When(...)
#define _Capability(name)
#define _Guarded_by(m)
#define _Pt_guarded_by(m)
#define _Requires(...)
#define _Acquires(...)
#define _Releases(...)
#endif
#endif
