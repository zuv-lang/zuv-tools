#ifndef ZUV_MODULE_RESOLVER_H
#define ZUV_MODULE_RESOLVER_H

#include "DocumentStore.h"
#include "SymbolTable.h"

#include <string>
#include <unordered_map>
#include <vector>

struct ResolvedImportTarget {
    bool found = false;
    bool isStd = false;
    std::string uri;
    std::string filePath;
    std::string stdModuleName;
};

struct ResolvedExternalSymbol {
    bool found = false;
    bool isPrivateError = false; // true if symbol exists in target file but is lowercase (unexported)
    std::string targetUri;
    Symbol symbol;
};

class ModuleResolver {
public:
    void setWorkspaceRoots(const std::vector<std::string>& rootUrisOrPaths);
    const std::vector<std::string>& workspaceRoots() const { return workspaceRoots_; }

    void invalidateUri(const std::string& uri);

    ResolvedImportTarget resolveImport(const std::string& fromUri, const ImportDecl& decl) const;
    ResolvedExternalSymbol resolveImportedSymbol(
        const std::string& fromUri,
        const SymbolTable& fromTable,
        const std::string& symbolName,
        const DocumentStore& openDocs
    ) const;

    const SymbolTable* loadModuleTable(const std::string& uriOrPath, const DocumentStore& openDocs) const;
    std::vector<std::string> listWorkspaceModules(const std::string& fromUri) const;

    static std::string uriToFilePath(const std::string& uri);
    static std::string filePathToUri(const std::string& filePath);

private:
    std::vector<std::string> workspaceRoots_;
    mutable std::unordered_map<std::string, SymbolTable> diskCache_;

    std::string resolveLocalPath(const std::string& fromUri, const std::string& importPath) const;
};

#endif // ZUV_MODULE_RESOLVER_H
