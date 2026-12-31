// Every sorting function, given comparisons that contradict themselves. The array has unreadable memory right after it
// or right before it, so a read or write outside it is a crash (SIGSEGV) and not a wrong answer.
// Usage: a.out COMPARISON SEED     exits 0, or stops with "index out of range"
#include <algorithm>
#include <cstdlib>
#include <memory>
#include <new>
#include <string>
#include <sys/mman.h>
static unsigned s = 1;
static unsigned rnd() { s = s * 1664525u + 1013904223u; return s >> 7; }
struct Big { long a[5]; bool operator<(const Big& o) const { return a[0] < o.a[0]; } };
static int mode;
template <class T> bool cmp(const T& x, const T& y) {
    switch (mode) {
        case 0: return true;
        case 1: return rnd() & 1;
        case 2: return !(y < x);
        case 3: return rnd() % 8 != 0;
        case 4: return &x < &y;
        default: return x < y;
    }
}
template <class T, class M> void go(M make) {
    const long page = 65536;
    for (long size : {2, 3, 17, 25, 33, 100, 129, 257, 1000, 3000})
        for (int alg = 0; alg < 7; ++alg)
            for (int before = 0; before < 2; ++before) {
                const long bytes = size * long(sizeof(T)), room = (bytes + page - 1) / page * page;
                char* m = (char*)mmap(nullptr, size_t(room + 2 * page), PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
                mprotect(m + page, size_t(room), PROT_READ | PROT_WRITE);
                T* h = (T*)(before ? m + page : m + page + room - bytes);
                for (long i = 0; i < size; ++i) new (h + i) T(make(int(rnd() % 7)));
                auto c = [](const T& x, const T& y) { return cmp(x, y); };
                switch (alg) {
                    case 0: std::sort(h, h + size, c); break;
                    case 1: std::stable_sort(h, h + size, c); break;
                    case 2: std::nth_element(h, h + size / 2, h + size, c); break;
                    case 3: std::partial_sort(h, h + size / 2, h + size, c); break;
                    case 4: std::make_heap(h, h + size, c), std::sort_heap(h, h + size, c); break;
                    case 5: std::ranges::sort(h, h + size, c); break;
                    case 6: std::ranges::stable_sort(h, h + size, c); break;
                }
                for (long i = 0; i < size; ++i) std::destroy_at(h + i);
                munmap(m, size_t(room + 2 * page));
            }
}
int main(int, char** v) {
    mode = std::atoi(v[1]);
    const unsigned seed = unsigned(std::atoi(v[2]));
    switch (s = seed + 1; seed % 5) {
        case 0: go<int>([](int x) { return x; }); break;
        case 1: go<double>([](int x) { return x * 1.5; }); break;
        case 2: go<std::string>([](int x) { return std::string(30, char('a' + x)); }); break;
        case 3: go<Big>([](int x) { return Big{{x}}; }); break;
        case 4: go<short>([](int x) { return short(x); }); break;
    }
}
