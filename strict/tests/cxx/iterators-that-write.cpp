// An iterator that adds to something is used in the call that shows what it adds to, and an algorithm that copies does not write over what it reads.
#include <algorithm>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>
void a1(std::vector<int> &v) { std::copy(v.begin(), v.end(), v.begin()); } // refused
void a2(std::vector<int> &v) { std::transform(v.begin(), v.end(), v.begin(), [](int x) { return x + 1; }); } // accepted
void a3(std::vector<int> &v) { std::copy_if(v.begin(), v.end(), v.begin(), [](int x) { return x > 1; }); } // refused
void b1(std::vector<int> &v) { auto bi = std::back_inserter(v); bi = 1; } // refused
void b2(std::vector<int> &v, const std::vector<int> &w) { std::copy(w.begin(), w.end(), std::back_inserter(v)); } // accepted
void c1(const std::vector<int> &w) { std::stringstream os; std::transform(w.begin(), w.end(), std::ostream_iterator<int>(os), [sv = os.view()](int x) { return x + sv[0]; }); } // refused
void c2(const std::string &w) { std::stringstream os; std::replace_copy(w.begin(), w.end(), std::ostream_iterator<char>(os), 'q', os.view()[0]); } // refused
