// C++: destructors are calls in the tree, and the graph says where the object is gone.
struct T {
  int v;
  T(int);
  T(const T &);
  ~T();
  T &operator=(const T &);
  int get() const;
};
struct Pair { T a, b; };
int f(int);
const T &same(const T &);
T make(int);

int local() { T t(1); return t.get(); }
int two_locals(int c) { T a(1); if (c) { T b(2); f(b.get()); } return a.get(); }
int leaves_loop(int n) { while (n) { T t(n); if (t.v) break; if (n == 2) continue; n--; } return n; }
int temporary() { return T(1).get(); }
int temporary_in_condition(int c) { if (make(c).get() && c) return 1; return 2; }
// The reference keeps the temporary alive until the scope ends.
int extended() { const T &r = make(1); f(0); return r.get(); }
int not_extended() { const T &r = same(make(1)); f(0); return r.v; }
int extended_number() { const int &r = 5; return f(r); }
// The right side runs first.
void assigned(T *p, int n) { p[f(1)] = make(n); }
int declared_in_if(int n) { if (int k = f(n)) return k; else return -k; }
int declared_in_while(int n) { while (int k = f(n)) { if (k == 2) break; n = k; } return n; }
int range_for() { int a[3] = {1, 2, 3}, s = 0; for (int x : a) s += x; return s; }
int caught(int n) { try { T t(n); f(t.get()); } catch (int e) { return e; } catch (...) { return -1; } return 0; }
int thrown(int n) { if (n) throw 1; return n; }
int thrown_and_caught(int n) { try { if (n) throw 1; } catch (int e) { return e; } return n; }
struct Member : T { T m; Member(int n) : T(n), m(n + 1) { f(n); } };
int captured(int n) { auto g = [&n](int k) { return n + k; }; return g(2); }
int cleans_up_and_throws(int n) { T t(n); if (n) throw 1; return n; }
int rethrown(int n) { try { f(n); } catch (int) { throw; } return n; }
int uses_member() { Member x(1); return x.v; }
