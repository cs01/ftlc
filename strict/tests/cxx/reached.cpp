// What is reached through a pointer that may be null, a const owner, or a member handed out by reference.
#include <memory>
#include <string>
#include <vector>
struct Node { int x = 0; std::string s; };
struct Plain { int x = 0; };
void take(int &r);
int look(const int &r);
int argument(int *_Nullable p) { return look(*p); } // refused
void changed(int *_Nullable p) { take(*p); } // refused
void tested(int *_Nullable p) { if (p) take(*p); } // accepted
void nonnull(int *p) { take(*p); } // accepted
int bound(int *_Nullable p) { const int &r = *p; return r; } // refused
int bound_tested(int *_Nullable p) { if (!p) return 0; const int &r = *p; return r; } // accepted
Node taken(const std::unique_ptr<Node> &p) { return std::move(*p); } // refused
Plain taken_plain(const std::unique_ptr<Plain> &p) { return std::move(*p); } // refused
std::string taken_field(const std::unique_ptr<Node> &p) { return std::move(p->s); } // refused
Node taken_own(std::unique_ptr<Node> p) { return std::move(*p); } // accepted
Node copied(const std::unique_ptr<Node> &p) { return *p; } // accepted
struct Other {};
bool operator==(const int *p, const Other &o);
bool own_equality(const int &a, const Other &k) { return &a == k; } // refused
bool same(const int &a, const int &b) { return &a == &b; } // accepted
struct Member {
  std::unique_ptr<int> _Nullable p;
  int handed() {
    if (p) return *p; // refused
    auto &r = p;
    (void)r;
    return 0;
  }
  int kept() const { return p ? *p : 0; } // accepted
};
