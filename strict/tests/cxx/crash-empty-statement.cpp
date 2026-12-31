// -std=c++23
// A statement that is only ';' in a function that returns a class.
#include <string>
#include <vector>
std::vector<std::string> made(int n) {
    std::vector<std::string> r;
    for (int i = 0; i < n; ++i) {
        r.push_back("a"); // accepted
    };
    return r;
}
