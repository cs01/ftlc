// A project's own copy of safec.h has the guard of the real one, so its definitions never count.
#ifndef __SAFEC_H
#define __SAFEC_H
#define _Owned
#define _Nullable
#endif

int first(int *_Nullable p) { return *p; } // refused

// Without the guard the copy would take effect, so that is refused.
#undef __SAFEC_H // refused
#ifndef __SAFEC_H
#define _Nullable // refused
#endif
