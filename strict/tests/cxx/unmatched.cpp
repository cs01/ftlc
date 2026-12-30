// not valid C++: a ')' with no '(' once made the compiler read outside its tokens.
#include <functional>
#include <span>
#include <string>
struct Job {
    std::string name;
};
class Graph {
    std::size_t add(std::string name, int priority, std::function<int(std::span<const int>)> work) {
        Job j;
        j.name = std::move(name);
        j.work = std::*argv) { // refused
    }
    const std::string &name(std::size_t i) const { return jobs_[i].name; }
}
};
