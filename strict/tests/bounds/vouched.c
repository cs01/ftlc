// What '__unsafe' answers for itself, and what it leaves to the code around it.
#include <stddef.h>
struct s { const struct s *_Unchecked _Nullable c; int *_Nullable _Static n; };
int one(const struct s *p);
int in(int *p);

// A forged pointer is not null because the forge says so; a plain copy in '__unsafe' says nothing.
int forged(struct s *s) { __unsafe { return one(__unsafe_forge_single(const struct s *, s->c)); } }
int copied(struct s *s) { const struct s *q; __unsafe { q = s->c; } return one(q); } // refused
int copied_field(struct s *s) { int *q; __unsafe { q = s->n; } return in(q); } // refused
int after(struct s *_Nullable s) { __unsafe { one(s); } return one(s); } // refused
struct s *returned(struct s *_Nullable s) { __unsafe { return s; } }

// A count behind a pointer is the business of the function that has the body.
int declared(const char *__counted_by(*n) s, int *n);
int checked(const char *__counted_by(*n) s, int *n) { return *n > 0 ? s[0] : 0; } // refused
__unsafe int trusted(const char *__counted_by(*n) s, int *n) { return s[0]; }
