// Constants of headers this program does not include are its own to define. (With an include anywhere in
// the file they are refused, also above it: stricter than Safe C, which goes by position.)
#define EOF (-1)
#define NULL ((void *)0)
#undef EOF
#undef _Static // refused
