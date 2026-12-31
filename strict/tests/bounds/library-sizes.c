// How much memory a library call reaches comes from its row in strict_libc.h, whichever argument says it.
#define _GNU_SOURCE
#include <netinet/in.h>
#include <poll.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>
int cmp(const void *a, const void *b);
void z1(void) { char b[4]; bzero(b, 8); } // refused
void z2(void) { char b[4]; bzero(b, 4); }
void z3(char *__counted_by(n) b, size_t n) { bzero(b, n); }
void z4(char *__counted_by(n) b, size_t n, size_t m) { bzero(b, m); } // refused
void c1(const char *s) { char b[4]; strlcpy(b, s, 8); } // refused
void c2(const char *s) { char b[4]; strlcpy(b, s, sizeof b); }
void c3(const char *s) { char b[4] = ""; strlcat(b, s, 8); } // refused
void c4(const char *s) { char b[4] = ""; strlcat(b, s, sizeof b); }
void c5(const char *s) { char b[8]; strncpy(b, s, sizeof b); } // refused
void c6(const char *s) { char b[8] = ""; strncat(b, "x", 1); } // refused
void c7(const char *s) { char b[8]; stpncpy(b, s, 8); } // refused
void w1(void) { wchar_t w[4]; wmemset(w, 0, 8); } // refused
void w2(void) { wchar_t w[4]; wmemset(w, 0, 4); }
void w3(void) { wchar_t w[4], v[2] = {0}; wmemcpy(w, v, 4); } // refused
void w4(void) { wchar_t w[4], v[4] = {0}; wmemcpy(w, v, 4); wmemmove(w, w + 1, 3); }
int w5(void) { wchar_t w[4] = {0}, v[2] = {0}; return wmemcmp(w, v, 3); } // refused
size_t w6(void) { char b[4]; return wcstombs(b, L"abcdefgh", 8); } // refused
size_t w7(void) { char b[4]; return wcstombs(b, L"abcdefgh", sizeof b) + wcstombs(NULL, L"abc", 0); }
size_t w8(const char *s) { wchar_t w[4]; return mbstowcs(w, s, 16); } // refused
size_t w9(const char *s) { wchar_t w[4]; return mbstowcs(w, s, 4) + mbstowcs(NULL, s, 0); }
void q1(void) { int a[4] = {3, 1, 2, 0}; qsort(a, 8, sizeof a[0], cmp); } // refused
void q2(void) { int a[4] = {3, 1, 2, 0}; qsort(a, 4, sizeof a[0], cmp); }
void q3(int *__counted_by(n) a, size_t n) { qsort(a, n, sizeof *a, cmp); }
int q4(int k) { int a[4] = {0, 1, 2, 3}; return bsearch(&k, a, 8, sizeof a[0], cmp) != NULL; } // refused
int q5(int k) { int a[4] = {0, 1, 2, 3}; return bsearch(&k, a, 4, sizeof a[0], cmp) != NULL; }
int n1(void) { int f[1]; return pipe(f); } // refused
int n2(void) { int f[2]; return pipe(f); }
int n3(struct pollfd *p) { return poll(p, 4, 0); } // refused
int n4(void) { fd_set s; FD_ZERO(&s); return select(1, &s, NULL, NULL, NULL); } // refused
int n5(int fd) { int v = 0; socklen_t n = 64; return getsockopt(fd, SOL_SOCKET, SO_ERROR, &v, &n); } // refused
int n6(int fd) { int v = 1; return setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &v, 64); } // refused
int n7(int fd) { struct sockaddr a = {0}; return bind(fd, &a, 64); } // refused
int n8(int fd) { struct sockaddr a = {0}; return bind(fd, &a, sizeof a) + connect(fd, &a, sizeof a); }
int n9(int fd) { struct sockaddr a = {0}; return (int)sendto(fd, "a", 1, 0, &a, 64); } // refused
int n10(int fd) { struct sockaddr a = {0}; return (int)(sendto(fd, "a", 1, 0, &a, sizeof a) + sendto(fd, "a", 1, 0, NULL, 0)); }
int g1(void) { char b[4]; return getlogin_r(b, 64); } // refused
int g2(void) { char b[64]; return getlogin_r(b, sizeof b); }
int g3(int fd) { char b[4]; return ttyname_r(fd, b, 64); } // refused
int g4(int fd) { char b[64]; return ttyname_r(fd, b, sizeof b); }
int g5(int fd) { char b[4]; return ptsname_r(fd, b, 64); } // refused
int t1(void) { struct timeval v; return gettimeofday(&v, NULL); }
size_t t2(const struct tm *t) { char b[8]; return strftime(b, 64, "%Y", t); } // refused
void m1(char *__counted_by(n) d, const char *__counted_by(n) s, size_t n) { mempcpy(d, s, n); } // refused
