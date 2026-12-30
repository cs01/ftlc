// not valid C++: a program that declares the library's own classes gets errors, and does not stop the compiler.
#include <string_view>
namespace std {
class exception {}; // refused
class exception_ptr {}; // refused
}
void nested(std::string_view sv) {
    std::throw_with_nested(sv); // refused
}
