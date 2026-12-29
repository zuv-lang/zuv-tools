#ifndef ZUV_LEXER_H
#define ZUV_LEXER_H

#include <cstdint>
#include <string>
#include <vector>

enum class TokenKind {
    EndOfFile,
    Newline,
    Identifier,
    Keyword,
    TypeKeyword,
    ConstantLiteral,
    Number,
    String,
    TemplateChunk,
    TemplateExprStart,
    TemplateExprEnd,
    Attribute,
    MacroStringify,
    LineComment,
    BlockComment,
    Operator,
    Punctuation,
    Error
};

struct Token {
    TokenKind kind = TokenKind::EndOfFile;
    std::string lexeme;
    uint32_t line = 0;       // 0-based LSP line
    uint32_t col = 0;        // 0-based UTF-16 code unit column
    uint32_t length = 0;     // length in UTF-16 code units
    size_t offset = 0;       // UTF-8 byte offset in source
    size_t byteLength = 0;   // length in UTF-8 bytes
};

struct LexDiagnostic {
    uint32_t line = 0;
    uint32_t col = 0;
    uint32_t length = 1;
    std::string message;
};

struct LexResult {
    std::vector<Token> tokens;
    std::vector<LexDiagnostic> diagnostics;
};

class Lexer {
public:
    static LexResult tokenize(
        const std::string& source,
        bool includeComments = false,
        bool includeNewlines = false
    );
    static bool isKeyword(const std::string& word);
    static bool isTypeKeyword(const std::string& word);
    static bool isConstantLiteral(const std::string& word);
    static const char* tokenKindName(TokenKind kind);
};

#endif // ZUV_LEXER_H
