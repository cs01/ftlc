// A macro that a header, the compiler or safec.h defined keeps its meaning; the program's own may change.
#define _GNU_SOURCE
#include <limits.h>
#include <pthread.h>
#include <stdio.h>

#define _Owned // refused
#undef _Nullable // refused
#define __counted_by(n) // refused
#undef __SAFE_C__ // refused
#undef PTHREAD_MUTEX_INITIALIZER // refused
#define SEEK_SET 5 // refused
#define INT_MAX 5 // refused
#undef __LINE__ // refused

#define SIZE 1
#undef SIZE
#define SIZE 2
#define __MINE 1
#undef __MINE
#define __MINE 2
#ifndef NULL
#define NULL ((void *)0)
#endif
