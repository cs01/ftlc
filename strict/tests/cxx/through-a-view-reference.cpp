// What a function takes through a reference to a view: callers keep alive what the view refers to, and not the view.
#include <string>
#include <string_view>
class Src { std::string_view s_; std::size_t n_ = 0;
public:
  explicit Src(std::string_view s) : s_(s) {}
  std::string_view get() const { return s_; }
  const std::size_t &n() const { return n_; }
};
class Pos { const std::size_t &n_;
public:
  explicit Pos(const std::size_t &n) : n_(n) {}
  std::size_t get() const { return n_; } };
std::string_view p1(const Src &b) { return b.get(); } // refused
std::string_view p2(Src b) { return b.get(); } // accepted
std::string_view p3(const std::string &a, const Src &b) { if (a.empty()) return b.get(); return a; } // refused
std::string_view p4(const std::string &a, Src b) { if (a.empty()) return b.get(); return a; } // accepted
std::string_view p5(const std::string &a, const std::string_view &b) { if (a.empty()) return b; return a; } // refused
const std::size_t &p6(const Src &b) { return b.n(); } // refused
Pos p7(const Src &b) { return Pos(b.n()); } // refused
std::string_view p8(const Src &b [[clang::lifetimebound]]) { return b.get(); } // refused
std::string_view p9(const std::string &a [[clang::lifetimebound]], const Src &b [[clang::lifetimebound]]) { if (a.empty()) return b.get(); return a; } // refused
Src p10(const Src &b) { return b; } // accepted
Src p11(const Src &b, int) { return Src(b.get()); } // refused
class Lexer { std::string_view src_; std::size_t at_ = 0;
public:
  explicit Lexer(std::string_view s) : src_(s) {}
  const std::size_t &at() const { return at_; } // accepted
  Pos pos() const { return Pos(at_); } // refused
};
class P2 { const std::size_t &n_;
public:
  explicit P2(const Lexer &l) : n_(l.at()) {} // refused
  std::size_t get() const { return n_; } };
int q1() { std::string s = "ab"; P2 p{Lexer(s)}; return int(p.get()); }
char q2() { std::string a("x"); std::string_view r = p3(a, Src(std::string(100, 'b'))); return r[0]; } // refused
