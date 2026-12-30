// A smart pointer inside a container may be empty: the library makes empty ones without being asked, and nothing shows
// which. Safe C++ 0.5.32 accepts this file with no error and no warning. Its build checks the pointer as the program
// runs and stops it there (a trap), so what is missed is the report at compile time. --strict refuses the use.
#include <memory>
#include <vector>
int main() { std::vector<std::unique_ptr<int>> v(3); return *v[0]; } // refused, stricter than Safe C++
