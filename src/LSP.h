#ifndef ZUV_LSP_H
#define ZUV_LSP_H

#include "DocumentStore.h"
#include "Json.h"
#include "Lexer.h"
#include "ModuleResolver.h"
#include "SymbolTable.h"

#include <istream>
#include <ostream>
#include <string>
#include <unordered_map>

class LSP {
public:
    static int runServer();
    int run(std::istream& in, std::ostream& out);

private:
    DocumentStore documents_;
    std::unordered_map<std::string, LexResult> lexCache_;
    std::unordered_map<std::string, SymbolTable> symbolTables_;
    ModuleResolver moduleResolver_;
    bool initialized_ = false;
    bool shutdownRequested_ = false;

    static bool readMessage(std::istream& in, std::string& body, bool& eof, std::string& error);
    static void sendMessage(std::ostream& out, const JsonValue& message);
    static void sendResult(std::ostream& out, const JsonValue& id, JsonValue result);
    static void sendError(std::ostream& out, const JsonValue& id, int64_t code, const std::string& message);
    static void sendNotification(std::ostream& out, const std::string& method, JsonValue params);

    void handleMessage(const JsonValue& message, std::ostream& out, bool& shouldExit, int& exitCode);
    void handleInitialize(const JsonValue& id, const JsonValue* params, std::ostream& out);
    void handleHover(const JsonValue& id, const JsonValue* params, std::ostream& out);
    void handleCompletion(const JsonValue& id, const JsonValue* params, std::ostream& out);
    void handleDefinition(const JsonValue& id, const JsonValue* params, std::ostream& out);
    void handleDocumentSymbol(const JsonValue& id, const JsonValue* params, std::ostream& out);
    void handleSemanticTokensFull(const JsonValue& id, const JsonValue* params, std::ostream& out);

    void handleDidOpen(const JsonValue* params, std::ostream& out);
    void handleDidChange(const JsonValue* params, std::ostream& out);
    void handleDidClose(const JsonValue* params, std::ostream& out);
    void handleDidSave(const JsonValue* params, std::ostream& out);

    void analyzeAndPublish(const std::string& uri, std::ostream& out);
};

#endif // ZUV_LSP_H
