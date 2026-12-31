// A pure virtual call made before the derived object exists has no method to run.
struct A { A() { h(); } virtual ~A() = default; void h() { f(); } virtual void f() = 0; }; // refused
struct B { B() { f(); } virtual ~B() = default; virtual void f() = 0; }; // refused
struct C { virtual ~C() { g(); } void g() { h(); } void h() { if (n) f(); } virtual void f() = 0; int n = 0; }; // refused
struct D { virtual ~D() = default; virtual int f() const = 0; };
struct E : D { int n = 0; void set() { n = f(); } E() { set(); } }; // refused
struct F : D { int n = 0; void set() { n = f(); } F() { set(); } int f() const override { return 1; } }; // accepted
struct G { G() { h(); } virtual ~G() = default; void h() {} virtual void f() = 0; void later() { f(); } }; // accepted
struct H : D { int n = 0; explicit H(const D& d) { n = d.f(); } int f() const override { return n; } }; // accepted
struct I : G { I() { later(); } void f() override {} }; // accepted
