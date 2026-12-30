// The length of a string, and counts in a braced list.
#include <string.h>
struct _View s2 { const char *__counted_by(len) p; size_t len; };

struct s2 f0(const char *__null_terminated a) { size_t n = strlen(a); struct s2 s = {__null_terminated_to_indexable(a), n}; return s; }
struct s2 f1(const char *__null_terminated a) { struct s2 s = {__null_terminated_to_indexable(a), strlen(a)}; return s; } // refused
char f2(const char *__null_terminated a) { size_t n = strlen(a); const char *__indexable b = __null_terminated_to_indexable(a); return n > 2 ? b[2] : 0; }
char f3(const char *__null_terminated a) { const char *__counted_by(3) b = "abc"; return b[2]; }
char f4(const char *__null_terminated a) { size_t n = strlen(a); return n > 2 ? __null_terminated_to_indexable(a)[1] : 0; }
