// The tag of a union is followed only where every member is numbers, whether the union has a name or not.
struct f0 { int k; union _Tagged_by(k) { int v _When(0); _Bool b _When(1); }; }; // refused
struct f1 { int k; union _Tagged_by(k) { int v _When(0); _Bool b _When(1); } u; }; // refused
struct f2 { int k; union _Tagged_by(k) { int v _When(0); int *_Nullable p _When(1); }; }; // refused
struct f3 { int k; union _Tagged_by(k) { int v _When(0); long n _When(1); }; };
struct f4 { int k; union _Tagged_by(k) { int v _When(0); long n _When(1); } u; };
