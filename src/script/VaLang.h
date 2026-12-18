#pragma once

#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>

// VaLang: a small dynamically typed scripting language used for all game logic.
// See docs/VALANG.md for the language reference.
namespace va {

struct Value;
struct FuncDef;
struct Node;
struct NativeFunc;

using Array = std::vector<Value>;
using ArrayPtr = std::shared_ptr<Array>;
using MapPtr = std::shared_ptr<std::unordered_map<std::string, Value>>;
using FuncPtr = std::shared_ptr<FuncDef>;
using NativePtr = std::shared_ptr<NativeFunc>;

struct Value {
    // Order matters only for index lookups below: nil, bool, number, string, array, map, function, native.
    std::variant<std::monostate, bool, double, std::string, ArrayPtr, MapPtr, FuncPtr, NativePtr> v;

    Value() = default;
    Value(bool b) : v(b) {}
    Value(double d) : v(d) {}
    Value(int i) : v(static_cast<double>(i)) {}
    Value(const char* s) : v(std::string(s)) {}
    Value(std::string s) : v(std::move(s)) {}
    Value(ArrayPtr a) : v(std::move(a)) {}
    Value(MapPtr m) : v(std::move(m)) {}
    Value(FuncPtr f) : v(std::move(f)) {}
    Value(NativePtr n) : v(std::move(n)) {}

    bool isNil() const { return std::holds_alternative<std::monostate>(v); }
    bool isBool() const { return std::holds_alternative<bool>(v); }
    bool isNum() const { return std::holds_alternative<double>(v); }
    bool isStr() const { return std::holds_alternative<std::string>(v); }
    bool isArr() const { return std::holds_alternative<ArrayPtr>(v); }
    bool isMap() const { return std::holds_alternative<MapPtr>(v); }
    bool isCallable() const { return std::holds_alternative<FuncPtr>(v) || std::holds_alternative<NativePtr>(v); }

    bool asBool() const;
    double asNum() const;
    const std::string& asStr() const;
    ArrayPtr asArr() const;
    MapPtr asMap() const;
    bool truthy() const;
    std::string toString() const;
    std::string typeName() const;
};

using NativeFn = std::function<Value(std::vector<Value>& args)>;

struct NativeFunc {
    std::string name;
    NativeFn fn;
};

struct FuncDef {
    std::string name;
    std::vector<std::string> params;
    std::vector<int> paramIds;  // the params' name numbers, filled in by the interpreter on the first call
    std::shared_ptr<Node> body;
    std::string file;
};

// Thrown for both syntax and runtime errors. Message is "file:line: text".
class Error : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class Interp {
public:
    Interp();
    ~Interp();

    // Registers a host function callable from scripts as `name(...)`.
    void defineNative(const std::string& name, NativeFn fn);

    // Loads and runs a script file. Imports inside it resolve relative to its directory.
    // Throws va::Error on failure.
    void loadFile(const std::string& path);

    // Runs source text directly (used by tests). `name` appears in error messages.
    void runSource(const std::string& source, const std::string& name = "<string>");

    // Calls a global function by name if it exists. Returns nil if missing.
    // Throws va::Error if the call fails.
    Value callGlobal(const std::string& name, std::vector<Value> args = {});

    bool hasGlobal(const std::string& name) const;
    Value getGlobal(const std::string& name) const;
    void setGlobal(const std::string& name, Value value);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

}  // namespace va
