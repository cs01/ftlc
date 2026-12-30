typedef char *__null_terminated string;
typedef string _Nullable maybe;
typedef int *_Nullable row[4];
typedef void fn_t(int *_Nullable p, int *__counted_by(n) q, int n);
typedef fn_t *_Nonnull handler;
typedef void (*cb_t)(const char *s _Noescape, char *w);
typedef struct opaque *handle;
extern string g;
extern maybe h, *hs;
row r;
void take(string s, maybe m, row decayed, fn_t f, handler *_Nullable hp);
handle _Owned open_it(void);
void use(handle __single h, const handle _Nullable k);
string _Nullable both(cb_t cb);
int shadow(char *_Nonnull q) {
  typedef int *_Nonnull string; // hides the outer one
  string s = &(int){0};
  { typedef int *string; string t = 0; (void)t; }
  return s == 0 && q;
}
extern string again;
