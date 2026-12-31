// A call through a pointer has to give what the pointer's type asks, however the pointer was reached.
struct ops { int (*sum)(const int *__counted_by(n) p, int n); int (*one)(const int *p, int n); int (*text)(const char *__counted_by(n) s, int n); };
struct dev { const struct ops *_Static ops; struct ops own; };
static const struct ops *_Static ops_of(const struct dev *d) { return d->ops; }

int direct(struct ops *o, const int *__counted_by(n) p, int n) { return o->sum(p, n); }
int too_many(struct ops *o, const int *__counted_by(n) p, int n) { return n < 1000 ? o->sum(p, n + 1) : 0; } // refused
int single(struct ops *o, const int *p) { return o->sum(p, 2); } // refused
int through_call(const struct dev *d, const int *__counted_by(n) p, int n) { return ops_of(d)->sum(p, n); }
int through_call_many(const struct dev *d, const int *p) { return ops_of(d)->sum(p, 2); } // refused
int nested(struct dev *d, const char *__counted_by(n) s, int n) { return d->own.text(s, n); }
int parameter(int (*f)(const int *__counted_by(n) p, int n), const int *p) { return f(p, 2); } // refused
int comma(struct ops *o, const int *p) { return (0, o->sum)(p, 2); } // refused
int statement(struct ops *o, const int *p) { return ({ o->sum; })(p, 2); } // refused
int either(struct ops *o, int c, const int *p) { return (c ? o->one : o->sum)(p, 2); } // refused
int same(struct dev *d, int c, const int *p) { return (c ? d->own.sum : d->ops->sum)(p, 1); }
int or_null(struct ops *o, int c, const int *p) { return (c ? 0 : o->sum)(p, 2); } // refused

// Any pointer is a value to keep, and says no more of its bounds than another one does.
struct kept { const void *_Unchecked p; };
int by_value(const void *_Unchecked p);
int keeps(struct kept *k, int *__counted_by(n) p, int n) { int x[2] = {1, 2}; return n > 0 ? by_value(p) + by_value(x) + by_value(&x[1]) : 0; }
int may_be_past(int *__counted_by(n) p, int n) { return by_value(p); } // refused
int as_void(const void *p);
int void_past(void *__sized_by(n) p, int n) { return as_void(p); } // refused
int void_string(const char *s) { return as_void(s); } // refused
