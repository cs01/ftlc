// Uses go by the declaration above them, so each declaration of a function or global says the same of every pointer.
typedef __SIZE_TYPE__ size_t;
typedef char byte_name;

int added(int *p, int n);
int uses_added(int *p) { return added(p, 9); }
int added(int *__counted_by(n) p, int n) { return n > 8 ? p[8] : 0; } // refused
int dropped(int *__counted_by(n) p, int n);
int dropped(int *p, int n) { return p[0]; } // refused
int other_count(int *__counted_by(n) p, int n, int m);
int other_count(int *__counted_by(m) p, int n, int m) { return 0; } // refused
int other_name(int *__counted_by(n) p, int n);
int other_name(int *__counted_by(count) p, int count) { return 0; }
int bytes(int *__sized_by(n) p, int n);
int bytes(int *__counted_by(n) p, int n) { return 0; } // refused
int inner(int *__counted_by(n) *p, int n);
int inner(int **p, int n); // refused
int spelled(int *__single p, const char *__null_terminated s);
int spelled(int *p, const char *s) { return *p + *s; }
int *__counted_by(4) result(void);
int *result(void); // refused
extern int *__counted_by(4) global;
extern int *global; // refused
extern int *late;
extern int *__counted_by(4) late; // refused

__typeof__(other_name) other_name;
extern __typeof__(spelled) spelled;

// As in Safe C, only a 'const char *' written as such is a string by default.
int renamed(const byte_name *s) { return s[1]; } // refused
int text(const char *s);
int text(const byte_name *s); // refused
struct view { const byte_name *_Static p; };
void set(struct view *v) { static const char two[2] = {1, 2}; v->p = two; }
