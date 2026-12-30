// std::map and std::unordered_map from the built-in library.
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

using Map = std::map<std::string, int>;
using Hash = std::unordered_map<std::string, std::string>;

int bad_map_erase(Map m) {
    int &r = m.at("a"); // refused
    m.erase("a");
    return r;
}
int bad_map_index(Map m) {
    int &r = m["a"]; // refused
    m["b"] = 2;
    return r;
}
int bad_map_assign(Map m, const Map &n) {
    int &r = m.at("a"); // refused
    m = n;
    return r;
}
int bad_map_iterator(Map m) {
    auto it = m.find("a"); // refused
    m.clear();
    return it->second; // refused
}
int bad_map_loop(Map m) {
    for (auto &[k, v] : m) // refused
        if (v == 1) m.erase(k); // refused
    return 0;
}
int bad_map_move(Map m) {
    Map n = std::move(m);
    return static_cast<int>(m.size() + n.size()); // refused
}
int bad_map_swap(Map m, Map n) {
    int &r = m.at("a"); // refused
    m.swap(n); // refused
    return r;
}
const int &bad_map_return() {
    Map m{{"a", 1}};
    return m.at("a"); // refused
}
int bad_hash_erase(Hash m) {
    std::string &r = m.at("a"); // refused
    m.erase("a"); // refused
    return static_cast<int>(r.size());
}
int bad_hash_clear(Hash m) {
    std::string_view r = m.at("a"); // refused
    m.clear();
    return static_cast<int>(r.size());
}
int bad_hash_index(Hash m) {
    std::string &r = m["a"]; // refused
    m["b"] = "x";
    return static_cast<int>(r.size());
}
int bad_hash_iterator(Hash m) {
    auto it = m.find("a"); // refused
    m.erase("a"); // refused
    return static_cast<int>(it->second.size()); // refused
}
int bad_hash_insert_iterator(Hash m) {
    auto it = m.find("a"); // refused
    m.emplace("b", "x"); // refused
    return static_cast<int>(it->second.size()); // refused
}
int bad_hash_move(Hash m) {
    Hash n = std::move(m);
    return static_cast<int>(m.count("a") + n.size()); // refused
}
int bad_hash_value_view(Hash m) {
    std::string_view r = m.at("a"); // refused
    m.at("a") += "x";
    return static_cast<int>(r.size());
}

int good_count(const std::vector<std::string> &words) { // accepted
    std::map<std::string, int> m;
    for (const std::string &w : words) ++m[w];
    int t = 0;
    for (const auto &[k, v] : m) t += v + static_cast<int>(k.size());
    return t;
}
int refused_find(const Map &m) {
    auto it = m.find("a");
    return it == m.end() ? 0 : it->second; // refused
}
int good_contains(const Map &m) { return m.contains("a") ? m.at("a") : 0; } // accepted
int refused_map_insert(Map m) {
    int &r = m.at("a");
    m.emplace("b", 2); // refused
    m.insert({"c", 3});
    return r;
}
void good_map_write(Map &m) { // accepted
    for (auto &[k, v] : m) v += 1;
    m["x"] = 3;
    m.erase("x");
}
int good_map_move(Map m) { // accepted
    Map n = std::move(m);
    m = Map{};
    m["a"] = 1;
    return static_cast<int>(m.size() + n.size());
}
std::string refused_hash(Hash &m) {
    m["a"] = "x";
    m["a"] += "y";
    std::string copy = m.at("a");
    m.erase("a"); // refused
    return copy;
}
int good_hash_group(const std::vector<std::string> &words) { // accepted
    std::unordered_map<std::size_t, std::vector<std::string>> by;
    for (const auto &w : words) by[w.size()].push_back(w);
    int t = 0;
    for (const auto &p : by) t += static_cast<int>(p.second.size());
    return t;
}
