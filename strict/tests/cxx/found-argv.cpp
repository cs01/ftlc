// An index into argv is checked against argc as the program runs (checked-access.cpp), so argc stays what it was.
#include <algorithm>
#include <cstring>
#include <string>
#include <string_view>
constexpr int table[3] = {1, 2, 3};
static_assert(table[2] == 3);
constexpr int at(int i) { return table[i]; }
static_assert(at(1) == 2);
int left(int &n);
int main(int argc, char **argv) {
    int n = argc, sum = std::max(argc, 3);
    for (int i = 1; i < argc; ++i) sum += std::string_view(argv[i]).size() + table[i]; // accepted
    if (argc > 1) sum += std::strlen(argv[1]); // accepted
    std::string s = argc > 2 ? argv[2] : ""; // accepted
    --n; // accepted
    argc = 5; // refused
    ++argc; // refused
    sum += left(argc); // refused
    return sum + s.size() + left(n);
}
struct To { operator int() const { return 50; } };
int c1(int i) { return i[table]; } // accepted
int c2(int i) { int own[3] = {1, 2, 3}; return i[own]; } // refused
int c3() { return table[To()]; } // refused
