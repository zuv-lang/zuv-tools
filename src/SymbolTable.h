#ifndef ZUV_SYMBOL_TABLE_H
#define ZUV_SYMBOL_TABLE_H

#include "Lexer.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

enum class SymbolKind {
    Function,
    Method,
    Variable,
    Constant,
    Parameter,
    Object,
    Field,
    Enum,
    EnumMember,
    TypeAlias,
    Macro,
    ExternFunction
};

struct SymbolParam {
    std::string name;
    std::string type;
    bool isOptional = false;
    bool isRest = false;
    std::string defaultValue;
};

struct Symbol {
    std::string name;
    SymbolKind kind = SymbolKind::Variable;
    std::string uri;
    uint32_t line = 0;
    uint32_t col = 0;
    uint32_t length = 0;
    size_t declOffset = 0;

    int scopeId = 0;
    std::string type;        // declared or inferred type (e.g. "str", "num", "arr", "User", "stat")
    std::string returnType;  // for functions/methods
    std::string ownerType;   // for object fields/methods/enum members
    std::string docComment;
    std::vector<std::string> typeParams;
    std::vector<SymbolParam> params;

    bool isExported = false; // Go-style uppercase capitalization
    bool isConst = false;    // UPPER_CASE without explicit `let`
    bool isExplicitLet = false;
    bool isAsync = false;
};

struct ImportDecl {
    std::vector<std::string> symbols; // empty for whole-module `imp arr`
    std::string fromPath;             // e.g. "std/net", "tests/my_helper", or module name for `imp arr`
    bool isSelective = false;         // true for `imp A, B frm path`
    bool isStd = false;
    uint32_t line = 0;
    uint32_t col = 0;
    uint32_t length = 0;
};

struct Scope {
    int id = 0;
    int parentId = -1;
    std::string kind; // "global", "function", "object", "enum", "block"
    std::string ownerName;
    size_t startOffset = 0;
    size_t endOffset = 0;
    std::vector<size_t> symbolIndices;
};

struct SymbolTable {
    std::string uri;
    std::vector<Scope> scopes;
    std::vector<Symbol> symbols;
    std::vector<ImportDecl> imports;
    std::unordered_map<std::string, std::string> globalFields; // glb.<field> -> inferred type

    static bool isExportedName(const std::string& name);
    static bool isUpperCaseConstantName(const std::string& name);

    int scopeAt(size_t byteOffset) const;
    const Symbol* resolveAt(const std::string& name, size_t byteOffset) const;
    std::vector<const Symbol*> visibleSymbolsAt(size_t byteOffset) const;
    std::vector<const Symbol*> exportedSymbols() const;
    std::vector<const Symbol*> membersOfType(const std::string& typeName) const;
    const Symbol* findTopLevel(const std::string& name) const;
    std::string inferredTypeOf(const std::string& name, size_t byteOffset) const;
};

class SymbolExtractor {
public:
    static SymbolTable extract(const std::string& uri, const std::string& source);
    static SymbolTable extractFromTokens(const std::string& uri, const std::vector<Token>& tokens);
};

#endif // ZUV_SYMBOL_TABLE_H
