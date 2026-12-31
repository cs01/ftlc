// An __unsafe class keeps its raw fields valid in its __unsafe members only, so a checked member may not name them.
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
class __unsafe Cell {
public:
    Cell() { make(); }
    Cell(int, const Cell &o) { n_ = *o.p_; } // refused
    Cell(int, int, const Cell &o) : p_(o.p_) {} // refused
    Cell(const Cell &) = delete;
    Cell &operator=(const Cell &) = delete;
    Cell(Cell &&) = delete;
    Cell &operator=(Cell &&) = delete;
    ~Cell() { drop(); }
    int a1() const { return *p_; } // refused
    __unsafe int a2() const { return *p_; } // accepted
    int a3() const { return a2(); } // accepted
    int a4() const { return n_; } // accepted
    void a5() { n_ = 64; } // accepted
    void b1() { len_ = 64; } // refused
    int b2() const { return len_; } // refused
    __unsafe void b3() { len_ = 64; } // accepted
    void c1() { hits_ = hits_ + 1; } // refused
    int c2() const { return int(name_.size()); } // refused
    int c3() { auto get = [this] { return *p_; }; return get(); } // refused
    void d1() { list_.push_back(1); } // accepted
private:
    __unsafe void make() { p_ = new int(3); }
    __unsafe void drop() { delete p_; }
    int *p_ = nullptr;
    int n_ = 0;
    __unsafe int len_ = 8;
    mutable int hits_ = 0;
    std::string_view name_;
    std::vector<int> list_;
};
class __unsafe Ref {
public:
    explicit Ref(int &x) { set(x); }
    Ref(const Ref &) = default;
    Ref &operator=(const Ref &) = default;
    Ref(Ref &&) = default;
    Ref &operator=(Ref &&) = default;
    ~Ref() { touch(); }
private:
    __unsafe void set(int &x) { p_ = &x; }
    __unsafe void touch() { *p_ += 1; }
    int *p_ = nullptr;
};
class __unsafe Plain {
public:
    __unsafe explicit Plain(int &x) : p_(&x) {}
    __unsafe int get() const { return *p_; }
private:
    int *p_ = nullptr;
};
class __unsafe Holder {
public:
    void e1(int &x) { several_.emplace_back(x); } // refused
    void e2(int &x) { plain_.emplace_back(x); } // accepted
    bool e3() const { return one_ != nullptr; } // accepted
private:
    std::vector<Ref> several_;
    std::vector<Plain> plain_;
    std::unique_ptr<Plain> _Nullable one_;
};
int f0(int &x) { Ref v[2] = {Ref(x), Ref(x)}; return sizeof v; } // refused
int f1(int &x) { std::vector<Ref> v; v.emplace_back(x); return int(v.size()); } // refused
int f2(int &x) { std::optional<Ref> v; v.emplace(x); return v.has_value(); } // accepted
int f3(int &x) { std::vector<Plain> v; v.emplace_back(x); return int(v.size()); } // accepted
