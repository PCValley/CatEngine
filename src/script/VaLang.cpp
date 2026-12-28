#include "script/VaLang.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>

namespace va {

namespace {

// ---------------------------------------------------------------- helpers

std::string formatNum(double d) {
    char buf[40];
    if (std::isfinite(d) && d == std::floor(d) && std::fabs(d) < 1e15) {
        std::snprintf(buf, sizeof buf, "%lld", static_cast<long long>(d));
    } else {
        std::snprintf(buf, sizeof buf, "%.6g", d);
    }
    return buf;
}

std::string dirOf(const std::string& path) {
    auto slash = path.find_last_of('/');
    return slash == std::string::npos ? "." : path.substr(0, slash);
}

bool equals(const Value& a, const Value& b) {
    if (a.v.index() != b.v.index()) return false;
    if (a.isBool()) return a.asBool() == b.asBool();
    if (a.isNum()) return a.asNum() == b.asNum();
    if (a.isStr()) return a.asStr() == b.asStr();
    if (a.isArr()) return a.asArr() == b.asArr();
    if (a.isMap()) return a.asMap() == b.asMap();
    if (std::holds_alternative<FuncPtr>(a.v)) return std::get<FuncPtr>(a.v) == std::get<FuncPtr>(b.v);
    if (std::holds_alternative<NativePtr>(a.v)) return std::get<NativePtr>(a.v) == std::get<NativePtr>(b.v);
    return true;  // both nil
}

const char* const kKeywords[] = {"let", "fn", "if", "else", "while", "for", "in", "return",
                                 "break", "continue", "import", "true", "false", "nil", nullptr};

bool isReserved(const std::string& s) {
    for (const char* const* k = kKeywords; *k; ++k) {
        if (s == *k) return true;
    }
    return false;
}

// ---------------------------------------------------------------- lexer

enum class TK { Num, Str, Ident, Op, End };

struct Token {
    TK kind;
    std::string text;
    double num = 0;
    int line = 1;
};

std::vector<Token> lex(const std::string& src, const std::string& file) {
    std::vector<Token> out;
    const size_t n = src.size();
    size_t i = 0;
    int line = 1;

    auto fail = [&](const std::string& msg) {
        throw Error(file + ":" + std::to_string(line) + ": " + msg);
    };

    static const char* const kTwoCharOps[] = {"==", "!=", "<=", ">=", "&&", "||", "+=", "-=", "*=", "/=", "..", nullptr};
    static const char kOneCharOps[] = "+-*/%<>!=(){}[],;:.";

    while (i < n) {
        char c = src[i];
        if (c == '\n') {
            ++line;
            ++i;
            continue;
        }
        if (std::isspace(static_cast<unsigned char>(c))) {
            ++i;
            continue;
        }
        if (c == '/' && i + 1 < n && src[i + 1] == '/') {
            while (i < n && src[i] != '\n') ++i;
            continue;
        }
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            size_t s = i;
            while (i < n && (std::isalnum(static_cast<unsigned char>(src[i])) || src[i] == '_')) ++i;
            out.push_back({TK::Ident, src.substr(s, i - s), 0, line});
            continue;
        }
        if (c == '0' && i + 2 < n && src[i + 1] == 'x' && std::isxdigit(static_cast<unsigned char>(src[i + 2]))) {
            size_t s = i;
            i += 2;
            while (i < n && std::isxdigit(static_cast<unsigned char>(src[i]))) ++i;
            std::string text = src.substr(s, i - s);
            out.push_back({TK::Num, text, static_cast<double>(std::stoull(text, nullptr, 16)), line});
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c))) {
            size_t s = i;
            while (i < n && std::isdigit(static_cast<unsigned char>(src[i]))) ++i;
            // A '.' only belongs to the number if a digit follows, so "0..5" lexes as a range.
            if (i + 1 < n && src[i] == '.' && std::isdigit(static_cast<unsigned char>(src[i + 1]))) {
                ++i;
                while (i < n && std::isdigit(static_cast<unsigned char>(src[i]))) ++i;
            }
            std::string text = src.substr(s, i - s);
            out.push_back({TK::Num, text, std::stod(text), line});
            continue;
        }
        if (c == '"') {
            ++i;
            std::string s;
            while (true) {
                if (i >= n || src[i] == '\n') fail("unterminated string");
                char d = src[i++];
                if (d == '"') break;
                if (d == '\\') {
                    if (i >= n) fail("unterminated string");
                    char e = src[i++];
                    switch (e) {
                        case 'n': s += '\n'; break;
                        case 't': s += '\t'; break;
                        case '"': s += '"'; break;
                        case '\\': s += '\\'; break;
                        default: fail(std::string("unknown escape \\") + e);
                    }
                } else {
                    s += d;
                }
            }
            out.push_back({TK::Str, s, 0, line});
            continue;
        }
        bool matched = false;
        for (const char* const* op = kTwoCharOps; *op; ++op) {
            if (i + 1 < n && src[i] == (*op)[0] && src[i + 1] == (*op)[1]) {
                out.push_back({TK::Op, *op, 0, line});
                i += 2;
                matched = true;
                break;
            }
        }
        if (matched) continue;
        if (std::strchr(kOneCharOps, c)) {
            out.push_back({TK::Op, std::string(1, c), 0, line});
            ++i;
            continue;
        }
        fail(std::string("unexpected character '") + c + "'");
    }
    out.push_back({TK::End, "", 0, line});
    return out;
}

}  // namespace

// ---------------------------------------------------------------- AST

enum class NK {
    Block, Let, Assign, ExprStmt, If, While, For, Return, Break, Continue, FnDecl, Import,
    Num, Str, Bool, Nil, Ident, Binary, Unary, And, Or, Call, Index, Member, ArrayLit, MapLit, Range
};

using NodeP = std::shared_ptr<Node>;

struct Node {
    NK kind = NK::Block;
    int line = 0;
    std::string s;  // name, operator, string literal, or import path
    double n = 0;   // numeric literal, or bool value (0/1)
    mutable int id = -1;  // for a name: its number (see Interp::Impl::idOf), found on first use
    mutable int op = -1;  // for an operator or a compound assignment: its Op, found on first use
    std::vector<NodeP> c;
    FuncPtr fn;
};

// ---------------------------------------------------------------- parser

class Parser {
public:
    Parser(std::vector<Token> tokens, std::string file) : toks(std::move(tokens)), file(std::move(file)) {}

    NodeP program() {
        auto blk = mk(NK::Block, 1);
        while (peek().kind != TK::End) blk->c.push_back(statement());
        return blk;
    }

private:
    std::vector<Token> toks;
    std::string file;
    size_t pos = 0;

    const Token& peek(size_t ahead = 0) const { return toks[std::min(pos + ahead, toks.size() - 1)]; }

    const Token& advance() {
        const Token& t = toks[pos];
        if (pos + 1 < toks.size()) ++pos;
        return t;
    }

    bool isOp(const char* s) const { return peek().kind == TK::Op && peek().text == s; }
    bool isKw(const char* s) const { return peek().kind == TK::Ident && peek().text == s; }

    [[noreturn]] void fail(const std::string& msg) const {
        throw Error(file + ":" + std::to_string(peek().line) + ": " + msg);
    }

    void expectOp(const char* s) {
        if (!isOp(s)) fail(std::string("expected '") + s + "' but found '" + peek().text + "'");
        advance();
    }

    std::string expectIdent() {
        if (peek().kind != TK::Ident || isReserved(peek().text)) fail("expected a name, found '" + peek().text + "'");
        return advance().text;
    }

    void eatSemi() {
        if (isOp(";")) advance();
    }

    static NodeP mk(NK kind, int line) {
        auto n = std::make_shared<Node>();
        n->kind = kind;
        n->line = line;
        return n;
    }

    static NodeP bin(NK kind, const std::string& op, NodeP l, NodeP r, int line) {
        auto n = mk(kind, line);
        n->s = op;
        n->c = {std::move(l), std::move(r)};
        return n;
    }

    NodeP statement() {
        int line = peek().line;
        if (isKw("let")) {
            advance();
            auto n = mk(NK::Let, line);
            n->s = expectIdent();
            if (isOp("=")) {
                advance();
                n->c.push_back(expr());
            }
            eatSemi();
            return n;
        }
        if (isKw("fn")) {
            advance();
            auto n = mk(NK::FnDecl, line);
            auto f = std::make_shared<FuncDef>();
            f->name = expectIdent();
            f->file = file;
            expectOp("(");
            while (!isOp(")")) {
                f->params.push_back(expectIdent());
                if (isOp(",")) advance();
                else break;
            }
            expectOp(")");
            f->body = block();
            n->s = f->name;
            n->fn = f;
            return n;
        }
        if (isKw("if")) return ifStatement();
        if (isKw("while")) {
            advance();
            auto n = mk(NK::While, line);
            n->c.push_back(expr());
            n->c.push_back(block());
            return n;
        }
        if (isKw("for")) {
            advance();
            auto n = mk(NK::For, line);
            n->s = expectIdent();
            if (!isKw("in")) fail("expected 'in' after loop variable");
            advance();
            n->c.push_back(expr());
            n->c.push_back(block());
            return n;
        }
        if (isKw("return")) {
            advance();
            auto n = mk(NK::Return, line);
            if (!isOp("}") && !isOp(";") && peek().kind != TK::End) n->c.push_back(expr());
            eatSemi();
            return n;
        }
        if (isKw("break")) {
            advance();
            eatSemi();
            return mk(NK::Break, line);
        }
        if (isKw("continue")) {
            advance();
            eatSemi();
            return mk(NK::Continue, line);
        }
        if (isKw("import")) {
            advance();
            if (peek().kind != TK::Str) fail("import expects a string path");
            auto n = mk(NK::Import, line);
            n->s = advance().text;
            eatSemi();
            return n;
        }

        NodeP e = expr();
        if (peek().kind == TK::Op && (peek().text == "=" || peek().text == "+=" || peek().text == "-=" ||
                                      peek().text == "*=" || peek().text == "/=")) {
            std::string op = advance().text;
            if (e->kind != NK::Ident && e->kind != NK::Index && e->kind != NK::Member) {
                fail("invalid assignment target");
            }
            auto n = mk(NK::Assign, line);
            n->s = op;
            n->c = {e, expr()};
            eatSemi();
            return n;
        }
        auto n = mk(NK::ExprStmt, line);
        n->c.push_back(e);
        eatSemi();
        return n;
    }

    NodeP ifStatement() {
        auto n = mk(NK::If, peek().line);
        advance();  // 'if' or 'else if'
        n->c.push_back(expr());
        n->c.push_back(block());
        if (isKw("else")) {
            advance();
            if (isKw("if")) n->c.push_back(ifStatement());
            else n->c.push_back(block());
        }
        return n;
    }

    NodeP block() {
        auto n = mk(NK::Block, peek().line);
        expectOp("{");
        while (!isOp("}")) {
            if (peek().kind == TK::End) fail("missing '}'");
            n->c.push_back(statement());
        }
        advance();
        return n;
    }

    NodeP expr() { return orExpr(); }

    NodeP orExpr() {
        NodeP l = andExpr();
        while (isOp("||")) {
            int line = advance().line;
            NodeP r = andExpr();
            auto n = bin(NK::Or, "||", l, r, line);
            l = n;
        }
        return l;
    }

    NodeP andExpr() {
        NodeP l = equality();
        while (isOp("&&")) {
            int line = advance().line;
            NodeP r = equality();
            l = bin(NK::And, "&&", l, r, line);
        }
        return l;
    }

    NodeP equality() {
        NodeP l = comparison();
        while (isOp("==") || isOp("!=")) {
            std::string op = peek().text;
            int line = advance().line;
            NodeP r = comparison();
            l = bin(NK::Binary, op, l, r, line);
        }
        return l;
    }

    NodeP comparison() {
        NodeP l = range();
        while (isOp("<") || isOp("<=") || isOp(">") || isOp(">=")) {
            std::string op = peek().text;
            int line = advance().line;
            NodeP r = range();
            l = bin(NK::Binary, op, l, r, line);
        }
        return l;
    }

    NodeP range() {
        NodeP l = additive();
        if (isOp("..")) {
            int line = advance().line;
            NodeP r = additive();
            return bin(NK::Range, "..", l, r, line);
        }
        return l;
    }

    NodeP additive() {
        NodeP l = multiplicative();
        while (isOp("+") || isOp("-")) {
            std::string op = peek().text;
            int line = advance().line;
            NodeP r = multiplicative();
            l = bin(NK::Binary, op, l, r, line);
        }
        return l;
    }

    NodeP multiplicative() {
        NodeP l = unary();
        while (isOp("*") || isOp("/") || isOp("%")) {
            std::string op = peek().text;
            int line = advance().line;
            NodeP r = unary();
            l = bin(NK::Binary, op, l, r, line);
        }
        return l;
    }

    NodeP unary() {
        if (isOp("-") || isOp("!")) {
            std::string op = peek().text;
            int line = advance().line;
            auto n = mk(NK::Unary, line);
            n->s = op;
            n->c.push_back(unary());
            return n;
        }
        return postfix();
    }

    NodeP postfix() {
        NodeP e = primary();
        while (true) {
            if (isOp("(")) {
                int line = advance().line;
                auto n = mk(NK::Call, line);
                n->c.push_back(e);
                while (!isOp(")")) {
                    n->c.push_back(expr());
                    if (isOp(",")) advance();
                    else break;
                }
                expectOp(")");
                e = n;
            } else if (isOp("[")) {
                int line = advance().line;
                auto n = mk(NK::Index, line);
                NodeP key = expr();
                n->c = {e, key};
                expectOp("]");
                e = n;
            } else if (isOp(".")) {
                int line = advance().line;
                auto n = mk(NK::Member, line);
                n->c.push_back(e);
                n->s = expectIdent();
                e = n;
            } else {
                break;
            }
        }
        return e;
    }

    NodeP primary() {
        const Token& t = peek();
        int line = t.line;
        if (t.kind == TK::Num) {
            advance();
            auto n = mk(NK::Num, line);
            n->n = t.num;
            return n;
        }
        if (t.kind == TK::Str) {
            advance();
            auto n = mk(NK::Str, line);
            n->s = t.text;
            return n;
        }
        if (t.kind == TK::Ident) {
            if (t.text == "true" || t.text == "false") {
                advance();
                auto n = mk(NK::Bool, line);
                n->n = (t.text == "true") ? 1 : 0;
                return n;
            }
            if (t.text == "nil") {
                advance();
                return mk(NK::Nil, line);
            }
            if (isReserved(t.text)) fail("unexpected keyword '" + t.text + "'");
            advance();
            auto n = mk(NK::Ident, line);
            n->s = t.text;
            return n;
        }
        if (isOp("(")) {
            advance();
            NodeP e = expr();
            expectOp(")");
            return e;
        }
        if (isOp("[")) {
            advance();
            auto n = mk(NK::ArrayLit, line);
            while (!isOp("]")) {
                n->c.push_back(expr());
                if (isOp(",")) advance();
                else break;
            }
            expectOp("]");
            return n;
        }
        if (isOp("{")) {
            advance();
            auto n = mk(NK::MapLit, line);
            while (!isOp("}")) {
                NodeP key;
                if (peek().kind == TK::Ident && !isReserved(peek().text)) {
                    key = mk(NK::Str, peek().line);
                    key->s = advance().text;
                } else if (peek().kind == TK::Str) {
                    key = mk(NK::Str, peek().line);
                    key->s = advance().text;
                } else {
                    fail("map keys must be names or strings");
                }
                expectOp(":");
                n->c.push_back(key);
                n->c.push_back(expr());
                if (isOp(",")) advance();
                else break;
            }
            expectOp("}");
            return n;
        }
        fail("unexpected token '" + t.text + "'");
    }
};

// ---------------------------------------------------------------- Value

bool Value::asBool() const {
    if (auto p = std::get_if<bool>(&v)) return *p;
    throw std::runtime_error("expected bool, got " + typeName());
}

double Value::asNum() const {
    if (auto p = std::get_if<double>(&v)) return *p;
    throw std::runtime_error("expected number, got " + typeName());
}

const std::string& Value::asStr() const {
    if (auto p = std::get_if<std::string>(&v)) return *p;
    throw std::runtime_error("expected string, got " + typeName());
}

ArrayPtr Value::asArr() const {
    if (auto p = std::get_if<ArrayPtr>(&v)) return *p;
    throw std::runtime_error("expected array, got " + typeName());
}

MapPtr Value::asMap() const {
    if (auto p = std::get_if<MapPtr>(&v)) return *p;
    throw std::runtime_error("expected map, got " + typeName());
}

bool Value::truthy() const {
    if (isNil()) return false;
    if (auto b = std::get_if<bool>(&v)) return *b;
    if (auto d = std::get_if<double>(&v)) return *d != 0;
    if (auto s = std::get_if<std::string>(&v)) return !s->empty();
    return true;
}

std::string Value::toString() const {
    if (isNil()) return "nil";
    if (isBool()) return asBool() ? "true" : "false";
    if (isNum()) return formatNum(asNum());
    if (isStr()) return asStr();
    if (isArr()) {
        std::string out = "[";
        bool first = true;
        for (const Value& item : *asArr()) {
            if (!first) out += ", ";
            first = false;
            out += item.toString();
        }
        return out + "]";
    }
    if (isMap()) {
        std::vector<std::string> keys;
        for (const auto& kv : *asMap()) keys.push_back(kv.first);
        std::sort(keys.begin(), keys.end());
        std::string out = "{";
        bool first = true;
        for (const auto& k : keys) {
            if (!first) out += ", ";
            first = false;
            out += k + ": " + (*asMap()).at(k).toString();
        }
        return out + "}";
    }
    if (auto f = std::get_if<FuncPtr>(&v)) return "<fn " + (*f)->name + ">";
    return "<native " + std::get<NativePtr>(v)->name + ">";
}

std::string Value::typeName() const {
    if (isNil()) return "nil";
    if (isBool()) return "bool";
    if (isNum()) return "number";
    if (isStr()) return "string";
    if (isArr()) return "array";
    if (isMap()) return "map";
    if (std::holds_alternative<FuncPtr>(v)) return "function";
    return "native";
}

// ---------------------------------------------------------------- interpreter

enum class Flow { Normal, Break, Continue, Return };

struct Interp::Impl {
    // Every variable name gets a number the first time it is seen, so finding a variable compares numbers instead of
    // hashing its name in every scope on the way out.
    std::unordered_map<std::string, int> ids;

    // A block's variables. Blocks hold few, so a list is faster than a map.
    struct Scope {
        std::vector<std::pair<int, Value>> vars;
        Value* find(int id) {
            for (auto& var : vars) {
                if (var.first == id) return &var.second;
            }
            return nullptr;
        }
        void set(int id, Value v) {
            if (Value* p = find(id)) {
                *p = std::move(v);
            } else {
                vars.emplace_back(id, std::move(v));
            }
        }
    };

    std::vector<std::optional<Value>> globals;  // by name number; empty for a name that isn't a global
    // Block scopes. The running function's are scopes[base] up to scopes[top - 1], and there are none at top level
    // (top == base). The ones from `top` on are kept, empty, for the next block or call, so that entering a block or
    // calling a function doesn't allocate memory: a game calls thousands of functions in every frame, and allocating is
    // slow on the PS4.
    std::vector<Scope> scopes;
    size_t base = 0;
    size_t top = 0;
    // Argument lists, kept for the next call for the same reason.
    std::vector<std::vector<Value>> argLists;
    std::unordered_set<std::string> loaded;
    std::vector<std::string> dirs;
    // The file of the running code, for error messages: the running function's FuncDef::file, or the name of the
    // script being run. Both live while that code runs.
    const std::string noFile = "<none>";
    const std::string* file = &noFile;
    int depth = 0;
    Value ret;

    Impl() {
        defineBuiltins();
    }

    [[noreturn]] void fail(int line, const std::string& msg) const {
        throw Error(*file + ":" + std::to_string(line) + ": " + msg);
    }

    // Starts a block scope in the running function, and ends the innermost one. An ended scope keeps its memory.
    void pushScope() {
        if (top == scopes.size()) scopes.emplace_back();
        ++top;
    }
    void popScope() {
        scopes[--top].vars.clear();
    }
    // A block scope for as long as this lives, also when an error is thrown.
    struct BlockScope {
        Impl& s;
        explicit BlockScope(Impl& s) : s(s) { s.pushScope(); }
        ~BlockScope() { s.popScope(); }
    };

    // An argument list from those kept, given back empty when this goes.
    struct ArgList {
        Impl& s;
        std::vector<Value> v;
        explicit ArgList(Impl& s) : s(s) {
            if (!s.argLists.empty()) {
                v = std::move(s.argLists.back());
                s.argLists.pop_back();
            }
        }
        ~ArgList() {
            v.clear();
            try {
                s.argLists.push_back(std::move(v));
            } catch (...) {
                // Out of memory: the list is simply not kept.
            }
        }
    };

    int idOf(const std::string& name) {
        auto [it, added] = ids.emplace(name, static_cast<int>(ids.size()));
        if (added) globals.emplace_back();
        return it->second;
    }
    int idOf(const Node& n) {
        if (n.id < 0) n.id = idOf(n.s);
        return n.id;
    }

    // The global with this name, or nullptr. Never adds a name.
    const Value* findGlobal(const std::string& name) const {
        auto it = ids.find(name);
        if (it == ids.end() || !globals[it->second]) return nullptr;
        return &*globals[it->second];
    }

    void addNative(const std::string& name, NativeFn fn) {
        globals[idOf(name)] = Value(std::make_shared<NativeFunc>(NativeFunc{name, std::move(fn)}));
    }

    Value* findVar(int id) {
        for (size_t i = top; i > base; --i) {
            if (Value* p = scopes[i - 1].find(id)) return p;
        }
        return globals[id] ? &*globals[id] : nullptr;
    }

    double numOf(const Value& v, const Node& at) const {
        if (!v.isNum()) fail(at.line, "expected number, got " + v.typeName());
        return v.asNum();
    }

    size_t indexOf(const Value& key, const Node& at, size_t size) const {
        if (!key.isNum()) fail(at.line, "array index must be a number");
        double d = key.asNum();
        if (d < 0 || d >= static_cast<double>(size) || d != std::floor(d)) {
            fail(at.line, "index " + key.toString() + " out of range (size " + std::to_string(size) + ")");
        }
        return static_cast<size_t>(d);
    }

    std::string keyOf(const Value& key, const Node& at) const {
        if (key.isStr()) return key.asStr();
        if (key.isNum()) return key.toString();
        fail(at.line, "map key must be a string or number");
    }

    // Binary operators, as numbers, so running one doesn't compare its text.
    enum Op { kEq, kNe, kAdd, kSub, kMul, kDiv, kMod, kLt, kLe, kGt, kGe, kUnknown };

    static int opNamed(const std::string& name) {
        static const char* const names[] = {"==", "!=", "+", "-", "*", "/", "%", "<", "<=", ">", ">="};
        for (int i = 0; i < kUnknown; ++i) {
            if (name == names[i]) return i;
        }
        return kUnknown;
    }

    // The operator of a Binary node, or of a compound assignment such as "+=" (its first character).
    static int opOf(const Node& n) {
        if (n.op < 0) n.op = opNamed(n.kind == NK::Assign ? n.s.substr(0, 1) : n.s);
        return n.op;
    }

    Value binary(const Node& at, const Value& l, const Value& r, int op) const {
        if (op == kEq) return equals(l, r);
        if (op == kNe) return !equals(l, r);
        if (op == kAdd) {
            if (l.isNum() && r.isNum()) return l.asNum() + r.asNum();
            if (l.isStr() || r.isStr()) return l.toString() + r.toString();
            fail(at.line, "cannot add " + l.typeName() + " and " + r.typeName());
        }
        if (op == kLt || op == kLe || op == kGt || op == kGe) {
            int cmp = 0;
            if (l.isStr() && r.isStr()) {
                cmp = l.asStr().compare(r.asStr());
            } else if (l.isNum() && r.isNum()) {
                cmp = l.asNum() < r.asNum() ? -1 : (l.asNum() > r.asNum() ? 1 : 0);
            } else {
                fail(at.line, "cannot compare " + l.typeName() + " and " + r.typeName());
            }
            if (op == kLt) return cmp < 0;
            if (op == kLe) return cmp <= 0;
            if (op == kGt) return cmp > 0;
            return cmp >= 0;
        }
        double a = numOf(l, at);
        double b = numOf(r, at);
        if (op == kSub) return a - b;
        if (op == kMul) return a * b;
        if (op == kDiv || op == kMod) {
            if (b == 0) fail(at.line, "division by zero");
            return op == kDiv ? a / b : std::fmod(a, b);
        }
        fail(at.line, "unknown operator " + at.s);
    }

    Value eval(const Node& n) {
        switch (n.kind) {
            case NK::Num: return n.n;
            case NK::Str: return n.s;
            case NK::Bool: return n.n != 0;
            case NK::Nil: return Value();
            case NK::Ident: {
                Value* p = findVar(idOf(n));
                if (!p) fail(n.line, "undefined name '" + n.s + "'");
                return *p;
            }
            case NK::Binary: {
                Value l = eval(*n.c[0]);
                Value r = eval(*n.c[1]);
                return binary(n, l, r, opOf(n));
            }
            case NK::And: {
                if (!eval(*n.c[0]).truthy()) return false;
                return eval(*n.c[1]).truthy();
            }
            case NK::Or: {
                if (eval(*n.c[0]).truthy()) return true;
                return eval(*n.c[1]).truthy();
            }
            case NK::Unary: {
                Value v = eval(*n.c[0]);
                if (n.s == "!") return !v.truthy();
                return -numOf(v, n);
            }
            case NK::Call: {
                Value callee = eval(*n.c[0]);
                ArgList args(*this);
                for (size_t i = 1; i < n.c.size(); ++i) args.v.push_back(eval(*n.c[i]));
                if (!callee.isCallable()) fail(n.line, "not a function (" + callee.typeName() + ")");
                return callValue(callee, args.v, n.line);
            }
            case NK::Index: {
                Value obj = eval(*n.c[0]);
                Value key = eval(*n.c[1]);
                if (obj.isArr()) {
                    ArrayPtr a = obj.asArr();
                    return (*a)[indexOf(key, n, a->size())];
                }
                if (obj.isMap()) {
                    MapPtr m = obj.asMap();
                    auto it = m->find(keyOf(key, n));
                    return it == m->end() ? Value() : it->second;
                }
                if (obj.isStr()) {
                    const std::string& s = obj.asStr();
                    return std::string(1, s[indexOf(key, n, s.size())]);
                }
                fail(n.line, "cannot index " + obj.typeName());
            }
            case NK::Member: {
                Value obj = eval(*n.c[0]);
                if (!obj.isMap()) fail(n.line, "cannot read field '" + n.s + "' of " + obj.typeName());
                auto m = obj.asMap();
                auto it = m->find(n.s);
                return it == m->end() ? Value() : it->second;
            }
            case NK::ArrayLit: {
                auto a = std::make_shared<Array>();
                for (const NodeP& item : n.c) a->push_back(eval(*item));
                return a;
            }
            case NK::MapLit: {
                auto m = std::make_shared<std::unordered_map<std::string, Value>>();
                for (size_t i = 0; i + 1 < n.c.size(); i += 2) (*m)[n.c[i]->s] = eval(*n.c[i + 1]);
                return m;
            }
            case NK::Range:
                fail(n.line, "a..b can only be used in 'for' loops");
            default:
                fail(n.line, "internal error: expression expected");
        }
    }

    Value callValue(const Value& f, std::vector<Value>& args, int line) {
        if (auto nat = std::get_if<NativePtr>(&f.v)) {
            try {
                return (*nat)->fn(args);
            } catch (const Error&) {
                throw;
            } catch (const std::exception& e) {
                fail(line, (*nat)->name + ": " + e.what());
            }
        }
        FuncPtr fn = std::get<FuncPtr>(f.v);
        if (args.size() != fn->params.size()) {
            fail(line, fn->name + " expects " + std::to_string(fn->params.size()) + " arguments, got " +
                           std::to_string(args.size()));
        }
        if (depth >= 200) fail(line, "call stack too deep");

        // Each call starts its own scopes above the caller's. Globals stay visible; caller locals do not.
        struct Frame {
            Impl& s;
            size_t savedBase;
            const std::string* savedFile;
            ~Frame() {
                s.popScope();
                s.base = savedBase;
                s.file = savedFile;
                --s.depth;
            }
        };
        pushScope();
        Frame frame{*this, base, file};
        base = top - 1;
        ++depth;
        if (fn->paramIds.size() != fn->params.size()) {
            fn->paramIds.clear();
            for (const std::string& param : fn->params) fn->paramIds.push_back(idOf(param));
        }
        // The arguments are the caller's to throw away, so they're moved, not copied.
        for (size_t i = 0; i < args.size(); ++i) scopes[base].set(fn->paramIds[i], std::move(args[i]));
        file = &fn->file;

        ret = Value();
        Flow flow = exec(*fn->body);
        if (flow == Flow::Return) {
            Value out = std::move(ret);
            ret = Value();
            return out;
        }
        return Value();
    }

    Flow execBlock(const Node& n) {
        BlockScope scope(*this);
        for (const NodeP& s : n.c) {
            Flow f = exec(*s);
            if (f != Flow::Normal) return f;
        }
        return Flow::Normal;
    }

    Flow execFor(const Node& n) {
        BlockScope scope(*this);
        // By number: the body's own blocks may move the scopes in memory.
        const size_t mine = top - 1;
        const Node& iter = *n.c[0];
        const Node& body = *n.c[1];

        const int var = idOf(n);
        auto runBody = [&](const Value& v) {
            scopes[mine].set(var, v);
            return exec(body);
        };

        if (iter.kind == NK::Range) {
            double from = numOf(eval(*iter.c[0]), iter);
            double to = numOf(eval(*iter.c[1]), iter);
            for (double i = from; i < to; i += 1) {
                Flow f = runBody(i);
                if (f == Flow::Break) break;
                if (f == Flow::Return) return f;
            }
            return Flow::Normal;
        }

        Value coll = eval(iter);
        if (coll.isArr()) {
            ArrayPtr arr = coll.asArr();
            for (size_t i = 0; i < arr->size(); ++i) {
                Flow f = runBody((*arr)[i]);
                if (f == Flow::Break) break;
                if (f == Flow::Return) return f;
            }
            return Flow::Normal;
        }
        if (coll.isMap()) {
            std::vector<std::string> keys;
            for (const auto& kv : *coll.asMap()) keys.push_back(kv.first);
            std::sort(keys.begin(), keys.end());
            for (const auto& k : keys) {
                Flow f = runBody(k);
                if (f == Flow::Break) break;
                if (f == Flow::Return) return f;
            }
            return Flow::Normal;
        }
        fail(n.line, "cannot loop over " + coll.typeName());
    }

    void assign(const Node& n) {
        const Node& target = *n.c[0];
        Value rhs = eval(*n.c[1]);
        const std::string& op = n.s;
        auto combine = [&](const Value& old) -> Value {
            if (op == "=") return rhs;
            return binary(n, old, rhs, opOf(n));
        };

        if (target.kind == NK::Ident) {
            Value* p = findVar(idOf(target));
            if (!p) fail(n.line, "assignment to undefined name '" + target.s + "' (use let)");
            *p = combine(*p);
        } else if (target.kind == NK::Index) {
            Value obj = eval(*target.c[0]);
            Value key = eval(*target.c[1]);
            if (obj.isArr()) {
                ArrayPtr arr = obj.asArr();
                size_t i = indexOf(key, target, arr->size());
                (*arr)[i] = combine((*arr)[i]);
            } else if (obj.isMap()) {
                MapPtr m = obj.asMap();
                Value& slot = (*m)[keyOf(key, target)];
                slot = combine(slot);
            } else {
                fail(n.line, "cannot assign into " + obj.typeName());
            }
        } else {
            Value obj = eval(*target.c[0]);
            if (!obj.isMap()) fail(n.line, "cannot set field '" + target.s + "' of " + obj.typeName());
            MapPtr m = obj.asMap();
            Value& slot = (*m)[target.s];
            slot = combine(slot);
        }
    }

    Flow exec(const Node& n) {
        switch (n.kind) {
            case NK::Block:
                return execBlock(n);
            case NK::Let: {
                Value v = n.c.empty() ? Value() : eval(*n.c[0]);
                if (top == base) globals[idOf(n)] = v;
                else scopes[top - 1].set(idOf(n), v);
                return Flow::Normal;
            }
            case NK::Assign:
                assign(n);
                return Flow::Normal;
            case NK::ExprStmt:
                eval(*n.c[0]);
                return Flow::Normal;
            case NK::If:
                if (eval(*n.c[0]).truthy()) return exec(*n.c[1]);
                if (n.c.size() > 2) return exec(*n.c[2]);
                return Flow::Normal;
            case NK::While:
                while (eval(*n.c[0]).truthy()) {
                    Flow f = exec(*n.c[1]);
                    if (f == Flow::Break) break;
                    if (f == Flow::Return) return f;
                }
                return Flow::Normal;
            case NK::For:
                return execFor(n);
            case NK::Return:
                ret = n.c.empty() ? Value() : eval(*n.c[0]);
                return Flow::Return;
            case NK::Break:
                return Flow::Break;
            case NK::Continue:
                return Flow::Continue;
            case NK::FnDecl:
                globals[idOf(n)] = Value(n.fn);
                return Flow::Normal;
            case NK::Import:
                importFile(n);
                return Flow::Normal;
            default:
                fail(n.line, "internal error: statement expected");
        }
    }

    void importFile(const Node& n) {
        std::string path = n.s;
        if (!path.empty() && path[0] != '/' && !dirs.empty()) path = dirs.back() + "/" + path;
        if (!std::ifstream(path)) fail(n.line, "cannot import '" + n.s + "'");
        loadFile(path);
    }

    void runScript(const std::string& src, const std::string& name) {
        struct Restore {
            Impl& s;
            const std::string* savedFile;
            ~Restore() {
                s.dirs.pop_back();
                s.file = savedFile;
            }
        };
        Restore restore{*this, file};
        file = &name;
        dirs.push_back(dirOf(name));

        NodeP prog = Parser(lex(src, name), name).program();
        // Functions are visible before the statements that call them, so define them first.
        for (const NodeP& s : prog->c) {
            if (s->kind == NK::FnDecl) exec(*s);
        }
        for (const NodeP& s : prog->c) {
            if (s->kind != NK::FnDecl) exec(*s);
        }
    }

    void loadFile(const std::string& path) {
        if (!loaded.insert(path).second) return;
        std::ifstream in(path);
        if (!in) throw Error("cannot open script '" + path + "'");
        std::stringstream ss;
        ss << in.rdbuf();
        runScript(ss.str(), path);
    }

    Value callGlobal(const std::string& name, std::vector<Value>& args) {
        const Value* g = findGlobal(name);
        if (!g || !g->isCallable()) return Value();
        Value f = *g;
        return callValue(f, args, 0);
    }

    void defineBuiltins() {
        auto need = [](const std::vector<Value>& a, size_t count, const char* name) {
            if (a.size() != count) {
                throw std::runtime_error(std::string(name) + " expects " + std::to_string(count) + " arguments");
            }
        };

        addNative("len", [need](std::vector<Value>& a) -> Value {
            need(a, 1, "len");
            if (a[0].isStr()) return static_cast<double>(a[0].asStr().size());
            if (a[0].isArr()) return static_cast<double>(a[0].asArr()->size());
            if (a[0].isMap()) return static_cast<double>(a[0].asMap()->size());
            throw std::runtime_error("len expects a string, array or map");
        });
        addNative("push", [need](std::vector<Value>& a) -> Value {
            need(a, 2, "push");
            a[0].asArr()->push_back(a[1]);
            return Value();
        });
        addNative("pop", [need](std::vector<Value>& a) -> Value {
            need(a, 1, "pop");
            ArrayPtr arr = a[0].asArr();
            if (arr->empty()) return Value();
            Value last = arr->back();
            arr->pop_back();
            return last;
        });
        addNative("remove_at", [need](std::vector<Value>& a) -> Value {
            need(a, 2, "remove_at");
            ArrayPtr arr = a[0].asArr();
            double i = a[1].asNum();
            if (i < 0 || i >= static_cast<double>(arr->size())) throw std::runtime_error("index out of range");
            arr->erase(arr->begin() + static_cast<long>(i));
            return Value();
        });
        addNative("has", [need](std::vector<Value>& a) -> Value {
            need(a, 2, "has");
            return a[0].asMap()->count(a[1].asStr()) > 0;
        });
        addNative("keys", [need](std::vector<Value>& a) -> Value {
            need(a, 1, "keys");
            std::vector<std::string> names;
            for (const auto& kv : *a[0].asMap()) names.push_back(kv.first);
            std::sort(names.begin(), names.end());
            auto out = std::make_shared<Array>();
            for (const auto& k : names) out->push_back(k);
            return out;
        });
        addNative("del", [need](std::vector<Value>& a) -> Value {
            need(a, 2, "del");
            a[0].asMap()->erase(a[1].asStr());
            return Value();
        });
        addNative("split", [need](std::vector<Value>& a) -> Value {
            need(a, 2, "split");
            const std::string& s = a[0].asStr();
            const std::string& sep = a[1].asStr();
            if (sep.empty()) throw std::runtime_error("split needs a non-empty separator");
            auto out = std::make_shared<Array>();
            size_t start = 0;
            while (true) {
                size_t at = s.find(sep, start);
                if (at == std::string::npos) {
                    out->push_back(s.substr(start));
                    break;
                }
                out->push_back(s.substr(start, at - start));
                start = at + sep.size();
            }
            return out;
        });
        addNative("str", [need](std::vector<Value>& a) -> Value {
            need(a, 1, "str");
            return a[0].toString();
        });
        addNative("num", [need](std::vector<Value>& a) -> Value {
            need(a, 1, "num");
            if (a[0].isNum()) return a[0];
            const std::string& s = a[0].asStr();
            try {
                size_t used = 0;
                double d = std::stod(s, &used);
                if (used == s.size()) return d;
            } catch (const std::exception&) {
            }
            return Value();
        });
        addNative("type", [need](std::vector<Value>& a) -> Value {
            need(a, 1, "type");
            return a[0].typeName();
        });
        addNative("print", [](std::vector<Value>& a) -> Value {
            for (size_t i = 0; i < a.size(); ++i) {
                if (i) std::cout << ' ';
                std::cout << a[i].toString();
            }
            std::cout << '\n';
            return Value();
        });

        auto math1 = [&](const char* name, double (*f)(double)) {
            addNative(name, [need, f, name](std::vector<Value>& a) -> Value {
                need(a, 1, name);
                return f(a[0].asNum());
            });
        };
        math1("floor", [](double x) { return std::floor(x); });
        math1("ceil", [](double x) { return std::ceil(x); });
        math1("abs", [](double x) { return std::fabs(x); });
        math1("sqrt", [](double x) { return std::sqrt(x); });
        math1("sin", [](double x) { return std::sin(x); });
        math1("cos", [](double x) { return std::cos(x); });

        addNative("min", [need](std::vector<Value>& a) -> Value {
            need(a, 2, "min");
            return std::min(a[0].asNum(), a[1].asNum());
        });
        addNative("max", [need](std::vector<Value>& a) -> Value {
            need(a, 2, "max");
            return std::max(a[0].asNum(), a[1].asNum());
        });
        addNative("pow", [need](std::vector<Value>& a) -> Value {
            need(a, 2, "pow");
            return std::pow(a[0].asNum(), a[1].asNum());
        });
        addNative("clamp", [need](std::vector<Value>& a) -> Value {
            need(a, 3, "clamp");
            return std::min(std::max(a[0].asNum(), a[1].asNum()), a[2].asNum());
        });
    }
};

// ---------------------------------------------------------------- public API

Interp::Interp() : impl(std::make_unique<Impl>()) {}

Interp::~Interp() = default;

void Interp::defineNative(const std::string& name, NativeFn fn) {
    impl->addNative(name, std::move(fn));
}

void Interp::loadFile(const std::string& path) {
    impl->loadFile(path);
}

void Interp::runSource(const std::string& source, const std::string& name) {
    impl->runScript(source, name);
}

Value Interp::callGlobal(const std::string& name, std::vector<Value> args) {
    return impl->callGlobal(name, args);
}

bool Interp::hasGlobal(const std::string& name) const {
    return impl->findGlobal(name) != nullptr;
}

Value Interp::getGlobal(const std::string& name) const {
    const Value* g = impl->findGlobal(name);
    return g ? *g : Value();
}

void Interp::setGlobal(const std::string& name, Value value) {
    impl->globals[impl->idOf(name)] = std::move(value);
}

}  // namespace va
