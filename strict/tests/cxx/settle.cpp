// What a loop does is followed until nothing new comes of going round it.
#include <algorithm>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>
using std::size_t;
using V = std::vector<int>;
using SV = std::string_view;

// The borrow of 'own' needs eight rounds to reach h.
size_t chain(int n, const std::string &s) {
  std::string own(3, 'x');
  SV a = s, b = s, c = s, d = s, e = s, f = s, g = s, h = s;
  while (n--) {
    h = g;
    g = f;
    f = e;
    e = d;
    d = c;
    c = b;
    b = a;
    a = own; // refused
  }
  own += "longer";
  return h.size();
}
size_t chain_seven(int n, const std::string &s) {
  std::string own(3, 'x');
  SV a = s, b = s, c = s, d = s, e = s, f = s, g = s;
  while (n--) {
    g = f;
    f = e;
    e = d;
    d = c;
    c = b;
    b = a;
    a = own; // refused
  }
  own += "longer";
  return g.size();
}
size_t chain_do(int n, const std::string &s) {
  std::string own(3, 'x');
  SV a = s, b = s, c = s, d = s, e = s, f = s, g = s, h = s;
  do {
    h = g;
    g = f;
    f = e;
    e = d;
    d = c;
    c = b;
    b = a;
    a = own; // refused
  } while (n--);
  own += "longer";
  return h.size();
}
size_t chain_for(int n, const std::string &s) {
  std::string own(3, 'x');
  SV a = s, b = s, c = s, d = s, e = s, f = s, g = s, h = s;
  for (int i = 0; i < n; ++i) {
    h = g;
    g = f;
    f = e;
    e = d;
    d = c;
    c = b;
    b = a;
    if (i == 3) continue;
    a = own; // refused
  }
  own += "longer";
  return h.size();
}
size_t chain_nested(int n, const std::string &s) {
  std::string own(3, 'x');
  SV a = s, b = s, c = s, d = s, e = s, f = s, g = s, h = s;
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < n; ++j) {
    h = g;
    g = f;
    f = e;
    e = d;
    d = c;
    c = b;
    b = a;
    a = own; // refused
  }
  own += "longer";
  return h.size();
}

// A pointer that was moved out of, handed down a chain.
int chain_moved(int n, std::unique_ptr<int> p) {
  std::unique_ptr<int> a = std::make_unique<int>(1), b = std::make_unique<int>(1), c = std::make_unique<int>(1);
  int t = 0;
  while (n--) {
    if (c) t += *c;
    c = std::move(b);
    b = std::move(a);
    a = std::move(p); // refused
  }
  return t;
}

// More borrows than are followed: the function is refused, not half checked.
size_t many(int i) { // refused
  std::string own = "x", kept = "y";
  SV v = "";
  switch (i) {
  case 0: v = kept; break;
  case 1: v = kept; break;
  case 2: v = kept; break;
  case 3: v = kept; break;
  case 4: v = kept; break;
  case 5: v = kept; break;
  case 6: v = kept; break;
  case 7: v = kept; break;
  case 8: v = kept; break;
  case 9: v = kept; break;
  case 10: v = kept; break;
  case 11: v = kept; break;
  case 12: v = kept; break;
  case 13: v = kept; break;
  case 14: v = kept; break;
  case 15: v = kept; break;
  case 16: v = kept; break;
  case 17: v = kept; break;
  case 18: v = kept; break;
  case 19: v = kept; break;
  case 20: v = kept; break;
  case 21: v = kept; break;
  case 22: v = kept; break;
  case 23: v = kept; break;
  case 24: v = kept; break;
  case 25: v = kept; break;
  case 26: v = kept; break;
  case 27: v = kept; break;
  case 28: v = kept; break;
  case 29: v = kept; break;
  case 30: v = kept; break;
  case 31: v = kept; break;
  case 32: v = kept; break;
  case 33: v = kept; break;
  case 34: v = kept; break;
  case 35: v = kept; break;
  case 36: v = kept; break;
  case 37: v = kept; break;
  case 38: v = kept; break;
  case 39: v = kept; break;
  case 40: v = kept; break;
  case 41: v = kept; break;
  case 42: v = kept; break;
  case 43: v = kept; break;
  case 44: v = kept; break;
  case 45: v = kept; break;
  case 46: v = kept; break;
  case 47: v = kept; break;
  case 48: v = kept; break;
  case 49: v = kept; break;
  case 50: v = kept; break;
  case 51: v = kept; break;
  case 52: v = kept; break;
  case 53: v = kept; break;
  case 54: v = kept; break;
  case 55: v = kept; break;
  case 56: v = kept; break;
  case 57: v = kept; break;
  case 58: v = kept; break;
  case 59: v = kept; break;
  case 60: v = kept; break;
  case 61: v = kept; break;
  case 62: v = kept; break;
  case 63: v = kept; break;
  case 64: v = kept; break;
  case 65: v = kept; break;
  default: v = own; break;
  }
  own += "longer";
  return v.size();
}

// Ordinary nested loops settle.
int grid(const std::vector<V> &rows) {
  int t = 0;
  for (const V &r : rows)
    for (int x : r)
      for (int k = 0; k < 3; ++k) t += x * k;
  return t;
}
void sort_rows(std::vector<V> &rows) {
  for (V &r : rows)
    for (size_t i = 0; i < r.size(); ++i)
      for (size_t j = i + 1; j < r.size(); ++j)
        if (r[j] < r[i]) std::swap(r[i], r[j]);
}
std::vector<std::string> words(const std::vector<std::string> &lines) {
  std::vector<std::string> out;
  for (const std::string &l : lines) {
    SV rest = l;
    while (!rest.empty()) {
      const size_t at = rest.find(' ');
      SV word = rest.substr(0, at);
      while (!word.empty() && word.front() == '(') word = word.substr(1);
      if (!word.empty()) out.push_back(std::string(word));
      if (at == SV::npos) break;
      rest = rest.substr(at + 1);
    }
  }
  return out;
}
int pick(const V &a, const V &b, int n) {
  std::span<const int> p = a, q = b;
  int t = 0;
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < n; ++j)
      for (int k = 0; k < n; ++k) {
        const std::span<const int> was = p;
        p = q;
        q = was;
        if (p.empty()) p = b;
        else if (q.empty()) q = a;
        for (int x : p) t += x;
      }
  return t;
}
std::map<std::string, V> index(const std::vector<std::vector<std::string>> &pages) {
  std::map<std::string, V> m;
  int n = 0;
  for (const auto &page : pages) {
    ++n;
    for (const std::string &w : page) {
      V &at = m[w];
      if (!at.empty() && at.back() == n) continue;
      at.push_back(n);
    }
  }
  return m;
}
