// A static is destroyed after main, when code of the program could read another that is gone.
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>
struct Text { std::string s; std::optional<std::vector<int>> v; };
struct Owns { std::unique_ptr<int> _Nullable p; };
struct Shape { virtual ~Shape() = default; int n = 0; };
struct Calls { std::function<int(int)> f; };
const Text &a1() { static const Text x{"a", {}}; return x; } // accepted
const Owns &a2() { static const Owns x; return x; } // refused
const Shape &a3() { static const Shape x; return x; } // refused
const Calls &a4() { static const Calls x; return x; } // refused
const std::map<int, std::vector<Text>> &a5() { static const std::map<int, std::vector<Text>> x; return x; } // accepted
const std::vector<std::unique_ptr<int>> &a6() { static const std::vector<std::unique_ptr<int>> x; return x; } // refused
