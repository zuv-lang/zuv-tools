#include "LSP.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace {

constexpr size_t kMaxMessageBytes = 64 * 1024 * 1024; // 64 MiB safety limit

// JSON-RPC 2.0 / LSP error codes
constexpr int64_t kParseError = -32700;
constexpr int64_t kInvalidRequest = -32600;
constexpr int64_t kMethodNotFound = -32601;
constexpr int64_t kServerNotInitialized = -32002;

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

void LSP::handleHover(const JsonValue& id, const JsonValue* /*params*/, std::ostream& out) {
    // Full hover documentation is implemented in Phase 4.3.
    sendResult(out, id, JsonValue::makeNull());
}

void LSP::handleCompletion(const JsonValue& id, const JsonValue* /*params*/, std::ostream& out) {
    // Full completion items are implemented in Phase 4.1.
    JsonValue result = JsonValue::makeObject();
    result.set("isIncomplete", JsonValue::makeBool(false));
    result.set("items", JsonValue::makeArray());
    sendResult(out, id, std::move(result));
}

void LSP::handleDefinition(const JsonValue& id, const JsonValue* /*params*/, std::ostream& out) {
    // Full definition resolution is implemented in Phase 4.2.
    sendResult(out, id, JsonValue::makeNull());
}

void LSP::handleDocumentSymbol(const JsonValue& id, const JsonValue* /*params*/, std::ostream& out) {
    sendResult(out, id, JsonValue::makeArray());
}

void LSP::handleSemanticTokensFull(const JsonValue& id, const JsonValue* /*params*/, std::ostream& out) {
    // Full AST-driven semantic tokens are implemented in Phase 4.4.
    JsonValue result = JsonValue::makeObject();
    result.set("data", JsonValue::makeArray());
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

    // Clear published diagnostics for closed documents.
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
    JsonValue diags = JsonValue::makeArray();

    for (const LexDiagnostic& d : lexed.diagnostics) {
        JsonValue start = JsonValue::makeObject();
        start.set("line", JsonValue::makeInt(d.line));
        start.set("character", JsonValue::makeInt(d.col));

        JsonValue end = JsonValue::makeObject();
        end.set("line", JsonValue::makeInt(d.line));
        end.set("character", JsonValue::makeInt(d.col + std::max<uint32_t>(1, d.length)));

        JsonValue range = JsonValue::makeObject();
        range.set("start", std::move(start));
        range.set("end", std::move(end));

        JsonValue item = JsonValue::makeObject();
        item.set("range", std::move(range));
        item.set("severity", JsonValue::makeInt(1)); // Error
        item.set("source", JsonValue::makeString("zuv-lsp"));
        item.set("message", JsonValue::makeString(d.message));
        diags.pushBack(std::move(item));
    }

    symbolTables_[uri] = SymbolExtractor::extractFromTokens(uri, lexed.tokens);
    moduleResolver_.invalidateUri(uri);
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
