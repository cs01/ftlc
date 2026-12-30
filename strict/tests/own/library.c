// Everyday calls that the compiler rewrites into calls of its own runtime, which
// must read as the library calls they were. Nothing here is refused but the last.
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <errno.h>
#include <stdint.h>
int a1(FILE *f) { int c = getc(f); return isspace(c); }
int a2(FILE *f) { return putc('x', f) + fputc('y', f) + fgetc(f); }
int a3(const char *__null_terminated path) { char t[64]; int n = snprintf(t, sizeof t, "%s.tmp", path); return n; }
int a4(int v) { char t[64]; return snprintf(t, sizeof t, "%d-%x", v, v); }
int a5(double v) { char t[64]; return snprintf(t, sizeof t, "%.3f", v); }
void a6(FILE *f, int v) { fprintf(f, "%d\n", v); fputs("hi", f); fprintf(f, "%s", "x"); fprintf(stderr, "bad %d\n", v); }
int a7(void) { return getchar() + putchar('x'); }
void a8(void) { puts("x"); printf("%s %d %c\n", "a", 3, 'c'); fflush(stdout); }
int a9(FILE *f) { return feof(f) || ferror(f); }
int b1(const char *__null_terminated a, const char *__null_terminated b) { return strcmp(a, b) == 0 || strncmp(a, b, 3) == 0; }
size_t b2(const char *__null_terminated a) { return strlen(a); }
int b3(const char *__null_terminated a) { return strchr(a, 'x') != NULL; }
long b4(const char *__null_terminated a) { return strtol(a, NULL, 10); }
void b5(void) { int a[8]; memset(a, 0, sizeof a); int b[8]; memcpy(b, a, sizeof b); memmove(b, a, sizeof b); (void)memcmp(a, b, sizeof a); }
double b6(double x) { return sqrt(x) + pow(x, 2.0) + fabs(x) + floor(x); }
int b7(void) { return abs(-3) + (int)labs(-4L); }
time_t b8(void) { return time(NULL); }
int b9(void) { if (errno == EINTR) return 1; errno = 0; return 0; }
static int cmp(const void *a, const void *b) { (void)a; (void)b; return 0; }
void c1(void) { int a[4] = {3, 1, 2, 0}; qsort(a, 4, sizeof a[0], cmp); }
int c2(const char *__null_terminated p) { FILE *_Owned _Nullable f = fopen(p, "r"); if (!f) return 1; char l[80]; int n = 0; while (fgets(l, sizeof l, f)) n++; fclose(f); return n; }
int c3(const char *__null_terminated s) { char *_Owned __null_terminated _Nullable d = strdup(s); if (!d) return 1; int r = (int)strlen(d); free(d); return r; }
int c4(FILE *f, int n) { int *_Owned __counted_by_or_null(4) _Nullable p = malloc(16); if (!p) return 0; size_t k = fread(p, 4, 4, f); fwrite(p, 4, k, f); free(p); return n; }
clock_t c5(void) { return clock(); }
int c6(FILE *f) { return fseek(f, 0, SEEK_END) == 0 ? (int)ftell(f) : 0; }
int c7(unsigned char c) { return toupper(c) + isalpha(c) + isdigit(c); }
int c8(const char *__null_terminated s) { int v = 0; return sscanf(s, "%d", &v) == 1 ? v : 0; }
_Noreturn void c9(void) { fprintf(stderr, "x"); exit(1); }
uint32_t d1(uint32_t x) { return (uint32_t)__builtin_popcount(x) + (uint32_t)__builtin_clz(x | 1); }
int d2(void) { const char *__null_terminated _Nullable e = getenv("HOME"); return e != NULL; }
int d3(const char *__null_terminated p) {
    FILE *_Owned _Nullable f = fopen(p, "w");
    if (!f) return 1;
    fprintf(f, "%d\n", 3);
    return 0; // refused
}

// Functions of the program with names the compiler's runtime also has.
struct pool;
struct vertex { int id; struct vertex *_Nullable _In_pool left; };
static void connect(struct pool *p, struct vertex *_In_pool_of(p) from, struct vertex *_In_pool_of(p) l) { from->left = l; }
static void send(int a, int *_Owned _Nullable x) { free(x); }
int named(struct pool *p, struct vertex *_In_pool_of(p) a, struct vertex *_In_pool_of(p) b) {
    connect(p, a, b);
    send(1, malloc(4));
    return 0;
}
int twice_sent(int *_Owned _Nullable q) {
    send(1, q);
    send(2, q); // refused
    return 0;
}
