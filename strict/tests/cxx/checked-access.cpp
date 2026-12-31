// Element reads that the library checks as the program runs: every one of these is accepted, since --strict builds with
// those checks on (cxx-test.sh runs this file and expects each to stop the program).
#include <bitset>
#include <cstdio>
#include <deque>
#include <list>
#include <memory_resource>
#include <queue>
#include <stack>
#include <string>
#include <string_view>
#include <vector>
constexpr int table[3] = {1, 2, 3};
int read_past(int n) {
    std::deque<int> d;
    std::list<int> l;
    std::queue<int> q;
    std::stack<int> s;
    std::priority_queue<int> p;
    std::wstring w;
    std::u16string u;
    std::pmr::vector<int> pv;
    std::pmr::string ps;
    const std::bitset<4> b;
    std::vector<int> v;
    std::string st;
    std::string_view sv;
    std::wstring_view wv;
    switch (n) {
        case 1: return d[n];
        case 2: return d.front();
        case 3: return d.back();
        case 4: return l.front();
        case 5: return l.back();
        case 6: return pv.front();
        case 7: return q.front();
        case 8: return q.back();
        case 9: return s.top();
        case 10: return p.top();
        case 11: return w[n];
        case 12: return w.back();
        case 13: return u.front();
        case 14: return pv[n];
        case 15: return pv.back();
        case 16: return ps[n];
        case 17: return ps.front();
        case 18: return b[n];
        case 19: return v[n];
        case 20: return v.front();
        case 21: return st[n];
        case 22: return st.back();
        case 23: return sv[n];
        case 24: return sv.front();
        case 25: return sv.remove_prefix(n), 1;
        case 26: return sv.remove_suffix(n), 1;
        case 27: return wv.remove_prefix(n), 1;
        case 28: return wv.remove_suffix(n), 1;
        case 29: return table[n];
        case 30: return 0; // main's argv
        default: return 0;
    }
}
int main(int argc, char **argv) {
    if (argc == 31) return std::string_view(argv[argc]).size();
    if (argc > 31) return 9;
    std::printf("read %d\n", read_past(argc - 1) * 0);
    return 0;
}
