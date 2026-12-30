typedef __builtin_va_list va_list;
#define READ(p) __unsafe { r = *(p); } r += *(p)
__unsafe int whole(int *p) { return *p; }
__unsafe _No_bounds_checks static int both(int *p) { return *p; }
__unsafe extern int cell;
__unsafe int declared(int *p);
int declared(int *p) { return *p; } // the prototype's __unsafe does not cover this
int block(int *p) { __unsafe { *p = 1; } return *p; }
int statement(int *p) {
  __unsafe *p = 1;
  __unsafe return *p;
}
int declaration(int *p) {
  __unsafe int a = *p;
  int b = *p;
  return a + b;
}
int branches(int *p, int c) {
  if (c) __unsafe *p = 1; else *p = 2;
  while (c--) __unsafe { *p = 3; }
  switch (c) { case 1: __unsafe { *p = 4; } break; default: *p = 5; }
  return 0;
}
int in_macro(int *p) { int r; READ(p); return r; }
int in_expression(int *p) { return ({ int t; __unsafe { t = *p; } t; }) + *p; }
int plain(int *p) { return *p; }
int long_block(int *p) {
  __unsafe {
    *p = 1;
  }
  return 0;
}
