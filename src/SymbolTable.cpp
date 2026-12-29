#include "SymbolTable.h"
#include "ZuvStdLib.h"

#include <algorithm>
#include <cctype>
#include <unordered_set>

namespace {

bool isIdentToken(const Token& tok) {
    return tok.kind == TokenKind::Identifier;
}

bool isNameToken(const Token& tok) {
    return tok.kind == TokenKind::Identifier ||
           tok.kind == TokenKind::TypeKeyword ||
           tok.kind == TokenKind::Keyword ||
           tok.kind == TokenKind::ConstantLiteral;
}

bool isOp(const Token& tok, const char* op) {
    return (tok.kind == TokenKind::Operator || tok.kind == TokenKind::Punctuation) &&
           tok.lexeme == op;
}

bool isKw(const Token& tok, const char* kw) {
    return tok.kind == TokenKind::Keyword && tok.lexeme == kw;
}

std::string stripQuotes(const std::string& s) {
    if (s.size() >= 2 &&
        ((s.front() == '"' && s.back() == '"') ||
         (s.front() == '\'' && s.back() == '\''))) {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

std::string cleanCommentText(const Token& tok) {
    if (tok.kind == TokenKind::LineComment && tok.lexeme.size() >= 2) {
        std::string s = tok.lexeme.substr(2);
        size_t start = 0;
        while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '/')) {
            ++start;
        }
        return s.substr(start);
    }
    if (tok.kind == TokenKind::BlockComment && tok.lexeme.size() >= 4) {
        std::string s = tok.lexeme.substr(2, tok.lexeme.size() - 4);
        size_t start = 0;
        while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '*')) {
            ++start;
        }
        while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
            s.pop_back();
        }
        return start < s.size() ? s.substr(start) : "";
    }
    return "";
}

std::string joinTokensCompact(const std::vector<Token>& tokens, size_t start, size_t end) {
    std::string out;
    for (size_t i = start; i < end; ++i) {
        if (tokens[i].kind == TokenKind::Newline ||
            tokens[i].kind == TokenKind::LineComment ||
            tokens[i].kind == TokenKind::BlockComment ||
            tokens[i].kind == TokenKind::EndOfFile) {
            continue;
        }
        if (!out.empty()) {
            const std::string& cur = tokens[i].lexeme;
            const bool noSpaceBefore = (cur == "," || cur == ")" || cur == "]" || cur == ">" || cur == ":");
            const bool noSpaceAfter = (out.back() == '(' || out.back() == '[' || out.back() == '<' || out.back() == '*');
            if (!noSpaceBefore && !noSpaceAfter) {
                out.push_back(' ');
            }
        }
        out += tokens[i].lexeme;
    }
    return out;
}

class Extractor {
public:
    Extractor(const std::string& uri, const std::vector<Token>& rawTokens)
        : rawTokens_(rawTokens) {
        table_.uri = uri;
        Scope global;
        global.id = 0;
        global.parentId = -1;
        global.kind = "global";
        global.startOffset = 0;
        global.endOffset = rawTokens.empty() ? 0 : rawTokens.back().offset + rawTokens.back().byteLength;
        table_.scopes.push_back(std::move(global));
        scopeStack_.push_back(0);
    }

    SymbolTable run() {
        size_t i = 0;
        while (i < rawTokens_.size() && rawTokens_[i].kind != TokenKind::EndOfFile) {
            const Token& tok = rawTokens_[i];

            // Capture adjacent comments as doc comment for the next declaration
            if (tok.kind == TokenKind::LineComment || tok.kind == TokenKind::BlockComment) {
                const std::string cleaned = cleanCommentText(tok);
                if (!cleaned.empty()) {
                    if (!pendingDoc_.empty()) pendingDoc_ += "\n";
                    pendingDoc_ += cleaned;
                    pendingDocLine_ = tok.line;
                }
                ++i;
                continue;
            }
            if (tok.kind == TokenKind::Newline || isOp(tok, ";")) {
                if (tok.kind == TokenKind::Newline && !pendingDoc_.empty() && tok.line > pendingDocLine_ + 1) {
                    pendingDoc_.clear();
                }
                ++i;
                continue;
            }
            if (tok.kind == TokenKind::Attribute) {
                const std::string attrName = tok.lexeme;
                ++i;
                if (i < rawTokens_.size() && isOp(rawTokens_[i], "(")) {
                    i = skipBalanced(i, "(", ")");
                }
                if (attrName == "@st") {
                    pendingAsync_ = true;
                }
                continue;
            }

            // Track closing braces for scopes
            if (isOp(tok, "}")) {
                popScope(tok.offset + tok.byteLength);
                pendingDoc_.clear();
                pendingAsync_ = false;
                ++i;
                continue;
            }
            // Destructuring assignment: `{ a, b } = expr`
            if (isOp(tok, "{")) {
                const size_t closeIdx = findMatching(i, "{", "}");
                if (closeIdx < rawTokens_.size() && closeIdx + 1 < rawTokens_.size() &&
                    isOp(rawTokens_[closeIdx + 1], "=")) {
                    for (size_t k = i + 1; k < closeIdx; ++k) {
                        if (isIdentToken(rawTokens_[k])) {
                            if (k + 1 < closeIdx && isOp(rawTokens_[k + 1], ":")) {
                                ++k; // skip key, bind value ident if any
                                continue;
                            }
                            addVarSymbol(rawTokens_[k], false, "");
                        }
                    }
                    i = skipToStatementEnd(closeIdx + 2);
                    pendingDoc_.clear();
                    pendingAsync_ = false;
                    continue;
                }
                pushScope("block", "", tok.offset);
                pendingDoc_.clear();
                ++i;
                continue;
            }

            // Clear stale doc comment if gap > 1 line
            if (!pendingDoc_.empty() && tok.line > pendingDocLine_ + 1) {
                pendingDoc_.clear();
            }

            // 1. Imports: `imp ...`
            if (isKw(tok, "imp")) {
                i = parseImport(i);
                pendingDoc_.clear();
                pendingAsync_ = false;
                continue;
            }

            // 2. Object declaration: `obj Name { ... }`
            if (isKw(tok, "obj")) {
                i = parseObjectDecl(i);
                pendingDoc_.clear();
                pendingAsync_ = false;
                continue;
            }

            // 3. Enum declaration: `enum Name { ... }`
            if (isKw(tok, "enum")) {
                i = parseEnumDecl(i);
                pendingDoc_.clear();
                pendingAsync_ = false;
                continue;
            }

            // 4. Type alias: `typ Name = ...` / `type Name = ...`
            if ((isKw(tok, "typ") || isKw(tok, "type")) &&
                i + 2 < rawTokens_.size() &&
                isIdentToken(rawTokens_[i + 1]) &&
                isOp(rawTokens_[i + 2], "=")) {
                i = parseTypeAlias(i);
                pendingDoc_.clear();
                pendingAsync_ = false;
                continue;
            }

            // 5. Macro declaration: `macro name a, b { ... }`
            if (isKw(tok, "macro")) {
                i = parseMacroDecl(i);
                pendingDoc_.clear();
                pendingAsync_ = false;
                continue;
            }

            // 6. Extern / pub extern declarations
            if (isKw(tok, "pub") && i + 1 < rawTokens_.size() && isKw(rawTokens_[i + 1], "extern")) {
                i = parseExternDecl(i + 1, true);
                pendingDoc_.clear();
                pendingAsync_ = false;
                continue;
            }
            if (isKw(tok, "extern")) {
                i = parseExternDecl(i, false);
                pendingDoc_.clear();
                pendingAsync_ = false;
                continue;
            }

            // 7. Async / worker functions: `asc name ... {`, `ascST name ... {`, `wrk name {`
            if (isKw(tok, "asc") || isKw(tok, "ascST") || isKw(tok, "wrk")) {
                const bool isAsync = isKw(tok, "asc") || isKw(tok, "ascST");
                size_t next = i + 1;
                if (next < rawTokens_.size() && isIdentToken(rawTokens_[next])) {
                    i = parseFunctionDecl(next, isAsync, "", false);
                    pendingDoc_.clear();
                    pendingAsync_ = false;
                    continue;
                }
            }

            // 8. Members inside an object body
            if (currentScope().kind == "object" && isIdentToken(tok)) {
                i = parseObjectMember(i);
                pendingDoc_.clear();
                pendingAsync_ = false;
                continue;
            }

            // 9. Inside extern block: `Name a: num :: num`
            if (currentScope().kind == "extern" && isIdentToken(tok)) {
                i = parseExternEntry(i, false);
                pendingDoc_.clear();
                pendingAsync_ = false;
                continue;
            }

            // 10. External object method attachment: `User.bumpAge a: num { ... }` or `User.sayBye = sayBye`
            if (isIdentToken(tok) && !tok.lexeme.empty() &&
                std::isupper(static_cast<unsigned char>(tok.lexeme[0])) &&
                i + 2 < rawTokens_.size() && isOp(rawTokens_[i + 1], ".") &&
                isIdentToken(rawTokens_[i + 2])) {
                if (tok.lexeme == "glb") {
                    i = parseGlobalFieldAssign(i);
                    pendingDoc_.clear();
                    pendingAsync_ = false;
                    continue;
                }
                const size_t methodIdx = i + 2;
                if (looksLikeFuncStart(methodIdx, false)) {
                    i = parseFunctionDecl(methodIdx, pendingAsync_, tok.lexeme, true);
                    pendingDoc_.clear();
                    pendingAsync_ = false;
                    continue;
                }
                if (methodIdx + 1 < rawTokens_.size() && isOp(rawTokens_[methodIdx + 1], "=")) {
                    Symbol sym;
                    sym.name = rawTokens_[methodIdx].lexeme;
                    sym.kind = SymbolKind::Method;
                    sym.uri = table_.uri;
                    sym.line = rawTokens_[methodIdx].line;
                    sym.col = rawTokens_[methodIdx].col;
                    sym.length = rawTokens_[methodIdx].length;
                    sym.declOffset = rawTokens_[methodIdx].offset;
                    sym.ownerType = tok.lexeme;
                    sym.docComment = pendingDoc_;
                    sym.isExported = SymbolTable::isExportedName(sym.name);
                    addSymbol(std::move(sym));
                    i = skipToStatementEnd(methodIdx + 2);
                    pendingDoc_.clear();
                    pendingAsync_ = false;
                    continue;
                }
            }

            // 11. `glb.field = expr`
            if (isIdentToken(tok) && tok.lexeme == "glb" &&
                i + 2 < rawTokens_.size() && isOp(rawTokens_[i + 1], ".") &&
                isIdentToken(rawTokens_[i + 2])) {
                i = parseGlobalFieldAssign(i);
                pendingDoc_.clear();
                pendingAsync_ = false;
                continue;
            }

            // 12. Explicit `let` variable declaration (including `let MUTABLE_BLOCK = 30`)
            if (isKw(tok, "let") && i + 1 < rawTokens_.size() && isIdentToken(rawTokens_[i + 1])) {
                i = parseVarDecl(i + 1, /*explicitLet=*/true);
                pendingDoc_.clear();
                pendingAsync_ = false;
                continue;
            }

            // 13. Array destructuring assignment: `[x, y] = expr`
            if (isOp(tok, "[")) {
                const size_t closeIdx = findMatching(i, "[", "]");
                if (closeIdx < rawTokens_.size() && closeIdx + 1 < rawTokens_.size() &&
                    isOp(rawTokens_[closeIdx + 1], "=")) {
                    for (size_t k = i + 1; k < closeIdx; ++k) {
                        if (isIdentToken(rawTokens_[k])) {
                            addVarSymbol(rawTokens_[k], false, "");
                        }
                    }
                    i = skipToStatementEnd(closeIdx + 2);
                    pendingDoc_.clear();
                    pendingAsync_ = false;
                    continue;
                }
            }

            // 14. Function / arrow declarations at statement start
            if (isIdentToken(tok) && looksLikeFuncStart(i, true)) {
                i = parseFunctionDecl(i, pendingAsync_, "", false);
                pendingDoc_.clear();
                pendingAsync_ = false;
                continue;
            }

            // 15. `fr x = ...`, `fr item[, idx] of arr`, `fr key[, val] in obj`
            if (isKw(tok, "fr")) {
                i = parseForHeader(i);
                pendingDoc_.clear();
                pendingAsync_ = false;
                continue;
            }

            // 16. `cth ex {`
            if (isKw(tok, "cth") && i + 1 < rawTokens_.size() && isIdentToken(rawTokens_[i + 1])) {
                const Token& exTok = rawTokens_[i + 1];
                size_t next = i + 2;
                if (next < rawTokens_.size() && isOp(rawTokens_[next], "{")) {
                    pushScope("block", "", rawTokens_[next].offset);
                    addVarSymbol(exTok, false, "any");
                    i = next + 1;
                    pendingDoc_.clear();
                    continue;
                }
            }

            // 17. Direct variable assignment, multi-return `q, r = ...`, or typed var `a: i8 = 42`
            if (isIdentToken(tok)) {
                // Multi-return: `q, r = expr`
                if (i + 3 < rawTokens_.size() && isOp(rawTokens_[i + 1], ",") &&
                    isIdentToken(rawTokens_[i + 2])) {
                    size_t scan = i + 2;
                    std::vector<Token> bound = { tok, rawTokens_[i + 2] };
                    while (scan + 2 < rawTokens_.size() && isOp(rawTokens_[scan + 1], ",") &&
                           isIdentToken(rawTokens_[scan + 2])) {
                        bound.push_back(rawTokens_[scan + 2]);
                        scan += 2;
                    }
                    if (scan + 1 < rawTokens_.size() && isOp(rawTokens_[scan + 1], "=")) {
                        for (const Token& bt : bound) {
                            addVarSymbol(bt, false, "");
                        }
                        i = skipToStatementEnd(scan + 2);
                        pendingDoc_.clear();
                        pendingAsync_ = false;
                        continue;
                    }
                }

                // Typed var: `a: i8 = 42` or `vNum: num` (not a label followed by `=>`)
                if (i + 1 < rawTokens_.size() && isOp(rawTokens_[i + 1], ":")) {
                    i = parseVarDecl(i, /*explicitLet=*/false);
                    pendingDoc_.clear();
                    pendingAsync_ = false;
                    continue;
                }

                // Assignment: `x = expr` (also detects `doubleFn = x => x * 2` as function!)
                if (i + 1 < rawTokens_.size() && isOp(rawTokens_[i + 1], "=")) {
                    const size_t rhsStart = i + 2;
                    if (isArrowRhs(rhsStart)) {
                        Symbol fnSym;
                        fnSym.name = tok.lexeme;
                        fnSym.kind = SymbolKind::Function;
                        fnSym.uri = table_.uri;
                        fnSym.line = tok.line;
                        fnSym.col = tok.col;
                        fnSym.length = tok.length;
                        fnSym.declOffset = tok.offset;
                        fnSym.docComment = pendingDoc_;
                        fnSym.isExported = SymbolTable::isExportedName(tok.lexeme);
                        fnSym.isAsync = pendingAsync_;
                        fnSym.params = parseArrowRhsParams(rhsStart);
                        addSymbol(std::move(fnSym));
                        i = advancePastArrowOrStatement(rhsStart);
                    } else {
                        i = parseVarDecl(i, /*explicitLet=*/false);
                    }
                    pendingDoc_.clear();
                    pendingAsync_ = false;
                    continue;
                }
            }

            pendingDoc_.clear();
            pendingAsync_ = false;
            ++i;
        }

        // Close any unclosed scopes at EOF
        const size_t eofOffset = rawTokens_.empty() ? 0 : rawTokens_.back().offset;
        while (scopeStack_.size() > 1) {
            popScope(eofOffset);
        }

        return std::move(table_);
    }

private:
    const std::vector<Token>& rawTokens_;
    SymbolTable table_;
    std::vector<int> scopeStack_;
    std::string pendingDoc_;
    uint32_t pendingDocLine_ = 0;
    bool pendingAsync_ = false;

    Scope& currentScope() {
        return table_.scopes[static_cast<size_t>(scopeStack_.back())];
    }

    int pushScope(const std::string& kind, const std::string& ownerName, size_t startOffset) {
        Scope s;
        s.id = static_cast<int>(table_.scopes.size());
        s.parentId = scopeStack_.back();
        s.kind = kind;
        s.ownerName = ownerName;
        s.startOffset = startOffset;
        s.endOffset = rawTokens_.empty() ? startOffset : rawTokens_.back().offset + rawTokens_.back().byteLength;
        table_.scopes.push_back(std::move(s));
        scopeStack_.push_back(static_cast<int>(table_.scopes.size() - 1));
        return scopeStack_.back();
    }

    void popScope(size_t endOffset) {
        if (scopeStack_.size() <= 1) return;
        table_.scopes[static_cast<size_t>(scopeStack_.back())].endOffset = endOffset;
        scopeStack_.pop_back();
    }

    void addSymbol(Symbol sym) {
        sym.scopeId = scopeStack_.back();
        const size_t idx = table_.symbols.size();
        table_.symbols.push_back(std::move(sym));
        table_.scopes[static_cast<size_t>(scopeStack_.back())].symbolIndices.push_back(idx);
    }

    void addVarSymbol(const Token& tok, bool explicitLet, const std::string& type) {
        // Avoid duplicating variable symbol in the same scope if already declared
        const Scope& scope = currentScope();
        for (size_t idx : scope.symbolIndices) {
            const Symbol& existing = table_.symbols[idx];
            if (existing.name == tok.lexeme &&
                (existing.kind == SymbolKind::Variable ||
                 existing.kind == SymbolKind::Constant ||
                 existing.kind == SymbolKind::Parameter)) {
                if (existing.type.empty() && !type.empty()) {
                    table_.symbols[idx].type = type;
                }
                return;
            }
        }
        Symbol sym;
        sym.name = tok.lexeme;
        sym.isExplicitLet = explicitLet;
        sym.isConst = (!explicitLet && SymbolTable::isUpperCaseConstantName(tok.lexeme));
        sym.kind = sym.isConst ? SymbolKind::Constant : SymbolKind::Variable;
        sym.uri = table_.uri;
        sym.line = tok.line;
        sym.col = tok.col;
        sym.length = tok.length;
        sym.declOffset = tok.offset;
        sym.type = type;
        sym.docComment = pendingDoc_;
        sym.isExported = SymbolTable::isExportedName(tok.lexeme);
        addSymbol(std::move(sym));
    }

    size_t skipTriviaSameLine(size_t idx) const {
        while (idx < rawTokens_.size() &&
               (rawTokens_[idx].kind == TokenKind::LineComment ||
                rawTokens_[idx].kind == TokenKind::BlockComment)) {
            ++idx;
        }
        return idx;
    }

    size_t findMatching(size_t openIdx, const char* openTok, const char* closeTok) const {
        int depth = 0;
        for (size_t k = openIdx; k < rawTokens_.size() && rawTokens_[k].kind != TokenKind::EndOfFile; ++k) {
            if (isOp(rawTokens_[k], openTok)) ++depth;
            else if (isOp(rawTokens_[k], closeTok)) {
                --depth;
                if (depth == 0) return k;
            }
        }
        return rawTokens_.size();
    }

    size_t skipBalanced(size_t openIdx, const char* openTok, const char* closeTok) const {
        const size_t closeIdx = findMatching(openIdx, openTok, closeTok);
        return closeIdx < rawTokens_.size() ? closeIdx + 1 : rawTokens_.size();
    }

    size_t skipToStatementEnd(size_t idx) const {
        while (idx < rawTokens_.size()) {
            const Token& t = rawTokens_[idx];
            if (t.kind == TokenKind::EndOfFile || t.kind == TokenKind::Newline || isOp(t, ";")) {
                return idx;
            }
            if (isOp(t, "}")) {
                return idx;
            }
            if (isOp(t, "{")) {
                return idx; // let caller push block scope
            }
            ++idx;
        }
        return idx;
    }

    std::string inferExprType(size_t startIdx) const {
        size_t idx = skipTriviaSameLine(startIdx);
        if (idx >= rawTokens_.size()) return "";
        const Token& t = rawTokens_[idx];

        if (t.kind == TokenKind::String || t.kind == TokenKind::TemplateChunk) return "str";
        if (t.kind == TokenKind::Number) return "num";
        if (t.kind == TokenKind::ConstantLiteral) {
            if (t.lexeme == "true" || t.lexeme == "false") return "bool";
            return t.lexeme;
        }
        if (t.kind == TokenKind::TypeKeyword) {
            if (t.lexeme == "BigInt") return "bigint";
            if (t.lexeme == "sym") return "sym";
        }
        if (isOp(t, "[")) return "arr";
        if (isOp(t, "{")) return "obj";
        if (isKw(t, "new") && idx + 1 < rawTokens_.size() &&
            (isIdentToken(rawTokens_[idx + 1]) || rawTokens_[idx + 1].kind == TokenKind::TypeKeyword)) {
            return rawTokens_[idx + 1].lexeme;
        }
        if (isIdentToken(t)) {
            if (t.lexeme == "stat") return "stat";
            if (t.lexeme == "rF" || t.lexeme == "rAt" || t.lexeme == "rStrm" ||
                t.lexeme == "realP" || t.lexeme == "rLink" || t.lexeme == "mkTmp" ||
                t.lexeme == "cwd" || t.lexeme == "sh" || t.lexeme == "toStr") return "str";
            if (t.lexeme == "opnDir" || t.lexeme == "args") return "arr";
            if (t.lexeme == "fE" || t.lexeme == "acc") return "bool";
            if (t.lexeme == "nw" || t.lexeme == "unx" || t.lexeme == "mono" ||
                t.lexeme == "len" || t.lexeme == "cap" || t.lexeme == "pid" || t.lexeme == "ppid") return "num";
            if (idx + 2 < rawTokens_.size() && isOp(rawTokens_[idx + 1], ".") && isIdentToken(rawTokens_[idx + 2])) {
                if (t.lexeme == "fs" && (rawTokens_[idx + 2].lexeme == "wFAsync" || rawTokens_[idx + 2].lexeme == "rFAsync")) {
                    return "Prm";
                }
                if (t.lexeme == "str") return "str";
                if (const StdSymbol* m = StdLib::findMember(t.lexeme, rawTokens_[idx + 2].lexeme)) {
                    return m->returnType;
                }
            }
            if (idx + 1 < rawTokens_.size() && isOp(rawTokens_[idx + 1], "{") &&
                !t.lexeme.empty() && std::isupper(static_cast<unsigned char>(t.lexeme[0]))) {
                return t.lexeme;
            }
        }
        return "";
    }

    bool isArrowRhs(size_t idx) const {
        if (idx >= rawTokens_.size()) return false;
        if (isOp(rawTokens_[idx], "(")) {
            const size_t closeIdx = findMatching(idx, "(", ")");
            return closeIdx + 1 < rawTokens_.size() && isOp(rawTokens_[closeIdx + 1], "=>");
        }
        if (isOp(rawTokens_[idx], "...") && idx + 2 < rawTokens_.size() &&
            isIdentToken(rawTokens_[idx + 1]) && isOp(rawTokens_[idx + 2], "=>")) {
            return true;
        }
        if (isIdentToken(rawTokens_[idx]) && idx + 1 < rawTokens_.size() && isOp(rawTokens_[idx + 1], "=>")) {
            return true;
        }
        return false;
    }

    std::vector<SymbolParam> parseArrowRhsParams(size_t idx) const {
        std::vector<SymbolParam> params;
        if (isOp(rawTokens_[idx], "(")) {
            const size_t closeIdx = findMatching(idx, "(", ")");
            return parseParamSlice(idx + 1, closeIdx);
        }
        if (isOp(rawTokens_[idx], "...") && idx + 1 < rawTokens_.size() && isIdentToken(rawTokens_[idx + 1])) {
            SymbolParam p;
            p.name = rawTokens_[idx + 1].lexeme;
            p.isRest = true;
            params.push_back(std::move(p));
            return params;
        }
        if (isIdentToken(rawTokens_[idx])) {
            SymbolParam p;
            p.name = rawTokens_[idx].lexeme;
            params.push_back(std::move(p));
        }
        return params;
    }

    size_t advancePastArrowOrStatement(size_t idx) const {
        while (idx < rawTokens_.size() && rawTokens_[idx].kind != TokenKind::EndOfFile &&
               rawTokens_[idx].kind != TokenKind::Newline && !isOp(rawTokens_[idx], ";")) {
            if (isOp(rawTokens_[idx], "=>")) {
                if (idx + 1 < rawTokens_.size() && isOp(rawTokens_[idx + 1], "{")) {
                    return idx + 1;
                }
                return skipToStatementEnd(idx + 1);
            }
            ++idx;
        }
        return idx;
    }

    bool looksLikeFuncStart(size_t idx, bool checkLineStart) const {
        if (idx >= rawTokens_.size() || !isIdentToken(rawTokens_[idx])) return false;
        if (checkLineStart && idx > 0) {
            const Token& prev = rawTokens_[idx - 1];
            if (prev.kind != TokenKind::Newline && !isOp(prev, ";") &&
                !isOp(prev, "{") && !isOp(prev, "}") &&
                prev.kind != TokenKind::LineComment && prev.kind != TokenKind::BlockComment &&
                prev.kind != TokenKind::Attribute) {
                return false;
            }
        }

        size_t k = idx + 1;
        // Skip optional generic params <T, U>
        if (k < rawTokens_.size() && isOp(rawTokens_[k], "<")) {
            const size_t closeAngle = findMatching(k, "<", ">");
            if (closeAngle >= rawTokens_.size()) return false;
            k = closeAngle + 1;
        }

        // Parenthesized function: `name(a: num): num {`
        if (k < rawTokens_.size() && isOp(rawTokens_[k], "(")) {
            const size_t closeParen = findMatching(k, "(", ")");
            if (closeParen >= rawTokens_.size()) return false;
            size_t after = closeParen + 1;
            if (after < rawTokens_.size() && isOp(rawTokens_[after], ":")) {
                ++after;
                while (after < rawTokens_.size() && rawTokens_[after].kind != TokenKind::Newline &&
                       !isOp(rawTokens_[after], "{") && !isOp(rawTokens_[after], "=>")) {
                    ++after;
                }
            }
            return after < rawTokens_.size() && (isOp(rawTokens_[after], "{") || isOp(rawTokens_[after], "=>"));
        }

        // Parenthesis-free function or arrow on this line: must hit `{` (with no `=`) or `=>` (with no single `=`)
        bool sawInvalidAssign = false;
        while (k < rawTokens_.size() && rawTokens_[k].kind != TokenKind::EndOfFile &&
               rawTokens_[k].kind != TokenKind::Newline && !isOp(rawTokens_[k], ";")) {
            if (isOp(rawTokens_[k], "=>")) {
                // Distinguish arrow functions from bare enum switch arms (`Pending => {`)
                if (k == idx + 1 && !rawTokens_[idx].lexeme.empty() &&
                    std::isupper(static_cast<unsigned char>(rawTokens_[idx].lexeme[0]))) {
                    return false;
                }
                return !sawInvalidAssign;
            }
            if (isOp(rawTokens_[k], "{")) {
                return !sawInvalidAssign;
            }
            if (isOp(rawTokens_[k], "=")) {
                sawInvalidAssign = true;
            }
            if (isOp(rawTokens_[k], "==") || isOp(rawTokens_[k], "!=") ||
                isOp(rawTokens_[k], "<=") || isOp(rawTokens_[k], ">=")) {
                return false;
            }
            ++k;
        }
        return false;
    }

    std::vector<SymbolParam> parseParamSlice(size_t start, size_t end) const {
        std::vector<SymbolParam> params;
        size_t i = start;
        while (i < end) {
            if (rawTokens_[i].kind == TokenKind::Newline || isOp(rawTokens_[i], ",") ||
                rawTokens_[i].kind == TokenKind::LineComment || rawTokens_[i].kind == TokenKind::BlockComment) {
                ++i;
                continue;
            }

            SymbolParam param;
            if (isOp(rawTokens_[i], "...")) {
                param.isRest = true;
                ++i;
            }
            if (i >= end || !isNameToken(rawTokens_[i])) {
                ++i;
                continue;
            }
            param.name = rawTokens_[i].lexeme;
            ++i;

            if (i < end && isOp(rawTokens_[i], "?")) {
                param.isOptional = true;
                ++i;
            }
            if (i < end && isOp(rawTokens_[i], ":")) {
                ++i;
                const size_t typeStart = i;
                while (i < end && !isOp(rawTokens_[i], ",") && !isOp(rawTokens_[i], "=") &&
                       !isOp(rawTokens_[i], "::") && !isOp(rawTokens_[i], "{") &&
                       !isOp(rawTokens_[i], "=>") && rawTokens_[i].kind != TokenKind::Newline) {
                    ++i;
                }
                param.type = joinTokensCompact(rawTokens_, typeStart, i);
            }
            if (i < end && isOp(rawTokens_[i], "=")) {
                ++i;
                param.isOptional = true;
                const size_t defStart = i;
                while (i < end && !isOp(rawTokens_[i], ",") && !isOp(rawTokens_[i], "::") &&
                       !isOp(rawTokens_[i], "{") && !isOp(rawTokens_[i], "=>") &&
                       rawTokens_[i].kind != TokenKind::Newline) {
                    ++i;
                }
                param.defaultValue = joinTokensCompact(rawTokens_, defStart, i);
            }
            params.push_back(std::move(param));
        }
        return params;
    }

    size_t parseFunctionDecl(size_t nameIdx, bool isAsync, const std::string& ownerType, bool isMethod) {
        const Token& nameTok = rawTokens_[nameIdx];
        Symbol sym;
        sym.name = nameTok.lexeme;
        sym.kind = isMethod ? SymbolKind::Method : SymbolKind::Function;
        sym.uri = table_.uri;
        sym.line = nameTok.line;
        sym.col = nameTok.col;
        sym.length = nameTok.length;
        sym.declOffset = nameTok.offset;
        sym.ownerType = ownerType;
        sym.docComment = pendingDoc_;
        sym.isExported = SymbolTable::isExportedName(sym.name);
        sym.isAsync = isAsync;

        size_t i = nameIdx + 1;
        // Optional generic parameters <T, U>
        if (i < rawTokens_.size() && isOp(rawTokens_[i], "<")) {
            const size_t closeAngle = findMatching(i, "<", ">");
            if (closeAngle < rawTokens_.size()) {
                for (size_t g = i + 1; g < closeAngle; ++g) {
                    if (isIdentToken(rawTokens_[g])) {
                        sym.typeParams.push_back(rawTokens_[g].lexeme);
                    }
                }
                i = closeAngle + 1;
            }
        }

        // Parenthesized vs parenthesis-free params
        if (i < rawTokens_.size() && isOp(rawTokens_[i], "(")) {
            const size_t closeParen = findMatching(i, "(", ")");
            if (closeParen < rawTokens_.size()) {
                sym.params = parseParamSlice(i + 1, closeParen);
                i = closeParen + 1;
            }
            if (i < rawTokens_.size() && isOp(rawTokens_[i], ":")) {
                ++i;
                const size_t retStart = i;
                while (i < rawTokens_.size() && !isOp(rawTokens_[i], "{") &&
                       !isOp(rawTokens_[i], "=>") && rawTokens_[i].kind != TokenKind::Newline) {
                    ++i;
                }
                sym.returnType = joinTokensCompact(rawTokens_, retStart, i);
            }
        } else {
            const size_t paramStart = i;
            while (i < rawTokens_.size() && !isOp(rawTokens_[i], "::") &&
                   !isOp(rawTokens_[i], "{") && !isOp(rawTokens_[i], "=>") &&
                   rawTokens_[i].kind != TokenKind::Newline && rawTokens_[i].kind != TokenKind::EndOfFile) {
                ++i;
            }
            sym.params = parseParamSlice(paramStart, i);
            if (i < rawTokens_.size() && isOp(rawTokens_[i], "::")) {
                ++i;
                const size_t retStart = i;
                while (i < rawTokens_.size() && !isOp(rawTokens_[i], "{") &&
                       !isOp(rawTokens_[i], "=>") && rawTokens_[i].kind != TokenKind::Newline) {
                    ++i;
                }
                sym.returnType = joinTokensCompact(rawTokens_, retStart, i);
            }
        }

        const std::vector<SymbolParam> savedParams = sym.params;
        const std::vector<std::string> savedTypeParams = sym.typeParams;
        const std::string ownerFn = sym.name;
        addSymbol(std::move(sym));

        if (i < rawTokens_.size() && isOp(rawTokens_[i], "=>")) {
            ++i;
            if (i < rawTokens_.size() && isOp(rawTokens_[i], "{")) {
                pushScope("function", ownerFn, rawTokens_[i].offset);
                addFunctionParamsToScope(nameTok, savedParams, savedTypeParams);
                return i + 1;
            }
            // Single-expression arrow body: record params scoped to that line
            const size_t bodyEnd = skipToStatementEnd(i);
            if (bodyEnd > i) {
                pushScope("function", ownerFn, rawTokens_[i].offset);
                addFunctionParamsToScope(nameTok, savedParams, savedTypeParams);
                popScope(rawTokens_[bodyEnd - 1].offset + rawTokens_[bodyEnd - 1].byteLength);
            }
            return bodyEnd;
        }

        if (i < rawTokens_.size() && isOp(rawTokens_[i], "{")) {
            pushScope("function", ownerFn, rawTokens_[i].offset);
            addFunctionParamsToScope(nameTok, savedParams, savedTypeParams);
            return i + 1;
        }
        return i;
    }

    void addFunctionParamsToScope(
        const Token& fallbackTok,
        const std::vector<SymbolParam>& params,
        const std::vector<std::string>& typeParams
    ) {
        for (const auto& tp : typeParams) {
            Symbol s;
            s.name = tp;
            s.kind = SymbolKind::TypeAlias;
            s.uri = table_.uri;
            s.line = fallbackTok.line;
            s.col = fallbackTok.col;
            s.length = static_cast<uint32_t>(tp.size());
            s.declOffset = fallbackTok.offset;
            addSymbol(std::move(s));
        }
        for (const auto& p : params) {
            Symbol s;
            s.name = p.name;
            s.kind = SymbolKind::Parameter;
            s.uri = table_.uri;
            s.line = fallbackTok.line;
            s.col = fallbackTok.col;
            s.length = static_cast<uint32_t>(p.name.size());
            s.declOffset = fallbackTok.offset;
            s.type = p.isRest ? "arr" : p.type;
            addSymbol(std::move(s));
        }
    }

    size_t parseImport(size_t impIdx) {
        ImportDecl decl;
        decl.line = rawTokens_[impIdx].line;
        decl.col = rawTokens_[impIdx].col;
        decl.length = rawTokens_[impIdx].length;

        size_t i = impIdx + 1;
        std::vector<std::string> names;
        while (i < rawTokens_.size() && rawTokens_[i].kind != TokenKind::Newline &&
               rawTokens_[i].kind != TokenKind::EndOfFile && !isOp(rawTokens_[i], ";")) {
            if (isKw(rawTokens_[i], "frm")) {
                decl.isSelective = true;
                ++i;
                const size_t pathStart = i;
                while (i < rawTokens_.size() && rawTokens_[i].kind != TokenKind::Newline &&
                       rawTokens_[i].kind != TokenKind::EndOfFile && !isOp(rawTokens_[i], ";") &&
                       rawTokens_[i].kind != TokenKind::LineComment) {
                    ++i;
                }
                std::string rawPath;
                for (size_t p = pathStart; p < i; ++p) {
                    if (rawTokens_[p].kind == TokenKind::String) {
                        rawPath = stripQuotes(rawTokens_[p].lexeme);
                        break;
                    }
                    rawPath += rawTokens_[p].lexeme;
                }
                decl.fromPath = rawPath;
                break;
            }
            if (isIdentToken(rawTokens_[i]) || rawTokens_[i].kind == TokenKind::TypeKeyword) {
                names.push_back(rawTokens_[i].lexeme);
            }
            ++i;
        }

        if (decl.isSelective) {
            decl.symbols = std::move(names);
            decl.isStd = StdLib::isStdModule(decl.fromPath);
            if (!decl.isStd && !decl.symbols.empty() && decl.fromPath.find('/') == std::string::npos &&
                decl.fromPath.find('\\') == std::string::npos && decl.fromPath.find('.') == std::string::npos) {
                if (StdLib::isStdModule(decl.symbols[0])) {
                    decl.isStd = true;
                }
            }
        } else {
            decl.symbols = names;
            if (!names.empty()) {
                decl.fromPath = names[0];
                decl.isStd = StdLib::isStdModule(decl.fromPath);
            }
        }
        table_.imports.push_back(std::move(decl));
        return i;
    }

    size_t parseObjectDecl(size_t objIdx) {
        size_t i = objIdx + 1;
        if (i >= rawTokens_.size() || !isIdentToken(rawTokens_[i])) return i;
        const Token& nameTok = rawTokens_[i];
        Symbol sym;
        sym.name = nameTok.lexeme;
        sym.kind = SymbolKind::Object;
        sym.uri = table_.uri;
        sym.line = nameTok.line;
        sym.col = nameTok.col;
        sym.length = nameTok.length;
        sym.declOffset = nameTok.offset;
        sym.docComment = pendingDoc_;
        sym.isExported = SymbolTable::isExportedName(sym.name);
        addSymbol(std::move(sym));

        ++i;
        while (i < rawTokens_.size() && rawTokens_[i].kind == TokenKind::Newline) ++i;
        if (i < rawTokens_.size() && isOp(rawTokens_[i], "{")) {
            pushScope("object", nameTok.lexeme, rawTokens_[i].offset);
            return i + 1;
        }
        return i;
    }

    size_t parseObjectMember(size_t idx) {
        const std::string owner = currentScope().ownerName;
        const Token& nameTok = rawTokens_[idx];
        size_t i = idx + 1;

        // Shorthand method alias: `greet,` or `greet`
        if (i >= rawTokens_.size() || isOp(rawTokens_[i], ",") ||
            rawTokens_[i].kind == TokenKind::Newline || isOp(rawTokens_[i], "}")) {
            Symbol sym;
            sym.name = nameTok.lexeme;
            sym.kind = SymbolKind::Field;
            sym.uri = table_.uri;
            sym.line = nameTok.line;
            sym.col = nameTok.col;
            sym.length = nameTok.length;
            sym.declOffset = nameTok.offset;
            sym.ownerType = owner;
            sym.isExported = SymbolTable::isExportedName(sym.name);
            addSymbol(std::move(sym));
            return (i < rawTokens_.size() && isOp(rawTokens_[i], ",")) ? i + 1 : i;
        }

        if (!isOp(rawTokens_[i], ":")) {
            return i;
        }
        ++i; // consume ':'

        // Check if member is a method (`fullLabel: ::str => { ... }`, `create: n, a => { ... }`)
        bool isMethod = false;
        size_t arrowIdx = rawTokens_.size();
        for (size_t k = i; k < rawTokens_.size() && rawTokens_[k].kind != TokenKind::Newline &&
                           !isOp(rawTokens_[k], "{") && !isOp(rawTokens_[k], "}"); ++k) {
            if (isOp(rawTokens_[k], "=>")) {
                isMethod = true;
                arrowIdx = k;
                break;
            }
            if (isOp(rawTokens_[k], ",")) {
                // Keep scanning — parameter lists contain commas before `=>`
                continue;
            }
        }

        if (isMethod) {
            Symbol sym;
            sym.name = nameTok.lexeme;
            sym.kind = SymbolKind::Method;
            sym.uri = table_.uri;
            sym.line = nameTok.line;
            sym.col = nameTok.col;
            sym.length = nameTok.length;
            sym.declOffset = nameTok.offset;
            sym.ownerType = owner;
            sym.docComment = pendingDoc_;
            sym.isExported = SymbolTable::isExportedName(sym.name);

            size_t split = arrowIdx;
            for (size_t k = i; k < arrowIdx; ++k) {
                if (isOp(rawTokens_[k], "::")) {
                    split = k;
                    sym.returnType = joinTokensCompact(rawTokens_, k + 1, arrowIdx);
                    break;
                }
            }
            sym.params = parseParamSlice(i, split);
            const std::vector<SymbolParam> savedParams = sym.params;
            addSymbol(std::move(sym));

            size_t afterArrow = arrowIdx + 1;
            if (afterArrow < rawTokens_.size() && isOp(rawTokens_[afterArrow], "{")) {
                pushScope("function", owner + "." + nameTok.lexeme, rawTokens_[afterArrow].offset);
                addFunctionParamsToScope(nameTok, savedParams, {});
                return afterArrow + 1;
            }
            return skipToStatementEnd(afterArrow);
        }

        // Plain field: `name: str,` or `hello: greet`
        const size_t typeStart = i;
        while (i < rawTokens_.size() && !isOp(rawTokens_[i], ",") &&
               rawTokens_[i].kind != TokenKind::Newline && !isOp(rawTokens_[i], "}")) {
            ++i;
        }
        Symbol sym;
        sym.name = nameTok.lexeme;
        sym.kind = SymbolKind::Field;
        sym.uri = table_.uri;
        sym.line = nameTok.line;
        sym.col = nameTok.col;
        sym.length = nameTok.length;
        sym.declOffset = nameTok.offset;
        sym.ownerType = owner;
        sym.type = joinTokensCompact(rawTokens_, typeStart, i);
        sym.docComment = pendingDoc_;
        sym.isExported = SymbolTable::isExportedName(sym.name);
        addSymbol(std::move(sym));
        return (i < rawTokens_.size() && isOp(rawTokens_[i], ",")) ? i + 1 : i;
    }

    size_t parseEnumDecl(size_t enumIdx) {
        size_t i = enumIdx + 1;
        if (i >= rawTokens_.size() || !isIdentToken(rawTokens_[i])) return i;
        const Token& nameTok = rawTokens_[i];
        Symbol sym;
        sym.name = nameTok.lexeme;
        sym.kind = SymbolKind::Enum;
        sym.uri = table_.uri;
        sym.line = nameTok.line;
        sym.col = nameTok.col;
        sym.length = nameTok.length;
        sym.declOffset = nameTok.offset;
        sym.docComment = pendingDoc_;
        sym.isExported = SymbolTable::isExportedName(sym.name);
        addSymbol(std::move(sym));

        ++i;
        while (i < rawTokens_.size() && rawTokens_[i].kind == TokenKind::Newline) ++i;
        if (i >= rawTokens_.size() || !isOp(rawTokens_[i], "{")) return i;

        const size_t closeBrace = findMatching(i, "{", "}");
        pushScope("enum", nameTok.lexeme, rawTokens_[i].offset);
        for (size_t k = i + 1; k < closeBrace && k < rawTokens_.size(); ++k) {
            if (isIdentToken(rawTokens_[k])) {
                Symbol variant;
                variant.name = rawTokens_[k].lexeme;
                variant.kind = SymbolKind::EnumMember;
                variant.uri = table_.uri;
                variant.line = rawTokens_[k].line;
                variant.col = rawTokens_[k].col;
                variant.length = rawTokens_[k].length;
                variant.declOffset = rawTokens_[k].offset;
                variant.ownerType = nameTok.lexeme;
                variant.type = nameTok.lexeme;
                variant.isExported = SymbolTable::isExportedName(variant.name);
                addSymbol(std::move(variant));
            }
        }
        if (closeBrace < rawTokens_.size()) {
            popScope(rawTokens_[closeBrace].offset + rawTokens_[closeBrace].byteLength);
            return closeBrace + 1;
        }
        return rawTokens_.size();
    }

    size_t parseTypeAlias(size_t typIdx) {
        const Token& nameTok = rawTokens_[typIdx + 1];
        size_t i = typIdx + 3; // after `=`
        const size_t defStart = i;
        while (i < rawTokens_.size() && rawTokens_[i].kind != TokenKind::EndOfFile &&
               rawTokens_[i].kind != TokenKind::Newline && !isOp(rawTokens_[i], ";")) {
            if (isOp(rawTokens_[i], "{")) {
                i = skipBalanced(i, "{", "}");
                continue;
            }
            if (isOp(rawTokens_[i], "[")) {
                i = skipBalanced(i, "[", "]");
                continue;
            }
            ++i;
        }
        Symbol sym;
        sym.name = nameTok.lexeme;
        sym.kind = SymbolKind::TypeAlias;
        sym.uri = table_.uri;
        sym.line = nameTok.line;
        sym.col = nameTok.col;
        sym.length = nameTok.length;
        sym.declOffset = nameTok.offset;
        sym.type = joinTokensCompact(rawTokens_, defStart, i);
        sym.docComment = pendingDoc_;
        sym.isExported = SymbolTable::isExportedName(sym.name);
        addSymbol(std::move(sym));
        return i;
    }

    size_t parseMacroDecl(size_t macroIdx) {
        size_t i = macroIdx + 1;
        if (i >= rawTokens_.size() || !isIdentToken(rawTokens_[i])) return i;
        const Token& nameTok = rawTokens_[i];
        ++i;
        const size_t paramStart = i;
        while (i < rawTokens_.size() && !isOp(rawTokens_[i], "{") &&
               rawTokens_[i].kind != TokenKind::Newline && rawTokens_[i].kind != TokenKind::EndOfFile) {
            ++i;
        }
        Symbol sym;
        sym.name = nameTok.lexeme;
        sym.kind = SymbolKind::Macro;
        sym.uri = table_.uri;
        sym.line = nameTok.line;
        sym.col = nameTok.col;
        sym.length = nameTok.length;
        sym.declOffset = nameTok.offset;
        sym.params = parseParamSlice(paramStart, i);
        sym.docComment = pendingDoc_;
        sym.isExported = SymbolTable::isExportedName(sym.name);
        const std::vector<SymbolParam> savedParams = sym.params;
        addSymbol(std::move(sym));

        if (i < rawTokens_.size() && isOp(rawTokens_[i], "{")) {
            pushScope("function", nameTok.lexeme, rawTokens_[i].offset);
            addFunctionParamsToScope(nameTok, savedParams, {});
            return i + 1;
        }
        return i;
    }

    size_t parseExternDecl(size_t externIdx, bool isPub) {
        size_t i = externIdx + 1;
        if (i < rawTokens_.size() && rawTokens_[i].kind == TokenKind::String) {
            ++i; // skip library name / "C"
        }
        if (i < rawTokens_.size() && isOp(rawTokens_[i], "{")) {
            pushScope("extern", isPub ? "C" : "ffi", rawTokens_[i].offset);
            return i + 1;
        }
        if (i < rawTokens_.size() && isIdentToken(rawTokens_[i])) {
            return parseExternEntry(i, isPub);
        }
        return i;
    }

    size_t parseExternEntry(size_t nameIdx, bool isPub) {
        const Token& nameTok = rawTokens_[nameIdx];
        size_t i = nameIdx + 1;
        const size_t paramStart = i;
        while (i < rawTokens_.size() && !isOp(rawTokens_[i], "::") &&
               !isOp(rawTokens_[i], "{") && rawTokens_[i].kind != TokenKind::Newline &&
               rawTokens_[i].kind != TokenKind::EndOfFile) {
            ++i;
        }
        Symbol sym;
        sym.name = nameTok.lexeme;
        sym.kind = SymbolKind::ExternFunction;
        sym.uri = table_.uri;
        sym.line = nameTok.line;
        sym.col = nameTok.col;
        sym.length = nameTok.length;
        sym.declOffset = nameTok.offset;
        sym.params = parseParamSlice(paramStart, i);
        sym.docComment = pendingDoc_;
        sym.isExported = isPub || SymbolTable::isExportedName(sym.name);
        if (i < rawTokens_.size() && isOp(rawTokens_[i], "::")) {
            ++i;
            const size_t retStart = i;
            while (i < rawTokens_.size() && !isOp(rawTokens_[i], "{") &&
                   rawTokens_[i].kind != TokenKind::Newline && rawTokens_[i].kind != TokenKind::EndOfFile) {
                ++i;
            }
            sym.returnType = joinTokensCompact(rawTokens_, retStart, i);
        }
        const std::vector<SymbolParam> savedParams = sym.params;
        addSymbol(std::move(sym));
        if (i < rawTokens_.size() && isOp(rawTokens_[i], "{")) {
            pushScope("function", nameTok.lexeme, rawTokens_[i].offset);
            addFunctionParamsToScope(nameTok, savedParams, {});
            return i + 1;
        }
        return i;
    }

    size_t parseGlobalFieldAssign(size_t glbIdx) {
        const Token& fieldTok = rawTokens_[glbIdx + 2];
        size_t i = glbIdx + 3;
        std::string inferred;
        if (i < rawTokens_.size() && isOp(rawTokens_[i], "=")) {
            ++i;
            inferred = inferExprType(i);
            table_.globalFields[fieldTok.lexeme] = inferred;
            return skipToStatementEnd(i);
        }
        return i;
    }

    size_t parseVarDecl(size_t nameIdx, bool explicitLet) {
        const Token& nameTok = rawTokens_[nameIdx];
        size_t i = nameIdx + 1;
        std::string type;
        if (i < rawTokens_.size() && isOp(rawTokens_[i], ":")) {
            ++i;
            const size_t typeStart = i;
            while (i < rawTokens_.size() && !isOp(rawTokens_[i], "=") &&
                   !isOp(rawTokens_[i], ",") && !isOp(rawTokens_[i], "}") &&
                   !isOp(rawTokens_[i], "{") && !isOp(rawTokens_[i], ")") &&
                   rawTokens_[i].kind != TokenKind::Newline &&
                   rawTokens_[i].kind != TokenKind::EndOfFile && !isOp(rawTokens_[i], ";")) {
                ++i;
            }
            type = joinTokensCompact(rawTokens_, typeStart, i);
        }
        if (i < rawTokens_.size() && isOp(rawTokens_[i], "=")) {
            ++i;
            if (type.empty()) {
                type = inferExprType(i);
            }
            addVarSymbol(nameTok, explicitLet, type);
            return skipToStatementEnd(i);
        }
        addVarSymbol(nameTok, explicitLet, type);
        return i;
    }

    size_t parseForHeader(size_t frIdx) {
        size_t i = frIdx + 1;
        std::vector<Token> loopVars;
        while (i < rawTokens_.size() && rawTokens_[i].kind != TokenKind::Newline &&
               rawTokens_[i].kind != TokenKind::EndOfFile && !isOp(rawTokens_[i], "{")) {
            if (isKw(rawTokens_[i], "in") || isKw(rawTokens_[i], "of") || isOp(rawTokens_[i], "=")) {
                break;
            }
            if (isIdentToken(rawTokens_[i])) {
                loopVars.push_back(rawTokens_[i]);
            }
            ++i;
        }
        while (i < rawTokens_.size() && rawTokens_[i].kind != TokenKind::Newline &&
               rawTokens_[i].kind != TokenKind::EndOfFile && !isOp(rawTokens_[i], "{")) {
            ++i;
        }
        if (i < rawTokens_.size() && isOp(rawTokens_[i], "{")) {
            pushScope("block", "for", rawTokens_[i].offset);
            for (const Token& v : loopVars) {
                addVarSymbol(v, false, "");
            }
            return i + 1;
        }
        return i;
    }
};

} // namespace

bool SymbolTable::isExportedName(const std::string& name) {
    return !name.empty() && std::isupper(static_cast<unsigned char>(name[0])) != 0;
}

bool SymbolTable::isUpperCaseConstantName(const std::string& name) {
    if (name.size() < 2) return false;
    bool hasLetter = false;
    for (unsigned char ch : name) {
        if (std::isalpha(ch)) {
            if (!std::isupper(ch)) return false;
            hasLetter = true;
        } else if (!std::isdigit(ch) && ch != '_') {
            return false;
        }
    }
    return hasLetter;
}

int SymbolTable::scopeAt(size_t byteOffset) const {
    int best = 0;
    size_t bestSpan = static_cast<size_t>(-1);
    for (const Scope& s : scopes) {
        if (byteOffset >= s.startOffset && byteOffset <= s.endOffset) {
            const size_t span = s.endOffset - s.startOffset;
            if (span <= bestSpan) {
                bestSpan = span;
                best = s.id;
            }
        }
    }
    return best;
}

const Symbol* SymbolTable::resolveAt(const std::string& name, size_t byteOffset) const {
    int cur = scopeAt(byteOffset);
    while (cur >= 0 && static_cast<size_t>(cur) < scopes.size()) {
        const Scope& s = scopes[static_cast<size_t>(cur)];
        for (auto it = s.symbolIndices.rbegin(); it != s.symbolIndices.rend(); ++it) {
            const Symbol& sym = symbols[*it];
            if (sym.name == name) {
                return &sym;
            }
        }
        cur = s.parentId;
    }
    return nullptr;
}

std::vector<const Symbol*> SymbolTable::visibleSymbolsAt(size_t byteOffset) const {
    std::vector<const Symbol*> result;
    std::unordered_set<std::string> seen;
    int cur = scopeAt(byteOffset);
    while (cur >= 0 && static_cast<size_t>(cur) < scopes.size()) {
        const Scope& s = scopes[static_cast<size_t>(cur)];
        for (auto it = s.symbolIndices.rbegin(); it != s.symbolIndices.rend(); ++it) {
            const Symbol& sym = symbols[*it];
            if (seen.insert(sym.name).second) {
                result.push_back(&sym);
            }
        }
        cur = s.parentId;
    }
    return result;
}

std::vector<const Symbol*> SymbolTable::exportedSymbols() const {
    std::vector<const Symbol*> result;
    if (scopes.empty()) return result;
    for (size_t idx : scopes[0].symbolIndices) {
        const Symbol& sym = symbols[idx];
        if (sym.isExported &&
            (sym.kind == SymbolKind::Function ||
             sym.kind == SymbolKind::Constant ||
             sym.kind == SymbolKind::Variable ||
             sym.kind == SymbolKind::Object ||
             sym.kind == SymbolKind::Enum ||
             sym.kind == SymbolKind::TypeAlias ||
             sym.kind == SymbolKind::Macro ||
             sym.kind == SymbolKind::ExternFunction)) {
            result.push_back(&sym);
        }
    }
    return result;
}

std::vector<const Symbol*> SymbolTable::membersOfType(const std::string& typeName) const {
    std::vector<const Symbol*> result;
    for (const Symbol& sym : symbols) {
        if (sym.ownerType == typeName &&
            (sym.kind == SymbolKind::Field ||
             sym.kind == SymbolKind::Method ||
             sym.kind == SymbolKind::EnumMember)) {
            result.push_back(&sym);
        }
    }
    return result;
}

const Symbol* SymbolTable::findTopLevel(const std::string& name) const {
    if (scopes.empty()) return nullptr;
    for (size_t idx : scopes[0].symbolIndices) {
        if (symbols[idx].name == name) {
            return &symbols[idx];
        }
    }
    return nullptr;
}

std::string SymbolTable::inferredTypeOf(const std::string& name, size_t byteOffset) const {
    const Symbol* sym = resolveAt(name, byteOffset);
    if (!sym) return "";
    if (!sym->type.empty()) return sym->type;
    if (sym->kind == SymbolKind::Object || sym->kind == SymbolKind::Enum) return sym->name;
    return "";
}

SymbolTable SymbolExtractor::extract(const std::string& uri, const std::string& source) {
    const LexResult lexed = Lexer::tokenize(source, /*includeComments=*/true, /*includeNewlines=*/true);
    return extractFromTokens(uri, lexed.tokens);
}

SymbolTable SymbolExtractor::extractFromTokens(const std::string& uri, const std::vector<Token>& tokens) {
    Extractor extractor(uri, tokens);
    return extractor.run();
}
