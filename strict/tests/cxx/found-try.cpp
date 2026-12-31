// -std=c++23
// A handler starts with what holds at any call in the try block that can throw.
#include <memory>
#include <string>
#include <vector>
bool f(std::vector<int> &v);
int g(); int q() noexcept;
std::unique_ptr<int> through(std::unique_ptr<int> q);
int t1() { std::vector<int> v{1}; int &r = v[0]; try { if (f(v)) {} } catch (int) { return r; } return 0; } // refused
int t2() { std::vector<int> v{1}; int &r = v[0]; try { while (f(v)) {} } catch (int) { return r; } return 0; } // refused
int t3() { std::vector<int> v{1}; int &r = v[0]; try { switch (int(f(v))) { default: break; } } catch (int) { return r; } return 0; } // refused
int t4() { std::vector<int> v{1}; int &r = v[0]; try { for (int i = 0; i < 2; i += f(v)) {} } catch (int) { return r; } return 0; } // refused
int t5() { std::vector<int> v{1}; int &r = v[0]; try { return f(v); } catch (int) { return r; } return 0; } // refused
int t6() { auto p = std::make_unique<int>(1); try { p.reset(), g(), p = std::make_unique<int>(2); } catch (int) { return *p; } return 0; } // refused
int t7() { auto p = std::make_unique<int>(1); try { p = through(std::move(p)); } catch (int) { return *p; } return 0; } // refused
int t8() { auto p = std::make_unique<int>(1); try { p = through(std::move(p)); } catch (int) { p = std::make_unique<int>(3); } return *p; } // accepted
int t9() { std::vector<int> v{1}; try { if (f(v)) return 1; } catch (int) { return v.size(); } return 0; } // accepted
int t10() { auto p = std::make_unique<int>(1); int n = 0; try { n = g() + *p; } catch (int) { return *p; } return n; } // accepted
int t11() { std::vector<int> v{1}; int &r = v[0]; int n = q(); try { n += g(); } catch (int) { return r; } return n; } // accepted
int t12(const std::vector<std::string> &v) { std::string s; try { for (const std::string &x : v) s += x; } catch (int) { s = "none"; } return s.size(); } // accepted
