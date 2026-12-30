// Both arms of a '?:' are strings or neither is, also where one can't run.
struct bits { unsigned lo : 3; int whole; };
void use(int); void look(int *_Nullable p);
static const int ro[8] = {1};

int f0(int n) { char b[8] = "ab"; const char *__null_terminated s = "x"; const char *q = 1 ? b : s; return q[0]; } // refused
int f1(int n) { char b[8] = "ab"; const char *__null_terminated s = "x"; const char *q = 1 ? s : b; return q[0]; } // refused
int f2(int n) { char b[8] = "ab"; const char *__null_terminated s = "x"; const char *q = 0 ? s : b; return q[0]; } // refused
int f3(int n) { char b[8] = "ab"; const char *__null_terminated s = "x"; const char *q = n ? s : b; return q[0]; } // refused
