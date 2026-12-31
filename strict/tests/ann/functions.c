typedef __SIZE_TYPE__ size_t;
struct s { int x; };
int sum(const int *__counted_by(n) v, size_t n);
int unnamed(const char *__null_terminated, int *_Nullable, int *_Nonnull *_Nullable);
int after(const int *v __counted_by(n), size_t n, char *q _Noescape);
int arrays(int v[] __counted_by(n), int n, int *_Nullable w[4]);
void *__sized_by_or_null(size) alloc(size_t size);
int *__counted_by_or_null(n) maybe_ints(size_t n);
void *__sized_by_or_null(count * size) calloc2(size_t count, size_t size);
char *_Nullable _In_pool _Zeroed grab(struct s *pool, size_t n) __attribute__((malloc));
const char *last_error(void) _Until_next_call;
__bounds_proven int get(const int *__counted_by(n) p, int n, int i) _Pre(0 <= i && i < n);
int get2(const int *p, int n, int i) _Pre(0 <= i) _Pre(i < n) { return i; }
// The definition says the same of its own parameters, and keeps the prototype's other annotations.
int get(const int *__counted_by(len) q, int len, int at) { return at < len ? 1 : 0; }
static __bounds_unproven int slow(void) { return 0; }
void end(char *__ended_by(e) b, char *e);
void take(struct s *_Owned _Send p);
void take_by(struct s *_Owned_by(take) p);
void empty(struct s *_Owned _Nullable *_Empties p);
void reset(struct s *_Resets_pool pool);
struct s *_Nullable _In_pool_of(pool) child(struct s *pool, struct s *_In_pool_of(pool) parent);
void callback(int (*_Nonnull cmp)(const void *_Nonnull, const void *_Nullable b), void visit(int *_Nullable));
int *_Nullable (*_Nonnull pick(int *_Nullable a))(int *__single b) { (void)a; return pick(0); }
void qsort2(void *__sized_by(n *size) base, size_t n, size_t size, int (*_Nonnull)(const void *_Nonnull, const void *));
struct _Capability("mutex") mutex { int state; } lock;
void lock_it(struct mutex *m) _Acquires(m);
void unlock_it(struct mutex *m) _Releases(m);
void bump(void) _Requires(&lock);
void variadic(const char *__null_terminated fmt, ...);
int nested(void) { int inside(int *_Nullable p); return inside(0); }
void after_attribute(int *p __attribute__((unused)) _Noescape, int *__restrict _Nullable q, int *const _Nonnull r);
