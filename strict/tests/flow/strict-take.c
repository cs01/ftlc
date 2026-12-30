// Under --strict '_Take' is one step, whatever its macro expands to, and an annotated cast is never looked through.
struct S { int *_Owned _Nullable p; };
void sink(int *_Owned _Nullable p);

void take_variable(int *_Owned _Nullable p) { sink(_Take(p)); }
void take_member(struct S *s) { sink(_Take(s->p)); }
int annotated_cast(int *_Nullable p) { if ((int *_Nonnull)p) return 1; return 0; }
int statement_attribute(int *_Nullable p) { __unsafe { *p = 1; } return 0; }
