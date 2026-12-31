// -std=c++23
// main's argv is known to hold argc strings only while neither is changed.
#include <span>
int main(int argc, char **argv) {
    argc += 5;
    std::span<char *> a(argv, argc); // refused
    return int(a.size());
}
