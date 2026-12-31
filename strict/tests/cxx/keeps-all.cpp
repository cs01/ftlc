// -std=c++23
// An __unsafe class may keep whatever it is given; a copy made for a call ends with it.
#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
class __unsafe Ref {
    const std::string* p_ = nullptr;
  public:
    Ref() = default;
    __unsafe explicit Ref(const std::string& s) : p_(&s) {}
    __unsafe void set(const std::string& s) { p_ = &s; }
    __unsafe int size() const { return p_ ? int(p_->size()) : 0; }
    template <class F> __unsafe void given(F f) { f(*this); }
};
class __unsafe Number {
    const int* p_ = nullptr;
  public:
    __unsafe explicit Number(const int& x) : p_(&x) {}
    __unsafe int get() const { return *p_; }
};
class [[gsl::Owner]] __unsafe Text {
    std::string s_;
  public:
    Text() = default;
    void set(const std::string& s) { s_ = s; }
    int size() const { return int(s_.size()); }
};

int member_kept() {
    std::string a = "a";
    Ref r(a);
    { std::string s = "b"; r.set(s); } // refused
    return r.size();
}
int member_outlived() {
    std::string a = "a", s = "b";
    Ref r(a);
    { r.set(s); } // accepted
    return r.size();
}
int owner_copies() {
    Text t;
    { std::string s = "b"; t.set(s); } // accepted
    return t.size();
}
int through_element() {
    std::string a = "a";
    std::vector<Ref> v;
    v.emplace_back(a);
    { std::string s = "b"; v[0].set(s); } // refused
    return v[0].size();
}
int through_pointer() {
    std::string a = "a";
    auto u = std::make_unique<Ref>(a);
    { std::string s = "b"; u->set(s); } // refused
    return u->size();
}
void give(Ref& r, const std::string& s) { r.set(s); }
int through_function() {
    std::string a = "a";
    Ref r(a);
    { std::string s = "b"; give(r, s); } // refused
    return r.size();
}
int made_by_library() {
    std::unique_ptr<Ref> u;
    { std::string s = "b"; u = std::make_unique<Ref>(s); } // refused
    return u->size();
}
int copied(Ref given) {
    Ref r = given;
    return r.size();
}
int copied_is_enough() {
    std::string s = "b";
    std::optional<Ref> o;
    { Ref r(s); o = r; } // accepted
    return o ? copied(*o) : 0;
}
int converted() {
    short n = 5;
    std::vector<Number> v;
    v.emplace_back(n); // refused
    return v[0].get();
}
int not_converted() {
    int n = 5;
    std::vector<Number> v;
    v.emplace_back(n); // accepted
    return v[0].get();
}
int lambda_refers() {
    std::vector<Ref> v(2);
    { std::string s = "b"; std::ranges::for_each(v, [&](Ref& r) { r.set(s); }); } // refused
    return v[0].size();
}
int lambda_copy_lends() {
    std::vector<Ref> v(2);
    std::ranges::for_each(v, [s = std::string("b")](Ref& r) { r.set(s); }); // refused
    return v[0].size();
}
int lambda_copy_reads() {
    std::vector<Ref> v(2);
    int n = 0;
    std::ranges::for_each(v, [s = std::string("b"), &n](const Ref& r) { n += r.size() + int(s.size()); }); // accepted
    return v[0].size() + n;
}
struct Lender {
    std::string s = "b";
    void operator()(Ref& r) const { r.set(s); }
};
int functor_copy_lends() {
    std::string a = "a";
    Ref r(a);
    r.given(Lender()); // refused
    return r.size();
}
int result_kept() {
    std::vector<std::string_view> v(1);
    std::ranges::generate(v, [s = std::string("b")] { return std::string_view(s); }); // refused
    return int(v[0].size());
}
int result_of_what_lives_on() {
    std::string s = "b";
    std::vector<std::string_view> v(1);
    std::ranges::generate(v, [&] { return std::string_view(s); }); // accepted
    return int(v[0].size());
}
int function_changes() {
    std::vector<std::vector<int>> v(1, std::vector<int>(1, 7));
    const int& r = v[0][0]; // refused
    std::function<bool(std::vector<int>&)> f = [](std::vector<int>& e) { e.push_back(1); return false; };
    (void)std::any_of(v.begin(), v.end(), f);
    return r;
}
int function_reads() {
    std::vector<std::vector<int>> v(1, std::vector<int>(1, 7));
    const int& r = v[0][0]; // accepted
    std::function<bool(const std::vector<int>&)> f = [](const std::vector<int>& e) { return e.empty(); };
    (void)std::any_of(v.begin(), v.end(), f);
    return r;
}
