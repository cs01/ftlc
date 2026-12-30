// Task graph: named jobs with dependencies, ordered, run, and cached results.
#include <algorithm>
#include <array>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <queue>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

struct Job {
    std::string name;
    std::vector<std::size_t> needs;
    std::function<int(std::span<const int>)> work;
    int priority = 0;
};

class Graph {
public:
    std::size_t add(std::string name, int priority, std::function<int(std::span<const int>)> work) {
        Job j;
        j.name = std::move(name);
        j.priority = priority;
        j.work = std::move(work);
        jobs_.push_back(std::move(j));
        return jobs_.size() - 1;
    }
    bool need(std::size_t job, std::size_t on) {
        if (job >= jobs_.size() || on >= jobs_.size() || job == on) return false;
        std::vector<std::size_t> &needs = jobs_[job].needs;
        if (std::find(needs.begin(), needs.end(), on) != needs.end()) return false;
        needs.push_back(on);
        return true;
    }
    // The jobs in an order that respects what each needs, highest priority first; nothing when there is a cycle.
    std::optional<std::vector<std::size_t>> order() const {
        std::vector<std::size_t> left(jobs_.size());
        std::vector<std::vector<std::size_t>> after(jobs_.size());
        for (std::size_t i = 0; i < jobs_.size(); ++i) {
            left[i] = jobs_[i].needs.size();
            for (std::size_t on : jobs_[i].needs) after[on].push_back(i);
        }
        std::priority_queue<std::pair<int, std::size_t>> ready;
        for (std::size_t i = 0; i < left.size(); ++i)
            if (left[i] == 0) ready.push({jobs_[i].priority, i});
        std::vector<std::size_t> out;
        out.reserve(jobs_.size());
        while (!ready.empty()) {
            const std::size_t i = ready.top().second;
            ready.pop();
            out.push_back(i);
            for (std::size_t next : after[i])
                if (--left[next] == 0) ready.push({jobs_[next].priority, next});
        }
        if (out.size() != jobs_.size()) return std::nullopt;
        return out;
    }
    std::vector<int> run() const {
        std::vector<int> results(jobs_.size(), 0);
        const std::optional<std::vector<std::size_t>> steps = order();
        if (!steps) return {};
        for (std::size_t i : *steps) {
            std::vector<int> in;
            for (std::size_t on : jobs_[i].needs) in.push_back(results[on]);
            results[i] = jobs_[i].work(in);
        }
        return results;
    }
    const std::string &name(std::size_t i) const { return jobs_[i].name; }
    std::size_t size() const { return jobs_.size(); }

private:
    std::vector<Job> jobs_;
};

// Everything a job reaches through what it needs.
std::set<std::size_t> reach(const std::vector<std::vector<std::size_t>> &edges, std::size_t from) {
    std::set<std::size_t> seen;
    std::deque<std::size_t> todo{from};
    while (!todo.empty()) {
        const std::size_t at = todo.front();
        todo.pop_front();
        if (at >= edges.size() || !seen.insert(at).second) continue;
        for (std::size_t next : edges[at]) todo.push_back(next);
    }
    return seen;
}

class Cache {
public:
    std::shared_ptr<const std::string> get(const std::string &key) {
        if (known_.contains(key)) {
            // An element that is a pointer may be empty as far as anything shows.
            std::shared_ptr<const std::string> found = known_.at(key);
            if (found) {
                ++hits_;
                return found;
            }
        }
        auto made = std::make_shared<const std::string>("<" + key + ">");
        known_[key] = made;
        return made;
    }
    int hits() const { return hits_; }

private:
    std::unordered_map<std::string, std::shared_ptr<const std::string>> known_;
    int hits_ = 0;
};

bool all_different(std::span<const std::string> names) {
    std::unordered_set<std::string> seen;
    for (const std::string &n : names)
        if (!seen.insert(n).second) return false;
    return true;
}

int main() {
    Graph g;
    const std::size_t two = g.add("two", 1, [](std::span<const int>) { return 2; });
    const std::size_t three = g.add("three", 5, [](std::span<const int>) { return 3; });
    const std::size_t sum = g.add("sum", 0, [](std::span<const int> in) {
        int n = 0;
        for (int x : in) n += x;
        return n;
    });
    if (!g.need(sum, two) || !g.need(sum, three) || g.need(sum, two)) return 1;
    const std::vector<int> r = g.run();
    if (r.size() != 3 || r[sum] != 5) return 2;
    std::vector<std::string> names;
    for (std::size_t i = 0; i < g.size(); ++i) names.push_back(g.name(i));
    if (!all_different(names)) return 3;
    Cache cache;
    const std::array<std::string, 3> keys{"a", "b", "a"};
    std::size_t length = 0;
    for (const std::string &k : keys) length += cache.get(k)->size();
    if (cache.hits() != 1 || length != 9) return 4;
    if (reach({{1}, {2}, {0}, {}}, 0).size() != 3) return 5;
    g.need(two, sum);
    return g.run().empty() ? 0 : 6;
}
