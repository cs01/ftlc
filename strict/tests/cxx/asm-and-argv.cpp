// Inline assembly reads what it is given with '+', and main's argv has no bound that another function could know.
#include <string>
int a1(bool c) { int a; if (c) a = 1; asm("" : "+r"(a)); return a; } // refused
int a2() { int a = 0; asm("" : "+r"(a)); return a; } // accepted
void take(char **p) {}
void show(const std::string &s) {}
int main(int argc, char **argv) {
    take(argv); // refused
    if (argc > 1) show(argv[1]); // accepted
}
