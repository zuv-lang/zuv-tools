#include "ModuleResolver.h"
#include "ZuvStdLib.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_set>

namespace fs = std::filesystem;

namespace {

int hexValue(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return 10 + (ch - 'a');
    if (ch >= 'A' && ch <= 'F') return 10 + (ch - 'A');
    return -1;
}

std::string percentDecode(const std::string& input) {
    std::string out;
    out.reserve(input.size());
    for (size_t i = 0; i < input.size(); ++i) {
        if (input[i] == '%' && i + 2 < input.size()) {
            const int hi = hexValue(input[i + 1]);
            const int lo = hexValue(input[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.push_back(input[i]);
    }
    return out;
}

std::string percentEncodePath(const std::string& path) {
    static const char* kHex = "0123456789ABCDEF";
    std::string out;
    out.reserve(path.size() + 8);
    for (unsigned char ch : path) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' ||
            ch == '.' || ch == '~' || ch == '/' || ch == ':') {
            out.push_back(static_cast<char>(ch));
        } else {
            out.push_back('%');
            out.push_back(kHex[(ch >> 4) & 0x0F]);
            out.push_back(kHex[ch & 0x0F]);
        }
    }
    return out;
}

bool readFileText(const fs::path& path, std::string& out) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) return false;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    out = oss.str();
    return true;
}

bool fileExistsRegular(const fs::path& p) {
    std::error_code ec;
    return fs::exists(p, ec) && fs::is_regular_file(p, ec);
}

std::string normalizeSlashes(std::string s) {
    std::replace(s.begin(), s.end(), '\\', '/');
    return s;
}

} // namespace

std::string ModuleResolver::uriToFilePath(const std::string& uri) {
    if (uri.rfind("file://", 0) != 0) {
        return uri;
    }
    std::string rest = percentDecode(uri.substr(7));
#ifdef _WIN32
    // file:///D:/foo/bar.zv -> D:/foo/bar.zv
    if (rest.size() >= 3 && rest[0] == '/' &&
        std::isalpha(static_cast<unsigned char>(rest[1])) && rest[2] == ':') {
        rest = rest.substr(1);
    }
#endif
    return rest;
}

std::string ModuleResolver::filePathToUri(const std::string& filePath) {
    std::string norm = normalizeSlashes(filePath);
    if (norm.rfind("file://", 0) == 0) {
        return norm;
    }
    if (!norm.empty() && norm[0] != '/') {
        // Windows drive path like D:/foo/bar.zv
        return "file:///" + percentEncodePath(norm);
    }
    return "file://" + percentEncodePath(norm);
}

void ModuleResolver::setWorkspaceRoots(const std::vector<std::string>& rootUrisOrPaths) {
    workspaceRoots_.clear();
    for (const auto& r : rootUrisOrPaths) {
        if (r.empty()) continue;
        workspaceRoots_.push_back(uriToFilePath(r));
    }
    diskCache_.clear();
}

void ModuleResolver::invalidateUri(const std::string& uri) {
    diskCache_.erase(uri);
    const std::string fp = normalizeSlashes(uriToFilePath(uri));
    diskCache_.erase(filePathToUri(fp));
}

std::string ModuleResolver::resolveLocalPath(const std::string& fromUri, const std::string& importPath) const {
    if (importPath.empty()) return "";

    std::vector<fs::path> candidates;
    const fs::path rawImport(importPath);

    auto pushCandidate = [&](const fs::path& base) {
        fs::path full = base.lexically_normal();
        candidates.push_back(full);
        if (full.extension() != ".zv") {
            fs::path withExt = full;
            withExt += ".zv";
            candidates.push_back(withExt);
        }
    };

    if (rawImport.is_absolute()) {
        pushCandidate(rawImport);
    } else {
        // 1. Relative to current file's directory
        const std::string fromPathStr = uriToFilePath(fromUri);
        if (!fromPathStr.empty()) {
            const fs::path fromDir = fs::path(fromPathStr).parent_path();
            if (!fromDir.empty()) {
                pushCandidate(fromDir / rawImport);
                // Also handle repo-root style paths like `tests/my_helper` when editing inside `tests/`
                if (!fromDir.parent_path().empty()) {
                    pushCandidate(fromDir.parent_path() / rawImport);
                }
            }
        }
        // 2. Relative to each configured workspace root
        for (const std::string& root : workspaceRoots_) {
            pushCandidate(fs::path(root) / rawImport);
        }
    }

    for (const fs::path& cand : candidates) {
        if (fileExistsRegular(cand)) {
            std::error_code ec;
            const fs::path canon = fs::weakly_canonical(cand, ec);
            return normalizeSlashes((ec ? cand : canon).string());
        }
    }
    return "";
}

ResolvedImportTarget ModuleResolver::resolveImport(const std::string& fromUri, const ImportDecl& decl) const {
    ResolvedImportTarget target;
    if (decl.isStd) {
        const StdModule* mod = StdLib::findModule(decl.fromPath);
        if (mod) {
            target.found = true;
            target.isStd = true;
            target.stdModuleName = mod->name;
            return target;
        }
        if (!decl.symbols.empty() && StdLib::isStdModule(decl.symbols[0])) {
            target.found = true;
            target.isStd = true;
            target.stdModuleName = decl.symbols[0];
            return target;
        }
    }

    const std::string resolved = resolveLocalPath(fromUri, decl.fromPath);
    if (!resolved.empty()) {
        target.found = true;
        target.isStd = false;
        target.filePath = resolved;
        target.uri = filePathToUri(resolved);
    }
    return target;
}

const SymbolTable* ModuleResolver::loadModuleTable(const std::string& uriOrPath, const DocumentStore& openDocs) const {
    const std::string uri = (uriOrPath.rfind("file://", 0) == 0) ? uriOrPath : filePathToUri(uriOrPath);
    if (const Document* live = openDocs.get(uri)) {
        diskCache_[uri] = SymbolExtractor::extract(live->uri, live->text);
        return &diskCache_[uri];
    }

    auto cached = diskCache_.find(uri);
    if (cached != diskCache_.end()) {
        return &cached->second;
    }

    const std::string filePath = uriToFilePath(uri);
    std::string text;
    if (!readFileText(fs::path(filePath), text)) {
        return nullptr;
    }
    diskCache_[uri] = SymbolExtractor::extract(uri, text);
    return &diskCache_[uri];
}

ResolvedExternalSymbol ModuleResolver::resolveImportedSymbol(
    const std::string& fromUri,
    const SymbolTable& fromTable,
    const std::string& symbolName,
    const DocumentStore& openDocs
) const {
    ResolvedExternalSymbol result;
    for (const ImportDecl& decl : fromTable.imports) {
        if (decl.isStd) continue;
        if (decl.isSelective) {
            if (std::find(decl.symbols.begin(), decl.symbols.end(), symbolName) == decl.symbols.end()) {
                continue;
            }
        }
        const ResolvedImportTarget target = resolveImport(fromUri, decl);
        if (!target.found || target.isStd) continue;

        const SymbolTable* modTable = loadModuleTable(target.uri, openDocs);
        if (!modTable) continue;

        const Symbol* sym = modTable->findTopLevel(symbolName);
        if (!sym) continue;

        result.found = true;
        result.targetUri = target.uri;
        result.symbol = *sym;
        result.isPrivateError = !SymbolTable::isExportedName(sym->name);
        return result;
    }
    return result;
}

std::vector<std::string> ModuleResolver::listWorkspaceModules(const std::string& fromUri) const {
    std::vector<std::string> results;
    std::unordered_set<std::string> seen;

    std::vector<fs::path> roots;
    for (const auto& r : workspaceRoots_) {
        roots.emplace_back(r);
    }
    if (roots.empty()) {
        const std::string fp = uriToFilePath(fromUri);
        if (!fp.empty()) {
            roots.push_back(fs::path(fp).parent_path());
        }
    }

    const std::string currentPath = normalizeSlashes(uriToFilePath(fromUri));
    size_t scanned = 0;
    constexpr size_t kMaxFiles = 500;

    for (const fs::path& root : roots) {
        std::error_code ec;
        if (!fs::exists(root, ec) || !fs::is_directory(root, ec)) continue;
        for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
             it != end && scanned < kMaxFiles; it.increment(ec)) {
            if (ec) continue;
            const fs::path p = it->path();
            const std::string name = p.filename().string();
            if (it->is_directory(ec) &&
                (name == ".git" || name == "node_modules" || name == "build" || name == "out" || name == "dist")) {
                it.disable_recursion_pending();
                continue;
            }
            if (!it->is_regular_file(ec) || p.extension() != ".zv") continue;
            ++scanned;
            const std::string absNorm = normalizeSlashes(p.string());
            if (absNorm == currentPath) continue;
            fs::path rel = fs::relative(p, root, ec);
            if (!ec) {
                rel.replace_extension("");
                const std::string relStr = normalizeSlashes(rel.string());
                if (seen.insert(relStr).second) {
                    results.push_back(relStr);
                }
            }
        }
    }

    std::sort(results.begin(), results.end());
    return results;
}
