#include "LSP.h"
#include "ZuvStdLib.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <iostream>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

constexpr size_t kMaxMessageBytes = 64 * 1024 * 1024; // 64 MiB safety limit

// JSON-RPC 2.0 / LSP error codes
constexpr int64_t kParseError = -32700;
constexpr int64_t kInvalidRequest = -32600;
constexpr int64_t kMethodNotFound = -32601;
constexpr int64_t kServerNotInitialized = -32002;

// Semantic token type indices (must match buildSemanticTokensLegend order)
constexpr uint32_t kTokNamespace = 0;
constexpr uint32_t kTokType = 1;
constexpr uint32_t kTokStruct = 2;
constexpr uint32_t kTokEnum = 3;
constexpr uint32_t kTokEnumMember = 4;
constexpr uint32_t kTokFunction = 6;
constexpr uint32_t kTokMethod = 7;
constexpr uint32_t kTokParameter = 8;
constexpr uint32_t kTokProperty = 9;
constexpr uint32_t kTokVariable = 10;
constexpr uint32_t kTokMacro = 11;
constexpr uint32_t kTokDecorator = 12;
constexpr uint32_t kTokKeyword = 13;

// Semantic token modifier bitflags (must match buildSemanticTokensLegend order)
constexpr uint32_t kModDeclaration = 1u << 0;
constexpr uint32_t kModReadonly = 1u << 1;
constexpr uint32_t kModDefaultLibrary = 1u << 2;
constexpr uint32_t kModStatic = 1u << 3;
constexpr uint32_t kModAsync = 1u << 4;
constexpr uint32_t kModMutable = 1u << 5;

// LSP CompletionItemKind values
constexpr int64_t kCompMethod = 2;
constexpr int64_t kCompFunction = 3;
constexpr int64_t kCompField = 5;
constexpr int64_t kCompVariable = 6;
constexpr int64_t kCompClass = 7;
constexpr int64_t kCompModule = 9;
constexpr int64_t kCompProperty = 10;
constexpr int64_t kCompEnum = 13;
constexpr int64_t kCompKeyword = 14;
constexpr int64_t kCompEnumMember = 20;
constexpr int64_t kCompConstant = 21;
constexpr int64_t kCompTypeParameter = 25;

// LSP SymbolKind values
constexpr int64_t kSymModule = 2;
constexpr int64_t kSymStruct = 23;
constexpr int64_t kSymMethod = 6;
constexpr int64_t kSymProperty = 7;
constexpr int64_t kSymField = 8;
constexpr int64_t kSymEnum = 10;
constexpr int64_t kSymFunction = 12;
constexpr int64_t kSymVariable = 13;
constexpr int64_t kSymConstant = 14;
constexpr int64_t kSymEnumMember = 22;

std::string toLowerAscii(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

std::string trimAscii(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
}

bool isIdentChar(char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
           (ch >= '0' && ch <= '9') || ch == '_';
}

JsonValue makeRange(uint32_t startLine, uint32_t startChar, uint32_t endLine, uint32_t endChar) {
    JsonValue start = JsonValue::makeObject();
    start.set("line", JsonValue::makeInt(startLine));
    start.set("character", JsonValue::makeInt(startChar));

    JsonValue end = JsonValue::makeObject();
    end.set("line", JsonValue::makeInt(endLine));
    end.set("character", JsonValue::makeInt(endChar));

    JsonValue range = JsonValue::makeObject();
    range.set("start", std::move(start));
    range.set("end", std::move(end));
    return range;
}

JsonValue makeLocation(const std::string& uri, uint32_t line, uint32_t col, uint32_t length) {
    JsonValue loc = JsonValue::makeObject();
    loc.set("uri", JsonValue::makeString(uri));
    loc.set("range", makeRange(line, col, line, col + std::max<uint32_t>(1, length)));
    return loc;
}

JsonValue makeDiagnostic(uint32_t line, uint32_t col, uint32_t length, int64_t severity, const std::string& message) {
    JsonValue item = JsonValue::makeObject();
    item.set("range", makeRange(line, col, line, col + std::max<uint32_t>(1, length)));
    item.set("severity", JsonValue::makeInt(severity));
    item.set("source", JsonValue::makeString("zuv-lsp"));
    item.set("message", JsonValue::makeString(message));
    return item;
}

JsonValue makeHoverResponse(const std::string& markdown, const JsonValue* range = nullptr) {
    JsonValue contents = JsonValue::makeObject();
    contents.set("kind", JsonValue::makeString("markdown"));
    contents.set("value", JsonValue::makeString(markdown));

    JsonValue hover = JsonValue::makeObject();
    hover.set("contents", std::move(contents));
    if (range) {
        hover.set("range", *range);
    }
    return hover;
}

JsonValue makeCompletionItem(
    const std::string& label,
    int64_t kind,
    const std::string& detail = "",
    const std::string& documentation = ""
) {
    JsonValue item = JsonValue::makeObject();
    item.set("label", JsonValue::makeString(label));
    item.set("kind", JsonValue::makeInt(kind));
    if (!detail.empty()) {
        item.set("detail", JsonValue::makeString(detail));
    }
    if (!documentation.empty()) {
        JsonValue doc = JsonValue::makeObject();
        doc.set("kind", JsonValue::makeString("markdown"));
        doc.set("value", JsonValue::makeString(documentation));
        item.set("documentation", std::move(doc));
    }
    return item;
}

int64_t completionKindForStd(StdSymbolKind k) {
    switch (k) {
        case StdSymbolKind::Module: return kCompModule;
        case StdSymbolKind::Function: return kCompFunction;
        case StdSymbolKind::Method: return kCompMethod;
        case StdSymbolKind::Property: return kCompProperty;
        case StdSymbolKind::Constant: return kCompConstant;
        case StdSymbolKind::Attribute: return kCompKeyword;
    }
    return kCompFunction;
}

int64_t completionKindForSymbol(SymbolKind k) {
    switch (k) {
        case SymbolKind::Function:
        case SymbolKind::ExternFunction:
        case SymbolKind::Macro: return kCompFunction;
        case SymbolKind::Method: return kCompMethod;
        case SymbolKind::Variable:
        case SymbolKind::Parameter: return kCompVariable;
        case SymbolKind::Constant: return kCompConstant;
        case SymbolKind::Object:
        case SymbolKind::TypeAlias: return kCompClass;
        case SymbolKind::Field: return kCompField;
        case SymbolKind::Enum: return kCompEnum;
        case SymbolKind::EnumMember: return kCompEnumMember;
    }
    return kCompVariable;
}

int64_t lspSymbolKind(SymbolKind k) {
    switch (k) {
        case SymbolKind::Function:
        case SymbolKind::ExternFunction: return kSymFunction;
        case SymbolKind::Macro: return kSymFunction;
        case SymbolKind::Method: return kSymMethod;
        case SymbolKind::Variable:
        case SymbolKind::Parameter: return kSymVariable;
        case SymbolKind::Constant: return kSymConstant;
        case SymbolKind::Object:
        case SymbolKind::TypeAlias: return kSymStruct;
        case SymbolKind::Field: return kSymField;
        case SymbolKind::Enum: return kSymEnum;
        case SymbolKind::EnumMember: return kSymEnumMember;
    }
    return kSymVariable;
}

std::string formatSymbolSignature(const Symbol& sym) {
    std::string out;
    if (sym.kind == SymbolKind::Function || sym.kind == SymbolKind::Method ||
        sym.kind == SymbolKind::ExternFunction || sym.kind == SymbolKind::Macro) {
        if (sym.isAsync) out += "asc ";
        if (sym.kind == SymbolKind::Macro) out += "macro ";
        if (sym.kind == SymbolKind::ExternFunction) out += "extern ";
        if (!sym.ownerType.empty()) out += sym.ownerType + "::";
        out += sym.name;
        if (!sym.typeParams.empty()) {
            out += "<";
            for (size_t i = 0; i < sym.typeParams.size(); ++i) {
                if (i > 0) out += ", ";
                out += sym.typeParams[i];
            }
            out += ">";
        }
        out += "(";
        for (size_t i = 0; i < sym.params.size(); ++i) {
            if (i > 0) out += ", ";
            const SymbolParam& p = sym.params[i];
            if (p.isRest) out += "...";
            out += p.name;
            if (p.isOptional && p.defaultValue.empty()) out += "?";
            if (!p.type.empty()) out += ": " + p.type;
            if (!p.defaultValue.empty()) out += " = " + p.defaultValue;
        }
        out += ")";
        if (!sym.returnType.empty()) {
            out += ": " + sym.returnType;
        }
        return out;
    }
    if (sym.kind == SymbolKind::Object) return "obj " + sym.name;
    if (sym.kind == SymbolKind::Enum) return "enum " + sym.name;
    if (sym.kind == SymbolKind::EnumMember) return sym.ownerType + "." + sym.name;
    if (sym.kind == SymbolKind::TypeAlias) return "typ " + sym.name + (sym.type.empty() ? "" : " = " + sym.type);
    if (sym.kind == SymbolKind::Constant) out = "(constant) ";
    else if (sym.kind == SymbolKind::Parameter) out = "(parameter) ";
    else if (sym.kind == SymbolKind::Field) out = "(field) " + (sym.ownerType.empty() ? "" : sym.ownerType + ".");
    else out = "(variable) ";
    out += sym.name;
    if (!sym.type.empty()) out += ": " + sym.type;
    return out;
}

std::string buildSymbolMarkdown(const Symbol& sym, const std::string& extraNote = "") {
    std::string md = "```zuv\n" + formatSymbolSignature(sym) + "\n```";
    if (!sym.docComment.empty()) {
        md += "\n\n" + sym.docComment;
    }
    if (sym.isConst) {
        md += "\n\n*Immutable `UPPER_CASE` constant (use `let` to make mutable).*";
    }
    if (!extraNote.empty()) {
        md += "\n\n" + extraNote;
    }
    return md;
}

std::string buildStdMarkdown(const StdSymbol& sym) {
    std::string md = "```zuv\n" + sym.signature + "\n```";
    if (!sym.documentation.empty()) {
        md += "\n\n" + sym.documentation;
    }
    return md;
}

std::string normalizeInferredType(const std::string& raw) {
    if (raw.size() >= 2 && raw.compare(raw.size() - 2, 2, "[]") == 0) {
        return "arr";
    }
    return raw;
}

struct CursorContext {
    size_t byteOffset = 0;
    uint32_t line = 0;
    uint32_t character = 0;
    std::string linePrefix;
    std::string word;
    std::string receiver;      // non-empty for `receiver.word`, `receiver?.word`, `receiver::word`
    bool isMemberAccess = false;
    bool isStaticAccess = false;
    bool isAttribute = false;
    bool isImportContext = false;
    bool isImportFromPath = false;
};

CursorContext getCursorContext(const Document& doc, uint32_t line, uint32_t character) {
    CursorContext ctx;
    ctx.line = line;
    ctx.character = character;
    ctx.byteOffset = DocumentStore::offsetFromPosition(doc, line, character);

    const size_t lineStart = (line < doc.lineStarts.size()) ? doc.lineStarts[line] : 0;
    ctx.linePrefix = doc.text.substr(lineStart, ctx.byteOffset - lineStart);

    // Extract identifier immediately before cursor
    size_t wStart = ctx.linePrefix.size();
    while (wStart > 0 && isIdentChar(ctx.linePrefix[wStart - 1])) {
        --wStart;
    }
    ctx.word = ctx.linePrefix.substr(wStart);

    if (wStart > 0 && ctx.linePrefix[wStart - 1] == '@') {
        ctx.isAttribute = true;
    }

    // Check `::`, `?.`, or `.` member access before cursor
    if (wStart >= 2 && ctx.linePrefix[wStart - 2] == ':' && ctx.linePrefix[wStart - 1] == ':') {
        ctx.isStaticAccess = true;
        size_t rEnd = wStart - 2;
        size_t rStart = rEnd;
        while (rStart > 0 && isIdentChar(ctx.linePrefix[rStart - 1])) --rStart;
        ctx.receiver = ctx.linePrefix.substr(rStart, rEnd - rStart);
    } else if (wStart >= 1 && ctx.linePrefix[wStart - 1] == '.') {
        ctx.isMemberAccess = true;
        size_t rEnd = wStart - 1;
        if (rEnd > 0 && ctx.linePrefix[rEnd - 1] == '?') --rEnd;
        size_t rStart = rEnd;
        while (rStart > 0 && isIdentChar(ctx.linePrefix[rStart - 1])) --rStart;
        ctx.receiver = ctx.linePrefix.substr(rStart, rEnd - rStart);
    }

    // Detect `imp ...` / `imp ... frm ...`
    const std::string trimmed = trimAscii(ctx.linePrefix);
    if (trimmed == "imp" || trimmed.rfind("imp ", 0) == 0 || trimmed.rfind("imp\t", 0) == 0) {
        ctx.isImportContext = true;
        if (trimmed.find(" frm ") != std::string::npos ||
            (trimmed.size() >= 4 && trimmed.compare(trimmed.size() - 4, 4, " frm") == 0)) {
            ctx.isImportFromPath = true;
        }
    }

    return ctx;
}

struct WordSpan {
    std::string word;
    std::string receiver;
    bool isMember = false;
    bool isStatic = false;
    bool isAttribute = false;
    uint32_t startChar = 0;
    uint32_t endChar = 0;
};

WordSpan getWordAtPosition(const Document& doc, uint32_t line, uint32_t character) {
    WordSpan span;
    const size_t lineStart = (line < doc.lineStarts.size()) ? doc.lineStarts[line] : 0;
    size_t lineEnd = (static_cast<size_t>(line) + 1 < doc.lineStarts.size())
        ? doc.lineStarts[line + 1]
        : doc.text.size();
    while (lineEnd > lineStart && (doc.text[lineEnd - 1] == '\n' || doc.text[lineEnd - 1] == '\r')) {
        --lineEnd;
    }

    const size_t offset = DocumentStore::offsetFromPosition(doc, line, character);
    size_t start = offset;
    size_t end = offset;
    while (start > lineStart && isIdentChar(doc.text[start - 1])) --start;
    while (end < lineEnd && isIdentChar(doc.text[end])) ++end;

    if (start == end) {
        return span;
    }
    span.word = doc.text.substr(start, end - start);
    span.startChar = static_cast<uint32_t>(DocumentStore::utf16Length(doc.text, lineStart, start - lineStart));
    span.endChar = static_cast<uint32_t>(DocumentStore::utf16Length(doc.text, lineStart, end - lineStart));

    if (start > lineStart && doc.text[start - 1] == '@') {
        span.isAttribute = true;
    } else if (start >= lineStart + 2 && doc.text[start - 2] == ':' && doc.text[start - 1] == ':') {
        span.isStatic = true;
        size_t rEnd = start - 2;
        size_t rStart = rEnd;
        while (rStart > lineStart && isIdentChar(doc.text[rStart - 1])) --rStart;
        span.receiver = doc.text.substr(rStart, rEnd - rStart);
    } else if (start > lineStart && doc.text[start - 1] == '.') {
        span.isMember = true;
        size_t rEnd = start - 1;
        if (rEnd > lineStart && doc.text[rEnd - 1] == '?') --rEnd;
        size_t rStart = rEnd;
        while (rStart > lineStart && isIdentChar(doc.text[rStart - 1])) --rStart;
        span.receiver = doc.text.substr(rStart, rEnd - rStart);
    }

    return span;
}

bool isKnownStdMethodName(const std::string& name) {
    static const std::unordered_set<std::string> kKnown = {
        "len", "cap", "push", "pop", "contains", "sub", "slice", "chr", "concat", "eq",
        "wFAsync", "rFAsync", "rm", "alloc", "set", "realloc", "cp", "free",
        "ld", "sym", "call", "cls", "all", "race", "allSettled",
        "backtrace", "dumpStack", "lookup", "reverseLookup", "fmtRes", "parseReq",
        "tcpSock", "udpSock", "setTimeout", "setNonBlocking", "tcpSrv", "tcpCli",
        "send", "accept", "recv", "close", "listen", "conn",
        "mutex", "lock", "tryLock", "unlock", "sem", "semWait", "semPost", "semTryWait",
        "event", "eventSet", "eventWait", "eventReset", "shm", "write", "readStr",
        "openShm", "flush", "unmap", "isRaw", "makeRaw", "restore", "width", "height",
        "hasKey", "readKey", "color", "bold", "red", "green", "yellow", "blue", "cyan",
        "open", "resize", "spawn", "read", "on", "raise", "notify", "ignore", "reset",
        "pid", "ppid", "create", "lck", "unlck", "destroy", "snd", "rcv",
        "store", "load", "add", "sub", "cas", "rand", "sleep"
    };
    return kKnown.count(name) > 0;
}

JsonValue buildSemanticTokensLegend() {
    JsonValue tokenTypes = JsonValue::makeArray();
    for (const char* t : {
             "namespace",
             "type",
             "struct",
             "enum",
             "enumMember",
             "typeParameter",
             "function",
             "method",
             "parameter",
             "property",
             "variable",
             "macro",
             "decorator",
             "keyword",
             "operator"
         }) {
        tokenTypes.pushBack(JsonValue::makeString(t));
    }

    JsonValue tokenModifiers = JsonValue::makeArray();
    for (const char* m : {
             "declaration",
             "readonly",
             "defaultLibrary",
             "static",
             "async",
             "mutable"
         }) {
        tokenModifiers.pushBack(JsonValue::makeString(m));
    }

    JsonValue legend = JsonValue::makeObject();
    legend.set("tokenTypes", std::move(tokenTypes));
    legend.set("tokenModifiers", std::move(tokenModifiers));
    return legend;
}

uint32_t semanticTypeForSymbol(SymbolKind kind) {
    switch (kind) {
        case SymbolKind::Function:
        case SymbolKind::ExternFunction: return kTokFunction;
        case SymbolKind::Method: return kTokMethod;
        case SymbolKind::Variable:
        case SymbolKind::Constant: return kTokVariable;
        case SymbolKind::Parameter: return kTokParameter;
        case SymbolKind::Object: return kTokStruct;
        case SymbolKind::Field: return kTokProperty;
        case SymbolKind::Enum: return kTokEnum;
        case SymbolKind::EnumMember: return kTokEnumMember;
        case SymbolKind::TypeAlias: return kTokType;
        case SymbolKind::Macro: return kTokMacro;
    }
    return kTokVariable;
}

uint32_t semanticModifiersForSymbol(const Symbol& sym, bool isDecl) {
    uint32_t mods = 0;
    if (isDecl) mods |= kModDeclaration;
    if (sym.isConst) mods |= kModReadonly;
    if (sym.isExplicitLet) mods |= kModMutable;
    if (sym.isAsync) mods |= kModAsync;
    return mods;
}

void addSemanticDiagnostics(
    const std::string& uri,
    const LexResult& lexed,
    const SymbolTable& table,
    const ModuleResolver& resolver,
    const DocumentStore& docs,
    JsonValue& diags
) {
    // 1. Delimiter balance check (unclosed or mismatched (), {}, [])
    struct Delim {
        char ch;
        uint32_t line;
        uint32_t col;
    };
    std::vector<Delim> stack;
    for (const Token& tok : lexed.tokens) {
        if (tok.kind == TokenKind::Punctuation &&
            (tok.lexeme == "(" || tok.lexeme == "{" || tok.lexeme == "[")) {
            stack.push_back({ tok.lexeme[0], tok.line, tok.col });
        } else if (tok.kind == TokenKind::Punctuation &&
                   (tok.lexeme == ")" || tok.lexeme == "}" || tok.lexeme == "]")) {
            const char close = tok.lexeme[0];
            const char expected = (close == ')') ? '(' : (close == '}') ? '{' : '[';
            if (stack.empty()) {
                diags.pushBack(makeDiagnostic(
                    tok.line, tok.col, tok.length, 1,
                    std::string("Unmatched closing '") + close + "'"
                ));
            } else if (stack.back().ch != expected) {
                diags.pushBack(makeDiagnostic(
                    tok.line, tok.col, tok.length, 1,
                    std::string("Mismatched closing '") + close + "'"
                ));
                stack.pop_back();
            } else {
                stack.pop_back();
            }
        }
    }
    for (const Delim& unclosed : stack) {
        diags.pushBack(makeDiagnostic(
            unclosed.line, unclosed.col, 1, 1,
            std::string("Unclosed '") + unclosed.ch + "'"
        ));
    }

    // 2. Go-style private symbol imports (`imp lowerCase frm path`)
    for (const ImportDecl& imp : table.imports) {
        if (imp.isStd || !imp.isSelective) continue;
        const ResolvedImportTarget target = resolver.resolveImport(uri, imp);
        if (!target.found || target.isStd) continue;
        const SymbolTable* targetTable = resolver.loadModuleTable(target.uri, docs);
        if (!targetTable) continue;
        for (const std::string& symName : imp.symbols) {
            const Symbol* targetSym = targetTable->findTopLevel(symName);
            if (targetSym && !SymbolTable::isExportedName(targetSym->name)) {
                diags.pushBack(makeDiagnostic(
                    imp.line, imp.col, imp.length, 1,
                    "Cannot import unexported (lowercase) symbol '" + symName + "' from '" + imp.fromPath + "' (E0301)"
                ));
            }
        }
    }

    // 3. Reassignment of immutable UPPER_CASE constant (not declared with `let`)
    for (size_t i = 0; i < lexed.tokens.size(); ++i) {
        const Token& tok = lexed.tokens[i];
        if (tok.kind != TokenKind::Identifier ||
            !SymbolTable::isUpperCaseConstantName(tok.lexeme)) {
            continue;
        }
        // Skip field access (`obj.CONST`), `let CONST = ...`, and non-assignment ops
        if (i > 0) {
            const Token& prev = lexed.tokens[i - 1];
            if (prev.kind == TokenKind::Keyword && prev.lexeme == "let") continue;
            if (prev.kind == TokenKind::Punctuation && prev.lexeme == ".") continue;
        }
        // Find next non-comment token
        size_t next = i + 1;
        while (next < lexed.tokens.size() &&
               (lexed.tokens[next].kind == TokenKind::LineComment ||
                lexed.tokens[next].kind == TokenKind::BlockComment)) {
            ++next;
        }
        if (next >= lexed.tokens.size() || lexed.tokens[next].kind != TokenKind::Operator) {
            continue;
        }
        const std::string& op = lexed.tokens[next].lexeme;
        const bool isAssign = (op == "=" || op == "+=" || op == "-=" || op == "*=" ||
                               op == "/=" || op == "%=" || op == "**=" || op == "&=" ||
                               op == "|=" || op == "^=" || op == "++" || op == "--");
        if (!isAssign) continue;

        const Symbol* resolved = table.resolveAt(tok.lexeme, tok.offset);
        if (resolved && resolved->isConst && resolved->declOffset != tok.offset) {
            diags.pushBack(makeDiagnostic(
                tok.line, tok.col, tok.length, 1,
                "Cannot reassign immutable constant '" + tok.lexeme + "' (declare with 'let' to make mutable)"
            ));
        }
    }
}

} // namespace

bool LSP::readMessage(std::istream& in, std::string& body, bool& eof, std::string& error) {
    eof = false;
    body.clear();
    error.clear();

    size_t contentLength = 0;
    bool hasContentLength = false;
    std::string line;

    while (true) {
        if (!std::getline(in, line)) {
            if (!hasContentLength && line.empty()) {
                eof = true;
                return false;
            }
            error = "Unexpected EOF while reading LSP headers";
            return false;
        }
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            if (!hasContentLength) {
                continue; // Skip leading blank lines (e.g. smoke test '' | zuv-lsp)
            }
            break; // End of headers
        }

        const size_t colon = line.find(':');
        if (colon == std::string::npos) {
            error = "Malformed LSP header line: " + line;
            return false;
        }

        const std::string headerName = toLowerAscii(trimAscii(line.substr(0, colon)));
        const std::string headerValue = trimAscii(line.substr(colon + 1));

        if (headerName == "content-length") {
            if (headerValue.empty()) {
                error = "Empty Content-Length header";
                return false;
            }
            char* endPtr = nullptr;
            errno = 0;
            const unsigned long long parsed = std::strtoull(headerValue.c_str(), &endPtr, 10);
            if (errno != 0 || endPtr != headerValue.c_str() + headerValue.size()) {
                error = "Invalid Content-Length header: " + headerValue;
                return false;
            }
            if (parsed > kMaxMessageBytes) {
                error = "Content-Length exceeds maximum supported size";
                return false;
            }
            contentLength = static_cast<size_t>(parsed);
            hasContentLength = true;
        }
    }

    if (!hasContentLength) {
        error = "Missing Content-Length header";
        return false;
    }

    body.resize(contentLength);
    size_t totalRead = 0;
    while (totalRead < contentLength) {
        in.read(&body[totalRead], static_cast<std::streamsize>(contentLength - totalRead));
        const std::streamsize got = in.gcount();
        if (got <= 0) {
            error = "Unexpected EOF while reading LSP payload";
            return false;
        }
        totalRead += static_cast<size_t>(got);
    }

    return true;
}

void LSP::sendMessage(std::ostream& out, const JsonValue& message) {
    const std::string body = message.stringify();
    out << "Content-Length: " << body.size() << "\r\n\r\n" << body;
    out.flush();
}

void LSP::sendResult(std::ostream& out, const JsonValue& id, JsonValue result) {
    JsonValue response = JsonValue::makeObject();
    response.set("jsonrpc", JsonValue::makeString("2.0"));
    response.set("id", id);
    response.set("result", std::move(result));
    sendMessage(out, response);
}

void LSP::sendError(std::ostream& out, const JsonValue& id, int64_t code, const std::string& message) {
    JsonValue errObj = JsonValue::makeObject();
    errObj.set("code", JsonValue::makeInt(code));
    errObj.set("message", JsonValue::makeString(message));

    JsonValue response = JsonValue::makeObject();
    response.set("jsonrpc", JsonValue::makeString("2.0"));
    response.set("id", id);
    response.set("error", std::move(errObj));
    sendMessage(out, response);
}

void LSP::sendNotification(std::ostream& out, const std::string& method, JsonValue params) {
    JsonValue notification = JsonValue::makeObject();
    notification.set("jsonrpc", JsonValue::makeString("2.0"));
    notification.set("method", JsonValue::makeString(method));
    notification.set("params", std::move(params));
    sendMessage(out, notification);
}

void LSP::handleInitialize(const JsonValue& id, const JsonValue* params, std::ostream& out) {
    initialized_ = true;

    std::vector<std::string> roots;
    if (params && params->isObject()) {
        const JsonValue* folders = params->get("workspaceFolders");
        if (folders && folders->isArray()) {
            for (const JsonValue& folder : folders->asArray()) {
                const std::string uri = folder.getString("uri");
                if (!uri.empty()) roots.push_back(uri);
            }
        }
        if (roots.empty()) {
            const std::string rootUri = params->getString("rootUri");
            if (!rootUri.empty()) {
                roots.push_back(rootUri);
            } else {
                const std::string rootPath = params->getString("rootPath");
                if (!rootPath.empty()) roots.push_back(rootPath);
            }
        }
    }
    moduleResolver_.setWorkspaceRoots(roots);

    JsonValue sync = JsonValue::makeObject();
    sync.set("openClose", JsonValue::makeBool(true));
    sync.set("change", JsonValue::makeInt(2)); // Incremental sync
    JsonValue saveOpts = JsonValue::makeObject();
    saveOpts.set("includeText", JsonValue::makeBool(false));
    sync.set("save", std::move(saveOpts));

    JsonValue triggerChars = JsonValue::makeArray();
    triggerChars.pushBack(JsonValue::makeString("."));
    triggerChars.pushBack(JsonValue::makeString(":"));
    triggerChars.pushBack(JsonValue::makeString("@"));
    JsonValue completion = JsonValue::makeObject();
    completion.set("triggerCharacters", std::move(triggerChars));

    JsonValue semanticTokens = JsonValue::makeObject();
    semanticTokens.set("legend", buildSemanticTokensLegend());
    semanticTokens.set("full", JsonValue::makeBool(true));

    JsonValue capabilities = JsonValue::makeObject();
    capabilities.set("textDocumentSync", std::move(sync));
    capabilities.set("hoverProvider", JsonValue::makeBool(true));
    capabilities.set("completionProvider", std::move(completion));
    capabilities.set("definitionProvider", JsonValue::makeBool(true));
    capabilities.set("documentSymbolProvider", JsonValue::makeBool(true));
    capabilities.set("semanticTokensProvider", std::move(semanticTokens));

    JsonValue serverInfo = JsonValue::makeObject();
    serverInfo.set("name", JsonValue::makeString("zuv-lsp"));
    serverInfo.set("version", JsonValue::makeString("0.2.0"));

    JsonValue result = JsonValue::makeObject();
    result.set("capabilities", std::move(capabilities));
    result.set("serverInfo", std::move(serverInfo));
    sendResult(out, id, std::move(result));
}

void LSP::handleCompletion(const JsonValue& id, const JsonValue* params, std::ostream& out) {
    JsonValue items = JsonValue::makeArray();
    std::unordered_set<std::string> seen;

    auto addItem = [&](const std::string& label, int64_t kind, const std::string& detail = "", const std::string& doc = "") {
        if (label.empty() || !seen.insert(label).second) return;
        items.pushBack(makeCompletionItem(label, kind, detail, doc));
    };

    if (params) {
        const JsonValue* textDoc = params->get("textDocument");
        const JsonValue* pos = params->get("position");
        if (textDoc && pos) {
            const std::string uri = textDoc->getString("uri");
            const Document* doc = documents_.get(uri);
            auto stIt = symbolTables_.find(uri);
            if (doc && stIt != symbolTables_.end()) {
                const SymbolTable& table = stIt->second;
                const uint32_t line = static_cast<uint32_t>(std::max<int64_t>(0, pos->getInt("line", 0)));
                const uint32_t ch = static_cast<uint32_t>(std::max<int64_t>(0, pos->getInt("character", 0)));
                const CursorContext ctx = getCursorContext(*doc, line, ch);

                // 1. Attribute / Decorator completion (@...)
                if (ctx.isAttribute) {
                    for (const StdSymbol& a : StdLib::attributes()) {
                        addItem(a.name, kCompKeyword, a.signature, a.documentation);
                    }
                    for (const Symbol& s : table.symbols) {
                        if (s.kind == SymbolKind::Function && s.scopeId == 0) {
                            addItem(s.name, kCompFunction, formatSymbolSignature(s), s.docComment);
                        }
                    }
                }
                // 2. Import completion (`imp ...` / `imp ... frm ...`)
                else if (ctx.isImportContext) {
                    if (ctx.isImportFromPath) {
                        std::unordered_set<std::string> stdPaths;
                        for (const StdModule& m : StdLib::modules()) {
                            if (m.importPath != "glb" && m.importPath != "mem" && m.importPath != "ffi" && m.importPath != "Prm") {
                                if (stdPaths.insert(m.importPath).second) {
                                    addItem(m.importPath, kCompModule, "std module", m.summary);
                                }
                            }
                        }
                        for (const std::string& wsMod : moduleResolver_.listWorkspaceModules(uri)) {
                            addItem(wsMod, kCompModule, "workspace module");
                        }
                    } else {
                        for (const StdModule& m : StdLib::modules()) {
                            addItem(m.name, kCompModule, m.importPath, m.summary);
                        }
                        for (const std::string& wsMod : moduleResolver_.listWorkspaceModules(uri)) {
                            addItem(wsMod, kCompModule, "workspace module");
                        }
                    }
                }
                // 3. Static `Type::` member completion
                else if (ctx.isStaticAccess && !ctx.receiver.empty()) {
                    for (const Symbol* m : table.membersOfType(ctx.receiver)) {
                        addItem(m->name, completionKindForSymbol(m->kind), formatSymbolSignature(*m), m->docComment);
                    }
                    if (const StdModule* stdMod = StdLib::findModule(ctx.receiver)) {
                        for (const StdSymbol& m : stdMod->members) {
                            addItem(m.name, completionKindForStd(m.kind), m.signature, m.documentation);
                        }
                    }
                    auto ext = moduleResolver_.resolveImportedSymbol(uri, table, ctx.receiver, documents_);
                    if (ext.found && !ext.isPrivateError) {
                        if (const SymbolTable* target = moduleResolver_.loadModuleTable(ext.targetUri, documents_)) {
                            for (const Symbol* m : target->membersOfType(ctx.receiver)) {
                                addItem(m->name, completionKindForSymbol(m->kind), formatSymbolSignature(*m), m->docComment);
                            }
                        }
                    }
                }
                // 4. Dot member completion (`obj.` / `str.` / `arr.` / `fs.` / `st.` / `glb.`)
                else if (ctx.isMemberAccess && !ctx.receiver.empty()) {
                    if (ctx.receiver == "glb") {
                        for (const auto& kv : table.globalFields) {
                            addItem(kv.first, kCompProperty, kv.second.empty() ? "global field" : kv.second);
                        }
                    } else if (const StdModule* stdMod = StdLib::findModule(ctx.receiver)) {
                        for (const StdSymbol& m : stdMod->members) {
                            addItem(m.name, completionKindForStd(m.kind), m.signature, m.documentation);
                        }
                    } else {
                        const std::string inferred = normalizeInferredType(table.inferredTypeOf(ctx.receiver, ctx.byteOffset));
                        if (inferred == "str") {
                            for (const StdSymbol& m : StdLib::stringMethods()) {
                                addItem(m.name, completionKindForStd(m.kind), m.signature, m.documentation);
                            }
                        } else if (inferred == "arr") {
                            for (const StdSymbol& m : StdLib::arrayMethods()) {
                                addItem(m.name, completionKindForStd(m.kind), m.signature, m.documentation);
                            }
                        } else if (inferred == "stat") {
                            for (const StdSymbol& m : StdLib::statFields()) {
                                addItem(m.name, completionKindForStd(m.kind), m.signature, m.documentation);
                            }
                        } else if (const StdModule* inferredMod = !inferred.empty() ? StdLib::findModule(inferred) : nullptr) {
                            for (const StdSymbol& m : inferredMod->members) {
                                addItem(m.name, completionKindForStd(m.kind), m.signature, m.documentation);
                            }
                        } else {
                            // Try user object/enum members on inferred type or receiver itself
                            const std::string typeKey = !inferred.empty() ? inferred : ctx.receiver;
                            for (const Symbol* m : table.membersOfType(typeKey)) {
                                addItem(m->name, completionKindForSymbol(m->kind), formatSymbolSignature(*m), m->docComment);
                            }
                            auto ext = moduleResolver_.resolveImportedSymbol(uri, table, typeKey, documents_);
                            if (ext.found && !ext.isPrivateError) {
                                if (const SymbolTable* target = moduleResolver_.loadModuleTable(ext.targetUri, documents_)) {
                                    for (const Symbol* m : target->membersOfType(typeKey)) {
                                        addItem(m->name, completionKindForSymbol(m->kind), formatSymbolSignature(*m), m->docComment);
                                    }
                                }
                            }
                        }

                        // Helpful fallback when receiver type is unknown
                        if (seen.empty()) {
                            for (const StdSymbol& m : StdLib::stringMethods()) {
                                addItem(m.name, completionKindForStd(m.kind), m.signature, m.documentation);
                            }
                            for (const StdSymbol& m : StdLib::arrayMethods()) {
                                addItem(m.name, completionKindForStd(m.kind), m.signature, m.documentation);
                            }
                        }
                    }
                }
                // 5. General scope-aware completion
                else {
                    for (const Symbol* sym : table.visibleSymbolsAt(ctx.byteOffset)) {
                        addItem(sym->name, completionKindForSymbol(sym->kind), formatSymbolSignature(*sym), sym->docComment);
                    }
                    // Imported exported symbols from local modules
                    for (const ImportDecl& imp : table.imports) {
                        if (imp.isStd) continue;
                        const ResolvedImportTarget target = moduleResolver_.resolveImport(uri, imp);
                        if (!target.found || target.isStd) continue;
                        const SymbolTable* targetTable = moduleResolver_.loadModuleTable(target.uri, documents_);
                        if (!targetTable) continue;
                        for (const Symbol* sym : targetTable->exportedSymbols()) {
                            if (imp.isSelective &&
                                std::find(imp.symbols.begin(), imp.symbols.end(), sym->name) == imp.symbols.end()) {
                                continue;
                            }
                            addItem(sym->name, completionKindForSymbol(sym->kind), formatSymbolSignature(*sym), sym->docComment);
                        }
                    }
                    for (const StdModule& m : StdLib::modules()) {
                        addItem(m.name, kCompModule, m.importPath, m.summary);
                    }
                    for (const StdSymbol& b : StdLib::builtins()) {
                        addItem(b.name, completionKindForStd(b.kind), b.signature, b.documentation);
                    }
                    for (const StdSymbol& k : StdLib::keywords()) {
                        addItem(k.name, kCompKeyword, k.signature, k.documentation);
                    }
                    for (const char* t : {
                             "num", "int", "float", "f32",
                             "i8", "i16", "i32", "i64", "i128",
                             "u8", "u16", "u32", "u64", "u128",
                             "byte", "ptr", "str", "bool", "void", "any",
                             "BigInt", "Prm", "sym"
                         }) {
                        addItem(t, kCompTypeParameter, "primitive type");
                    }
                    for (const char* c : { "true", "false", "nil", "und", "nan", "Infinity" }) {
                        addItem(c, kCompConstant, "literal constant");
                    }
                }
            }
        }
    }

    JsonValue result = JsonValue::makeObject();
    result.set("isIncomplete", JsonValue::makeBool(false));
    result.set("items", std::move(items));
    sendResult(out, id, std::move(result));
}

void LSP::handleDefinition(const JsonValue& id, const JsonValue* params, std::ostream& out) {
    if (!params) {
        sendResult(out, id, JsonValue::makeNull());
        return;
    }
    const JsonValue* textDoc = params->get("textDocument");
    const JsonValue* pos = params->get("position");
    if (!textDoc || !pos) {
        sendResult(out, id, JsonValue::makeNull());
        return;
    }

    const std::string uri = textDoc->getString("uri");
    const Document* doc = documents_.get(uri);
    auto stIt = symbolTables_.find(uri);
    if (!doc || stIt == symbolTables_.end()) {
        sendResult(out, id, JsonValue::makeNull());
        return;
    }

    const SymbolTable& table = stIt->second;
    const uint32_t line = static_cast<uint32_t>(std::max<int64_t>(0, pos->getInt("line", 0)));
    const uint32_t ch = static_cast<uint32_t>(std::max<int64_t>(0, pos->getInt("character", 0)));

    // 1. Jumping from an import path line (`imp ... frm tests/my_helper`)
    for (const ImportDecl& imp : table.imports) {
        if (imp.line == line && !imp.isStd) {
            const ResolvedImportTarget target = moduleResolver_.resolveImport(uri, imp);
            if (target.found && !target.isStd) {
                const WordSpan span = getWordAtPosition(*doc, line, ch);
                if (!span.word.empty()) {
                    const ResolvedExternalSymbol ext = moduleResolver_.resolveImportedSymbol(uri, table, span.word, documents_);
                    if (ext.found) {
                        sendResult(out, id, makeLocation(ext.targetUri, ext.symbol.line, ext.symbol.col, ext.symbol.length));
                        return;
                    }
                }
                sendResult(out, id, makeLocation(target.uri, 0, 0, 1));
                return;
            }
        }
    }

    const WordSpan span = getWordAtPosition(*doc, line, ch);
    if (span.word.empty()) {
        sendResult(out, id, JsonValue::makeNull());
        return;
    }
    const size_t byteOffset = DocumentStore::offsetFromPosition(*doc, line, ch);

    // 2. Member / static access (`u.fullLabel`, `User::create`, `Status.Active`)
    if ((span.isMember || span.isStatic) && !span.receiver.empty()) {
        const std::string inferred = table.inferredTypeOf(span.receiver, byteOffset);
        const std::string typeKey = !inferred.empty() ? inferred : span.receiver;
        for (const Symbol* m : table.membersOfType(typeKey)) {
            if (m->name == span.word) {
                sendResult(out, id, makeLocation(m->uri, m->line, m->col, m->length));
                return;
            }
        }
        const ResolvedExternalSymbol extType = moduleResolver_.resolveImportedSymbol(uri, table, typeKey, documents_);
        if (extType.found) {
            if (const SymbolTable* target = moduleResolver_.loadModuleTable(extType.targetUri, documents_)) {
                for (const Symbol* m : target->membersOfType(typeKey)) {
                    if (m->name == span.word) {
                        sendResult(out, id, makeLocation(m->uri, m->line, m->col, m->length));
                        return;
                    }
                }
            }
        }
    }

    // 3. Local / global scope lookup
    if (const Symbol* sym = table.resolveAt(span.word, byteOffset)) {
        sendResult(out, id, makeLocation(sym->uri, sym->line, sym->col, sym->length));
        return;
    }

    // 4. Imported symbol lookup across modules
    const ResolvedExternalSymbol ext = moduleResolver_.resolveImportedSymbol(uri, table, span.word, documents_);
    if (ext.found) {
        sendResult(out, id, makeLocation(ext.targetUri, ext.symbol.line, ext.symbol.col, ext.symbol.length));
        return;
    }

    sendResult(out, id, JsonValue::makeNull());
}

void LSP::handleHover(const JsonValue& id, const JsonValue* params, std::ostream& out) {
    if (!params) {
        sendResult(out, id, JsonValue::makeNull());
        return;
    }
    const JsonValue* textDoc = params->get("textDocument");
    const JsonValue* pos = params->get("position");
    if (!textDoc || !pos) {
        sendResult(out, id, JsonValue::makeNull());
        return;
    }

    const std::string uri = textDoc->getString("uri");
    const Document* doc = documents_.get(uri);
    auto stIt = symbolTables_.find(uri);
    if (!doc || stIt == symbolTables_.end()) {
        sendResult(out, id, JsonValue::makeNull());
        return;
    }

    const SymbolTable& table = stIt->second;
    const uint32_t line = static_cast<uint32_t>(std::max<int64_t>(0, pos->getInt("line", 0)));
    const uint32_t ch = static_cast<uint32_t>(std::max<int64_t>(0, pos->getInt("character", 0)));
    const WordSpan span = getWordAtPosition(*doc, line, ch);
    if (span.word.empty()) {
        sendResult(out, id, JsonValue::makeNull());
        return;
    }

    const JsonValue hoverRange = makeRange(line, span.startChar, line, span.endChar);
    const size_t byteOffset = DocumentStore::offsetFromPosition(*doc, line, ch);

    // 1. Attribute / decorator
    if (span.isAttribute) {
        if (const StdSymbol* attr = StdLib::findAttribute(span.word)) {
            sendResult(out, id, makeHoverResponse(buildStdMarkdown(*attr), &hoverRange));
            return;
        }
    }

    // 2. Member / static access
    if ((span.isMember || span.isStatic) && !span.receiver.empty()) {
        if (span.receiver == "glb") {
            auto it = table.globalFields.find(span.word);
            if (it != table.globalFields.end()) {
                const std::string t = it->second.empty() ? "any" : it->second;
                sendResult(out, id, makeHoverResponse("```zuv\n(global) glb." + span.word + ": " + t + "\n```", &hoverRange));
                return;
            }
        }
        if (const StdSymbol* modMember = StdLib::findMember(span.receiver, span.word)) {
            sendResult(out, id, makeHoverResponse(buildStdMarkdown(*modMember), &hoverRange));
            return;
        }
        const std::string inferred = normalizeInferredType(table.inferredTypeOf(span.receiver, byteOffset));
        if (!inferred.empty()) {
            if (const StdSymbol* inferredMember = StdLib::findMember(inferred, span.word)) {
                sendResult(out, id, makeHoverResponse(buildStdMarkdown(*inferredMember), &hoverRange));
                return;
            }
            if (inferred == "stat") {
                for (const StdSymbol& f : StdLib::statFields()) {
                    if (f.name == span.word) {
                        sendResult(out, id, makeHoverResponse(buildStdMarkdown(f), &hoverRange));
                        return;
                    }
                }
            }
        }
        const std::string typeKey = !inferred.empty() ? inferred : span.receiver;
        for (const Symbol* m : table.membersOfType(typeKey)) {
            if (m->name == span.word) {
                sendResult(out, id, makeHoverResponse(buildSymbolMarkdown(*m), &hoverRange));
                return;
            }
        }
    }

    // 3. Local / global symbol
    if (const Symbol* sym = table.resolveAt(span.word, byteOffset)) {
        sendResult(out, id, makeHoverResponse(buildSymbolMarkdown(*sym), &hoverRange));
        return;
    }

    // 4. Imported symbol
    const ResolvedExternalSymbol ext = moduleResolver_.resolveImportedSymbol(uri, table, span.word, documents_);
    if (ext.found) {
        const std::string note = ext.isPrivateError
            ? "*Error: unexported (lowercase) symbol in `" + ModuleResolver::uriToFilePath(ext.targetUri) + "`*"
            : "*Imported from `" + ModuleResolver::uriToFilePath(ext.targetUri) + "`*";
        sendResult(out, id, makeHoverResponse(buildSymbolMarkdown(ext.symbol, note), &hoverRange));
        return;
    }

    // 5. Stdlib module / builtin / keyword
    if (const StdModule* mod = StdLib::findModule(span.word)) {
        sendResult(out, id, makeHoverResponse("```zuv\n(module) " + mod->importPath + "\n```\n\n" + mod->summary, &hoverRange));
        return;
    }
    if (const StdSymbol* b = StdLib::findBuiltin(span.word)) {
        sendResult(out, id, makeHoverResponse(buildStdMarkdown(*b), &hoverRange));
        return;
    }
    if (const StdSymbol* kw = StdLib::findKeyword(span.word)) {
        sendResult(out, id, makeHoverResponse(buildStdMarkdown(*kw), &hoverRange));
        return;
    }

    sendResult(out, id, JsonValue::makeNull());
}

void LSP::handleDocumentSymbol(const JsonValue& id, const JsonValue* params, std::ostream& out) {
    JsonValue outArr = JsonValue::makeArray();
    if (!params) {
        sendResult(out, id, std::move(outArr));
        return;
    }
    const JsonValue* textDoc = params->get("textDocument");
    if (!textDoc) {
        sendResult(out, id, std::move(outArr));
        return;
    }
    const std::string uri = textDoc->getString("uri");
    auto stIt = symbolTables_.find(uri);
    if (stIt == symbolTables_.end() || stIt->second.scopes.empty()) {
        sendResult(out, id, std::move(outArr));
        return;
    }

    const SymbolTable& table = stIt->second;
    for (size_t idx : table.scopes[0].symbolIndices) {
        const Symbol& sym = table.symbols[idx];
        JsonValue entry = JsonValue::makeObject();
        entry.set("name", JsonValue::makeString(sym.name));
        entry.set("kind", JsonValue::makeInt(lspSymbolKind(sym.kind)));
        if (!sym.returnType.empty()) {
            entry.set("detail", JsonValue::makeString(":: " + sym.returnType));
        } else if (!sym.type.empty()) {
            entry.set("detail", JsonValue::makeString(sym.type));
        }
        const JsonValue selRange = makeRange(sym.line, sym.col, sym.line, sym.col + std::max<uint32_t>(1, sym.length));
        entry.set("range", selRange);
        entry.set("selectionRange", selRange);

        if (sym.kind == SymbolKind::Object || sym.kind == SymbolKind::Enum) {
            JsonValue children = JsonValue::makeArray();
            for (const Symbol* member : table.membersOfType(sym.name)) {
                JsonValue child = JsonValue::makeObject();
                child.set("name", JsonValue::makeString(member->name));
                child.set("kind", JsonValue::makeInt(lspSymbolKind(member->kind)));
                const JsonValue cr = makeRange(member->line, member->col, member->line, member->col + std::max<uint32_t>(1, member->length));
                child.set("range", cr);
                child.set("selectionRange", cr);
                children.pushBack(std::move(child));
            }
            entry.set("children", std::move(children));
        }
        outArr.pushBack(std::move(entry));
    }

    (void)kSymModule;
    (void)kSymProperty;
    sendResult(out, id, std::move(outArr));
}

void LSP::handleSemanticTokensFull(const JsonValue& id, const JsonValue* params, std::ostream& out) {
    JsonValue data = JsonValue::makeArray();
    if (params) {
        const JsonValue* textDoc = params->get("textDocument");
        if (textDoc) {
            const std::string uri = textDoc->getString("uri");
            auto lexIt = lexCache_.find(uri);
            auto stIt = symbolTables_.find(uri);
            if (lexIt != lexCache_.end() && stIt != symbolTables_.end()) {
                const auto& tokens = lexIt->second.tokens;
                const SymbolTable& table = stIt->second;

                std::unordered_map<size_t, const Symbol*> declByOffset;
                for (const Symbol& sym : table.symbols) {
                    declByOffset[sym.declOffset] = &sym;
                }

                uint32_t prevLine = 0;
                uint32_t prevCol = 0;

                for (size_t i = 0; i < tokens.size(); ++i) {
                    const Token& tok = tokens[i];
                    if (tok.length == 0 || tok.kind == TokenKind::EndOfFile || tok.kind == TokenKind::Newline ||
                        tok.kind == TokenKind::LineComment || tok.kind == TokenKind::BlockComment ||
                        tok.kind == TokenKind::String || tok.kind == TokenKind::TemplateChunk ||
                        tok.kind == TokenKind::TemplateExprStart || tok.kind == TokenKind::TemplateExprEnd ||
                        tok.kind == TokenKind::Number || tok.kind == TokenKind::Operator ||
                        tok.kind == TokenKind::Punctuation || tok.kind == TokenKind::Error) {
                        continue;
                    }

                    bool emitTok = true;
                    uint32_t tokType = kTokVariable;
                    uint32_t tokMods = 0;

                    if (tok.kind == TokenKind::Attribute) {
                        tokType = kTokDecorator;
                    } else if (tok.kind == TokenKind::MacroStringify) {
                        tokType = kTokMacro;
                    } else if (tok.kind == TokenKind::TypeKeyword) {
                        tokType = kTokType;
                        tokMods = kModDefaultLibrary;
                    } else if (tok.kind == TokenKind::Keyword) {
                        tokType = kTokKeyword;
                    } else if (tok.kind == TokenKind::ConstantLiteral) {
                        tokType = kTokKeyword;
                        tokMods = kModReadonly;
                    } else if (tok.kind == TokenKind::Identifier) {
                        const Token* prevTok = (i > 0) ? &tokens[i - 1] : nullptr;
                        size_t pIdx = i;
                        while (pIdx > 0 &&
                               (tokens[pIdx - 1].kind == TokenKind::Newline ||
                                tokens[pIdx - 1].kind == TokenKind::LineComment ||
                                tokens[pIdx - 1].kind == TokenKind::BlockComment)) {
                            --pIdx;
                        }
                        if (pIdx > 0) prevTok = &tokens[pIdx - 1];

                        const bool afterDot = prevTok && (prevTok->lexeme == "." || prevTok->lexeme == "?.");
                        const bool afterDoubleColon = prevTok && (prevTok->lexeme == "::");

                        size_t nIdx = i + 1;
                        while (nIdx < tokens.size() &&
                               (tokens[nIdx].kind == TokenKind::LineComment ||
                                tokens[nIdx].kind == TokenKind::BlockComment)) {
                            ++nIdx;
                        }
                        const Token* nextTok = (nIdx < tokens.size()) ? &tokens[nIdx] : nullptr;

                        auto declIt = declByOffset.find(tok.offset);
                        if (declIt != declByOffset.end()) {
                            tokType = semanticTypeForSymbol(declIt->second->kind);
                            tokMods = semanticModifiersForSymbol(*declIt->second, true);
                        } else if (afterDoubleColon) {
                            tokType = kTokMethod;
                            tokMods = kModStatic;
                        } else if (afterDot) {
                            if ((nextTok && nextTok->lexeme == "(") || isKnownStdMethodName(tok.lexeme)) {
                                tokType = kTokMethod;
                            } else {
                                tokType = kTokProperty;
                            }
                        } else if (StdLib::isStdModule(tok.lexeme)) {
                            tokType = kTokNamespace;
                            tokMods = kModDefaultLibrary;
                        } else if (StdLib::findBuiltin(tok.lexeme) != nullptr) {
                            tokType = kTokFunction;
                            tokMods = kModDefaultLibrary;
                        } else if (const Symbol* resolved = table.resolveAt(tok.lexeme, tok.offset)) {
                            tokType = semanticTypeForSymbol(resolved->kind);
                            tokMods = semanticModifiersForSymbol(*resolved, false);
                        } else if (SymbolTable::isUpperCaseConstantName(tok.lexeme)) {
                            tokType = kTokVariable;
                            tokMods = kModReadonly;
                        } else {
                            emitTok = false;
                        }
                    } else {
                        emitTok = false;
                    }

                    if (!emitTok) continue;
                    // Guarantee monotonic token ordering
                    if (tok.line < prevLine || (tok.line == prevLine && tok.col < prevCol)) {
                        continue;
                    }
                    const uint32_t deltaLine = tok.line - prevLine;
                    const uint32_t deltaChar = (deltaLine == 0) ? (tok.col - prevCol) : tok.col;
                    data.pushBack(JsonValue::makeInt(deltaLine));
                    data.pushBack(JsonValue::makeInt(deltaChar));
                    data.pushBack(JsonValue::makeInt(tok.length));
                    data.pushBack(JsonValue::makeInt(tokType));
                    data.pushBack(JsonValue::makeInt(tokMods));
                    prevLine = tok.line;
                    prevCol = tok.col;
                }
            }
        }
    }

    JsonValue result = JsonValue::makeObject();
    result.set("data", std::move(data));
    sendResult(out, id, std::move(result));
}

void LSP::handleDidOpen(const JsonValue* params, std::ostream& out) {
    if (!params) return;
    const JsonValue* textDoc = params->get("textDocument");
    if (!textDoc || !textDoc->isObject()) return;

    const std::string uri = textDoc->getString("uri");
    const std::string text = textDoc->getString("text");
    const int64_t version = textDoc->getInt("version", 0);
    if (uri.empty()) return;

    documents_.open(uri, text, version);
    analyzeAndPublish(uri, out);
}

void LSP::handleDidChange(const JsonValue* params, std::ostream& out) {
    if (!params) return;
    const JsonValue* textDoc = params->get("textDocument");
    const JsonValue* changes = params->get("contentChanges");
    if (!textDoc || !changes || !changes->isArray()) return;

    const std::string uri = textDoc->getString("uri");
    const int64_t version = textDoc->getInt("version", 0);
    if (uri.empty()) return;

    for (const JsonValue& change : changes->asArray()) {
        if (!change.isObject()) continue;
        const std::string text = change.getString("text");
        const JsonValue* range = change.get("range");
        if (range && range->isObject()) {
            const JsonValue* start = range->get("start");
            const JsonValue* end = range->get("end");
            if (start && end && start->isObject() && end->isObject()) {
                documents_.applyIncrementalChange(
                    uri,
                    static_cast<uint32_t>(std::max<int64_t>(0, start->getInt("line", 0))),
                    static_cast<uint32_t>(std::max<int64_t>(0, start->getInt("character", 0))),
                    static_cast<uint32_t>(std::max<int64_t>(0, end->getInt("line", 0))),
                    static_cast<uint32_t>(std::max<int64_t>(0, end->getInt("character", 0))),
                    text,
                    version
                );
                continue;
            }
        }
        documents_.updateFull(uri, text, version);
    }

    analyzeAndPublish(uri, out);
}

void LSP::handleDidClose(const JsonValue* params, std::ostream& out) {
    if (!params) return;
    const JsonValue* textDoc = params->get("textDocument");
    if (!textDoc) return;

    const std::string uri = textDoc->getString("uri");
    if (uri.empty()) return;

    documents_.close(uri);
    lexCache_.erase(uri);
    symbolTables_.erase(uri);
    moduleResolver_.invalidateUri(uri);

    JsonValue clearParams = JsonValue::makeObject();
    clearParams.set("uri", JsonValue::makeString(uri));
    clearParams.set("diagnostics", JsonValue::makeArray());
    sendNotification(out, "textDocument/publishDiagnostics", std::move(clearParams));
}

void LSP::handleDidSave(const JsonValue* params, std::ostream& out) {
    if (!params) return;
    const JsonValue* textDoc = params->get("textDocument");
    if (!textDoc) return;

    const std::string uri = textDoc->getString("uri");
    if (uri.empty()) return;
    analyzeAndPublish(uri, out);
}

void LSP::analyzeAndPublish(const std::string& uri, std::ostream& out) {
    const Document* doc = documents_.get(uri);
    if (!doc) return;

    LexResult lexed = Lexer::tokenize(doc->text, true, true);
    SymbolTable table = SymbolExtractor::extractFromTokens(uri, lexed.tokens);
    moduleResolver_.invalidateUri(uri);

    JsonValue diags = JsonValue::makeArray();
    for (const LexDiagnostic& d : lexed.diagnostics) {
        diags.pushBack(makeDiagnostic(d.line, d.col, d.length, 1, d.message));
    }
    addSemanticDiagnostics(uri, lexed, table, moduleResolver_, documents_, diags);

    symbolTables_[uri] = std::move(table);
    lexCache_[uri] = std::move(lexed);

    JsonValue params = JsonValue::makeObject();
    params.set("uri", JsonValue::makeString(uri));
    params.set("diagnostics", std::move(diags));
    sendNotification(out, "textDocument/publishDiagnostics", std::move(params));
}

void LSP::handleMessage(const JsonValue& message, std::ostream& out, bool& shouldExit, int& exitCode) {
    if (!message.isObject()) {
        sendError(out, JsonValue::makeNull(), kInvalidRequest, "JSON-RPC message must be an object");
        return;
    }

    const JsonValue* id = message.get("id");
    const bool hasId = (id != nullptr);
    const std::string method = message.getString("method");
    const JsonValue* params = message.get("params");

    if (method.empty()) {
        if (hasId) {
            sendError(out, *id, kInvalidRequest, "Missing method field");
        }
        return;
    }

    // Notifications (no id)
    if (!hasId) {
        if (method == "initialized" || method == "$/cancelRequest") {
            return;
        }
        if (method == "exit") {
            shouldExit = true;
            exitCode = shutdownRequested_ ? 0 : 1;
            return;
        }
        if (!initialized_) {
            return;
        }
        if (method == "textDocument/didOpen") {
            handleDidOpen(params, out);
        } else if (method == "textDocument/didChange") {
            handleDidChange(params, out);
        } else if (method == "textDocument/didClose") {
            handleDidClose(params, out);
        } else if (method == "textDocument/didSave") {
            handleDidSave(params, out);
        }
        return;
    }

    // Requests (have id)
    if (method == "initialize") {
        handleInitialize(*id, params, out);
        return;
    }
    if (!initialized_) {
        sendError(out, *id, kServerNotInitialized, "Server not initialized");
        return;
    }
    if (method == "shutdown") {
        shutdownRequested_ = true;
        sendResult(out, *id, JsonValue::makeNull());
        return;
    }
    if (method == "textDocument/hover") {
        handleHover(*id, params, out);
        return;
    }
    if (method == "textDocument/completion") {
        handleCompletion(*id, params, out);
        return;
    }
    if (method == "textDocument/definition") {
        handleDefinition(*id, params, out);
        return;
    }
    if (method == "textDocument/documentSymbol") {
        handleDocumentSymbol(*id, params, out);
        return;
    }
    if (method == "textDocument/semanticTokens/full") {
        handleSemanticTokensFull(*id, params, out);
        return;
    }

    sendError(out, *id, kMethodNotFound, "Method not found: " + method);
}

int LSP::run(std::istream& in, std::ostream& out) {
    std::cerr << "[zuv-lsp] Server started over stdio\n";
    bool shouldExit = false;
    int exitCode = 0;

    while (!shouldExit) {
        std::string body;
        bool eof = false;
        std::string readError;

        if (!readMessage(in, body, eof, readError)) {
            if (eof) {
                break;
            }
            std::cerr << "[zuv-lsp] Framing error: " << readError << "\n";
            sendError(out, JsonValue::makeNull(), kParseError, readError);
            break;
        }

        JsonValue message;
        std::string parseError;
        if (!JsonValue::parse(body, message, parseError)) {
            std::cerr << "[zuv-lsp] JSON parse error: " << parseError << "\n";
            sendError(out, JsonValue::makeNull(), kParseError, parseError);
            continue;
        }

        handleMessage(message, out, shouldExit, exitCode);
    }

    return exitCode;
}

int LSP::runServer() {
    LSP server;
    return server.run(std::cin, std::cout);
}
