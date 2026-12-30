// What a flag says of a pointer holds until something may write the flag: by its name, through its address, or in a call that
// can reach it. Safe C keeps it past a write through the address, so it accepts every refused line here.
void set(int *p);
void touch(void);
struct s { int ok; int n; };
void sets(struct s *p);
_Thread_local int g;

int called(int *_Nullable v) { int c = v != 0; set(&c); if (c) return *v; return 0; } // refused, stricter than Safe C
int field(int *_Nullable v) { struct s s = {0, 0}; s.ok = v != 0; sets(&s); if (s.ok) return *v; return 0; } // refused, stricter than Safe C
int behind(int *_Nullable v, struct s *s) { s->ok = v != 0; sets(s); if (s->ok) return *v; return 0; } // refused, stricter than Safe C
int global(int *_Nullable v) { g = v != 0; touch(); if (g) return *v; return 0; } // refused, stricter than Safe C
int kept(int *_Nullable v) { int c = v != 0; int *p = &c; set(p); if (c) return *v; return 0; } // refused, stricter than Safe C
int through(int *_Nullable v, int *q) { g = v != 0; *q = 1; if (g) return *v; return 0; } // refused, stricter than Safe C
int behind2(int *_Nullable v, struct s *s, int *q) { s->ok = v != 0; *q = 1; if (s->ok) return *v; return 0; } // refused, stricter than Safe C
int chosen(int x, int *_Nullable v) { if (!v) return 0; int *_Nullable __single q = x ? v : 0; set(&x); if (x) return *q; return 0; } // refused, stricter than Safe C
int in_arm(int x, int *_Nullable v) { int *a = &x; if (!v) return 0; int *_Nullable __single q = x ? (set(a), v) : 0; if (x) return *q; return 0; } // refused, stricter than Safe C

int local(int *_Nullable v) { int c = v != 0; touch(); if (c) return *v; return 0; }
int before(int *_Nullable v) { int c = 0; set(&c); c = v != 0; if (c) return *v; return 0; }
int other(int *_Nullable v, int *q) { struct s s = {0, 0}; s.ok = v != 0; *q = 1; if (s.ok) return *v; return 0; }
