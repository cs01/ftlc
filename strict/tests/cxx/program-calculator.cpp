// Calculator: tokens, a tree of owned nodes, evaluation with variables.
#include <cctype>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

enum class Kind { Number, Name, Op, Open, Close, End };

struct Token {
    Kind kind = Kind::End;
    std::string text;
    double value = 0;
};

class Lexer {
public:
    explicit Lexer(std::string text) : text_(std::move(text)) {}
    std::vector<Token> all() {
        std::vector<Token> out;
        while (true) {
            Token t = next();
            const bool end = t.kind == Kind::End;
            out.push_back(std::move(t));
            if (end) return out;
        }
    }

private:
    bool at(int (*is)(int)) const { return pos_ < text_.size() && is(static_cast<unsigned char>(text_[pos_])); }
    static int space(int c) { return std::isspace(static_cast<unsigned char>(c)); }
    static int digit(int c) { return std::isdigit(static_cast<unsigned char>(c)); }
    static int alpha(int c) { return std::isalpha(static_cast<unsigned char>(c)); }
    static int alnum(int c) { return std::isalnum(static_cast<unsigned char>(c)); }
    Token next() {
        while (at(space)) ++pos_;
        if (pos_ >= text_.size()) return Token{};
        Token t;
        const std::size_t from = pos_;
        if (at(digit)) {
            while (at(digit)) ++pos_;
            t.kind = Kind::Number;
            t.text = text_.substr(from, pos_ - from);
            t.value = std::stod(t.text);
            return t;
        }
        if (at(alpha)) {
            while (at(alnum)) ++pos_;
            t.kind = Kind::Name;
            t.text = text_.substr(from, pos_ - from);
            return t;
        }
        const char c = text_[pos_++];
        t.kind = c == '(' ? Kind::Open : c == ')' ? Kind::Close : Kind::Op;
        t.text = std::string(1, c);
        return t;
    }
    std::string text_;
    std::size_t pos_ = 0;
};

struct Node {
    std::variant<double, std::string, char> what = 0.0;
    std::unique_ptr<Node> _Nullable left;
    std::unique_ptr<Node> _Nullable right;
};

class Parser {
public:
    explicit Parser(std::vector<Token> tokens) : tokens_(std::move(tokens)) {}
    std::unique_ptr<Node> parse() {
        std::unique_ptr<Node> n = sum();
        if (peek().kind != Kind::End) throw std::runtime_error("unexpected " + peek().text);
        return n;
    }

private:
    const Token &peek() const { return tokens_[pos_]; }
    std::string take() {
        std::string s = peek().text;
        if (pos_ + 1 < tokens_.size()) ++pos_;
        return s;
    }
    static std::unique_ptr<Node> join(char op, std::unique_ptr<Node> a, std::unique_ptr<Node> b) {
        auto n = std::make_unique<Node>();
        n->what = op;
        n->left = std::move(a);
        n->right = std::move(b);
        return n;
    }
    std::unique_ptr<Node> sum() {
        std::unique_ptr<Node> n = product();
        while (peek().text == "+" || peek().text == "-") {
            const char op = take()[0];
            n = join(op, std::move(n), product());
        }
        return n;
    }
    std::unique_ptr<Node> product() {
        std::unique_ptr<Node> n = leaf();
        while (peek().text == "*" || peek().text == "/") {
            const char op = take()[0];
            n = join(op, std::move(n), leaf());
        }
        return n;
    }
    std::unique_ptr<Node> leaf() {
        auto n = std::make_unique<Node>();
        if (peek().kind == Kind::Number) {
            n->what = peek().value;
            take();
        } else if (peek().kind == Kind::Name) {
            n->what = take();
        } else if (peek().kind == Kind::Open) {
            take();
            n = sum();
            if (peek().kind != Kind::Close) throw std::runtime_error("missing )");
            take();
        } else {
            throw std::runtime_error("expected a value");
        }
        return n;
    }
    std::vector<Token> tokens_;
    std::size_t pos_ = 0;
};

using Names = std::map<std::string, double>;

double eval(const Node &n, const Names &names) {
    if (std::holds_alternative<double>(n.what)) return std::get<double>(n.what);
    if (std::holds_alternative<std::string>(n.what)) {
        const std::string &name = std::get<std::string>(n.what);
        if (!names.contains(name)) throw std::runtime_error("unknown name " + name);
        return names.at(name);
    }
    if (!n.left || !n.right) throw std::runtime_error("broken tree");
    const Node &left = *n.left, &right = *n.right;
    const double a = eval(left, names), b = eval(right, names);
    switch (std::get<char>(n.what)) {
        case '+': return a + b;
        case '-': return a - b;
        case '*': return a * b;
        default: return a / b;
    }
}

std::optional<double> run(const std::string &text, const Names &names) {
    try {
        std::unique_ptr<Node> tree = Parser(Lexer(text).all()).parse();
        if (!tree) return std::nullopt;
        return eval(*tree, names);
    } catch (const std::exception &) {
        return std::nullopt;
    }
}

int main() {
    const Names names{{"x", 3}, {"half", 0.5}};
    const bool ok = run("1 + 2 * (x - 1)", names).value_or(0) == 5 && run("half * 8", names).value_or(0) == 4;
    const bool bad = !run("1 +", names) && !run("(2", names) && !run("nope", names);
    return ok && bad ? 0 : 1;
}
