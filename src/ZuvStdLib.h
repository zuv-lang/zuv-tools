#ifndef ZUV_STDLIB_H
#define ZUV_STDLIB_H

#include <string>
#include <vector>

enum class StdSymbolKind {
    Module,
    Function,
    Method,
    Property,
    Constant,
    Attribute
};

struct StdSymbol {
    std::string name;
    StdSymbolKind kind = StdSymbolKind::Function;
    std::string signature;
    std::string detail;
    std::string documentation;
    std::string returnType;
};

struct StdModule {
    std::string name;       // e.g. "str", "arr", "fs", "os"
    std::string importPath; // e.g. "std/str", "std/net", "os/signal"
    std::string summary;
    std::vector<StdSymbol> members;
};

class StdLib {
public:
    static const std::vector<StdModule>& modules();
    static const std::vector<StdSymbol>& stringMethods();
    static const std::vector<StdSymbol>& arrayMethods();
    static const std::vector<StdSymbol>& statFields();
    static const std::vector<StdSymbol>& builtins();
    static const std::vector<StdSymbol>& attributes();
    static const std::vector<StdSymbol>& keywords();

    static bool isStdModule(const std::string& nameOrPath);
    static const StdModule* findModule(const std::string& nameOrPath);
    static const StdSymbol* findMember(const std::string& moduleName, const std::string& memberName);
    static const StdSymbol* findBuiltin(const std::string& name);
    static const StdSymbol* findKeyword(const std::string& name);
    static const StdSymbol* findAttribute(const std::string& name);
};

#endif // ZUV_STDLIB_H
