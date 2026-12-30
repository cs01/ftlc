// Inventory: records parsed from text, grouped, sorted and reported.
#include <algorithm>
#include <cstddef>
#include <map>
#include <numeric>
#include <optional>
#include <ostream>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

struct Item {
    std::string name;
    std::string shelf;
    int count = 0;
    double price = 0;
};

struct Totals {
    int items = 0;
    double value = 0;
};

static std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

static std::vector<std::string_view> split(std::string_view line, char mark) {
    std::vector<std::string_view> parts;
    std::size_t from = 0;
    while (true) {
        std::size_t at = line.find(mark, from);
        if (at == std::string_view::npos) {
            parts.push_back(trim(line.substr(from)));
            return parts;
        }
        parts.push_back(trim(line.substr(from, at - from)));
        from = at + 1;
    }
}

static std::optional<int> to_int(std::string_view s) {
    if (s.empty()) return std::nullopt;
    int n = 0;
    for (char c : s) {
        if (c < '0' || c > '9' || n > 100000) return std::nullopt;
        n = n * 10 + (c - '0');
    }
    return n;
}

static std::optional<Item> parse(std::string_view line) {
    std::vector<std::string_view> parts = split(line, ',');
    if (parts.size() != 4) return std::nullopt;
    std::optional<int> count = to_int(parts[2]);
    std::optional<int> cents = to_int(parts[3]);
    if (!count || !cents) return std::nullopt;
    Item it;
    it.name = std::string(parts[0]);
    it.shelf = std::string(parts[1]);
    it.count = *count;
    it.price = *cents / 100.0;
    return it;
}

class Inventory {
public:
    int load(const std::string &text) {
        int bad = 0;
        std::istringstream in(text);
        std::string line;
        while (std::getline(in, line)) {
            if (trim(line).empty()) continue;
            if (std::optional<Item> it = parse(line)) add(std::move(*it));
            else ++bad;
        }
        return bad;
    }
    void add(Item it) {
        if (index_.contains(it.name)) {
            items_[index_.at(it.name)].count += it.count;
            return;
        }
        index_[it.name] = items_.size();
        items_.push_back(std::move(it));
    }
    int count_of(const std::string &name) const { return index_.contains(name) ? items_[index_.at(name)].count : 0; }
    std::map<std::string, Totals> by_shelf() const {
        std::map<std::string, Totals> out;
        for (const Item &it : items_) {
            Totals &t = out[it.shelf];
            t.items += it.count;
            t.value += it.count * it.price;
        }
        return out;
    }
    std::vector<Item> most_valuable(std::size_t n) const {
        std::vector<Item> v = items_;
        std::sort(v.begin(), v.end(), [](const Item &a, const Item &b) { return a.count * a.price > b.count * b.price; });
        if (v.size() > n) v.resize(n);
        return v;
    }
    std::span<const Item> items() const { return items_; }
    void drop_empty() {
        std::erase_if(items_, [](const Item &it) { return it.count == 0; });
        index_.clear();
        for (std::size_t i = 0; i < items_.size(); ++i) index_[items_[i].name] = i;
    }

private:
    std::vector<Item> items_;
    std::unordered_map<std::string, std::size_t> index_;
};

static int total(std::span<const Item> items) {
    return std::accumulate(items.begin(), items.end(), 0, [](int n, const Item &it) { return n + it.count; });
}

void report(std::ostream &os, const Inventory &inv) {
    for (const auto &[shelf, t] : inv.by_shelf()) os << shelf << ": " << t.items << " items, " << t.value << "\n";
    for (const Item &it : inv.most_valuable(3)) os << "  " << it.name << " x" << it.count << "\n";
    os << "total " << total(inv.items()) << "\n";
}

int main() {
    Inventory inv;
    int bad = inv.load("bolt, A, 100, 12\nnut, A, 200, 5\nsaw, B, 3, 1999\nbroken line\nbolt, A, 20, 12\nglue, C, 0, 350\n");
    inv.drop_empty();
    std::ostringstream os;
    report(os, inv);
    std::string text = os.str();
    return bad == 1 && inv.count_of("bolt") == 120 && text.find("total 323") != std::string::npos ? 0 : 1;
}
