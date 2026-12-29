#include "Lexer.h"

#include <unordered_set>

namespace {

bool isAsciiAlpha(char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
}

bool isAsciiDigit(char ch) {
    return ch >= '0' && ch <= '9';
}

bool isHexDigit(char ch) {
    return isAsciiDigit(ch) || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
}

bool isOctalDigit(char ch) {
    return ch >= '0' && ch <= '7';
}

bool isIdentStart(char ch) {
    return isAsciiAlpha(ch) || ch == '_';
}

bool isIdentPart(char ch) {
    return isIdentStart(ch) || isAsciiDigit(ch);
}

// Consumes one UTF-8 character from src[pos] and returns UTF-16 unit width (1 or 2).
uint32_t consumeUtf8Char(const std::string& src, size_t& pos) {
    const unsigned char lead = static_cast<unsigned char>(src[pos]);
    if (lead < 0x80) {
        ++pos;
        return 1;
    }
    if ((lead & 0xE0) == 0xC0 && pos + 1 < src.size() &&
        (static_cast<unsigned char>(src[pos + 1]) & 0xC0) == 0x80) {
        pos += 2;
        return 1;
    }
    if ((lead & 0xF0) == 0xE0 && pos + 2 < src.size() &&
        (static_cast<unsigned char>(src[pos + 1]) & 0xC0) == 0x80 &&
        (static_cast<unsigned char>(src[pos + 2]) & 0xC0) == 0x80) {
        pos += 3;
        return 1;
    }
    if ((lead & 0xF8) == 0xF0 && pos + 3 < src.size() &&
        (static_cast<unsigned char>(src[pos + 1]) & 0xC0) == 0x80 &&
        (static_cast<unsigned char>(src[pos + 2]) & 0xC0) == 0x80 &&
        (static_cast<unsigned char>(src[pos + 3]) & 0xC0) == 0x80) {
        pos += 4;
        return 2;
    }
    ++pos;
    return 1;
}

class Scanner {
public:
    Scanner(const std::string& src, bool includeComments, bool includeNewlines)
        : src_(src), includeComments_(includeComments), includeNewlines_(includeNewlines) {}

    LexResult run() {
        while (pos_ < src_.size()) {
            if (!templateBraceStack_.empty() && mode_ == Mode::TemplateText) {
                scanTemplateText();
                continue;
            }
            scanNormal();
        }

        if (mode_ == Mode::TemplateText) {
            result_.diagnostics.push_back({
                templateStartLine_,
                templateStartCol_,
                1,
                "Unterminated template literal"
            });
        }

        Token eof;
        eof.kind = TokenKind::EndOfFile;
        eof.line = line_;
        eof.col = col_;
        eof.length = 0;
        eof.offset = pos_;
        eof.byteLength = 0;
        result_.tokens.push_back(std::move(eof));
        return std::move(result_);
    }

private:
    enum class Mode {
        Normal,
        TemplateText
    };

    const std::string& src_;
    bool includeComments_;
    bool includeNewlines_;
    size_t pos_ = 0;
    uint32_t line_ = 0;
    uint32_t col_ = 0;
    Mode mode_ = Mode::Normal;
    std::vector<int> templateBraceStack_;
    uint32_t templateStartLine_ = 0;
    uint32_t templateStartCol_ = 0;
    LexResult result_;

    struct Cursor {
        size_t pos;
        uint32_t line;
        uint32_t col;
    };

    Cursor save() const {
        return { pos_, line_, col_ };
    }

    char peek(size_t offset = 0) const {
        return (pos_ + offset < src_.size()) ? src_[pos_ + offset] : '\0';
    }

    void advanceAscii(size_t count = 1) {
        for (size_t i = 0; i < count && pos_ < src_.size(); ++i) {
            ++pos_;
            ++col_;
        }
    }

    void advanceNewline() {
        if (pos_ < src_.size() && src_[pos_] == '\r') {
            ++pos_;
            if (pos_ < src_.size() && src_[pos_] == '\n') {
                ++pos_;
            }
        } else if (pos_ < src_.size() && src_[pos_] == '\n') {
            ++pos_;
        }
        ++line_;
        col_ = 0;
    }

    void emit(TokenKind kind, const Cursor& start, uint32_t utf16Len) {
        Token tok;
        tok.kind = kind;
        tok.offset = start.pos;
        tok.byteLength = pos_ - start.pos;
        tok.lexeme = src_.substr(start.pos, tok.byteLength);
        tok.line = start.line;
        tok.col = start.col;
        tok.length = utf16Len;
        result_.tokens.push_back(std::move(tok));
    }

    void scanTemplateText() {
        const Cursor start = save();
        uint32_t utf16Len = 0;

        while (pos_ < src_.size()) {
            const char ch = src_[pos_];
            if (ch == '`') {
                if (pos_ > start.pos) {
                    emit(TokenKind::TemplateChunk, start, utf16Len);
                }
                const Cursor endStart = save();
                advanceAscii(1);
                emit(TokenKind::TemplateChunk, endStart, 1);
                templateBraceStack_.pop_back();
                mode_ = Mode::Normal;
                return;
            }
            if (ch == '$' && peek(1) == '{') {
                if (pos_ > start.pos) {
                    emit(TokenKind::TemplateChunk, start, utf16Len);
                }
                const Cursor exprStart = save();
                advanceAscii(2);
                emit(TokenKind::TemplateExprStart, exprStart, 2);
                mode_ = Mode::Normal;
                return;
            }
            if (ch == '\\' && pos_ + 1 < src_.size()) {
                advanceAscii(1);
                ++utf16Len;
                if (peek() == '\r' || peek() == '\n') {
                    advanceNewline();
                    utf16Len = 0; // multiline token length uses start-line span
                } else {
                    const uint32_t width = consumeUtf8Char(src_, pos_);
                    col_ += width;
                    utf16Len += width;
                }
                continue;
            }
            if (ch == '\r' || ch == '\n') {
                advanceNewline();
                // Keep first-line length for single-line tokens; for multiline chunks store UTF-16 byte width fallback = 1
                utf16Len += 1;
                continue;
            }
            const uint32_t width = consumeUtf8Char(src_, pos_);
            col_ += width;
            utf16Len += width;
        }

        if (pos_ > start.pos) {
            emit(TokenKind::TemplateChunk, start, utf16Len);
        }
    }

    void scanLineComment() {
        const Cursor start = save();
        advanceAscii(2);
        uint32_t utf16Len = 2;
        while (pos_ < src_.size() && src_[pos_] != '\r' && src_[pos_] != '\n') {
            const uint32_t width = consumeUtf8Char(src_, pos_);
            col_ += width;
            utf16Len += width;
        }
        if (includeComments_) {
            emit(TokenKind::LineComment, start, utf16Len);
        }
    }

    void scanBlockComment() {
        const Cursor start = save();
        advanceAscii(2);
        uint32_t utf16Len = 2;
        bool closed = false;
        while (pos_ < src_.size()) {
            if (src_[pos_] == '*' && peek(1) == '/') {
                advanceAscii(2);
                utf16Len += 2;
                closed = true;
                break;
            }
            if (src_[pos_] == '\r' || src_[pos_] == '\n') {
                advanceNewline();
                utf16Len += 1;
                continue;
            }
            const uint32_t width = consumeUtf8Char(src_, pos_);
            col_ += width;
            utf16Len += width;
        }
        if (!closed) {
            result_.diagnostics.push_back({
                start.line,
                start.col,
                2,
                "Unterminated block comment"
            });
        }
        if (includeComments_) {
            emit(TokenKind::BlockComment, start, utf16Len);
        }
    }

    void scanQuotedString(char quote) {
        const Cursor start = save();
        advanceAscii(1);
        uint32_t utf16Len = 1;
        bool closed = false;

        while (pos_ < src_.size()) {
            const char ch = src_[pos_];
            if (ch == quote) {
                advanceAscii(1);
                ++utf16Len;
                closed = true;
                break;
            }
            if (ch == '\\' && pos_ + 1 < src_.size()) {
                advanceAscii(1);
                ++utf16Len;
                if (peek() == '\r' || peek() == '\n') {
                    advanceNewline();
                    ++utf16Len;
                } else {
                    const uint32_t width = consumeUtf8Char(src_, pos_);
                    col_ += width;
                    utf16Len += width;
                }
                continue;
            }
            if (ch == '\r' || ch == '\n') {
                break;
            }
            const uint32_t width = consumeUtf8Char(src_, pos_);
            col_ += width;
            utf16Len += width;
        }

        if (!closed) {
            result_.diagnostics.push_back({
                start.line,
                start.col,
                utf16Len,
                "Unterminated string literal"
            });
        }
        emit(TokenKind::String, start, utf16Len);
    }

    void scanNumber() {
        const Cursor start = save();
        if (peek() == '0' && (peek(1) == 'x' || peek(1) == 'X')) {
            advanceAscii(2);
            while (isHexDigit(peek())) advanceAscii(1);
            if (pos_ - start.pos == 2) {
                result_.diagnostics.push_back({
                    start.line, start.col, 2, "Invalid hexadecimal literal"
                });
            }
            emit(TokenKind::Number, start, col_ - start.col);
            return;
        }
        if (peek() == '0' && (peek(1) == 'b' || peek(1) == 'B')) {
            advanceAscii(2);
            while (peek() == '0' || peek() == '1') advanceAscii(1);
            if (pos_ - start.pos == 2) {
                result_.diagnostics.push_back({
                    start.line, start.col, 2, "Invalid binary literal"
                });
            }
            emit(TokenKind::Number, start, col_ - start.col);
            return;
        }
        if (peek() == '0' && (peek(1) == 'o' || peek(1) == 'O')) {
            advanceAscii(2);
            while (isOctalDigit(peek())) advanceAscii(1);
            if (pos_ - start.pos == 2) {
                result_.diagnostics.push_back({
                    start.line, start.col, 2, "Invalid octal literal"
                });
            }
            emit(TokenKind::Number, start, col_ - start.col);
            return;
        }

        while (isAsciiDigit(peek())) advanceAscii(1);

        bool isFloat = false;
        if (peek() == '.' && isAsciiDigit(peek(1))) {
            isFloat = true;
            advanceAscii(1);
            while (isAsciiDigit(peek())) advanceAscii(1);
        }

        if (peek() == 'e' || peek() == 'E') {
            const size_t expOffset = (peek(1) == '+' || peek(1) == '-') ? 2 : 1;
            if (isAsciiDigit(peek(expOffset))) {
                isFloat = true;
                advanceAscii(expOffset);
                while (isAsciiDigit(peek())) advanceAscii(1);
            }
        }

        if (!isFloat && peek() == 'n') {
            advanceAscii(1);
        }

        emit(TokenKind::Number, start, col_ - start.col);
    }

    void scanIdentifier() {
        const Cursor start = save();
        while (isIdentPart(peek())) advanceAscii(1);
        const std::string word = src_.substr(start.pos, pos_ - start.pos);
        if (Lexer::isConstantLiteral(word)) {
            emit(TokenKind::ConstantLiteral, start, col_ - start.col);
        } else if (Lexer::isTypeKeyword(word)) {
            emit(TokenKind::TypeKeyword, start, col_ - start.col);
        } else if (Lexer::isKeyword(word)) {
            emit(TokenKind::Keyword, start, col_ - start.col);
        } else {
            emit(TokenKind::Identifier, start, col_ - start.col);
        }
    }

    bool matchOperator(const char* op, size_t len, TokenKind kind = TokenKind::Operator) {
        if (src_.compare(pos_, len, op) == 0) {
            const Cursor start = save();
            advanceAscii(len);
            emit(kind, start, static_cast<uint32_t>(len));
            return true;
        }
        return false;
    }

    void scanNormal() {
        const char ch = src_[pos_];

        if (ch == ' ' || ch == '\t') {
            advanceAscii(1);
            return;
        }
        if (ch == '\r' || ch == '\n') {
            const Cursor start = save();
            advanceNewline();
            if (includeNewlines_) {
                emit(TokenKind::Newline, start, 1);
            }
            return;
        }
        if (ch == '/' && peek(1) == '/') {
            scanLineComment();
            return;
        }
        if (ch == '/' && peek(1) == '*') {
            scanBlockComment();
            return;
        }
        if (ch == '"' || ch == '\'') {
            scanQuotedString(ch);
            return;
        }
        if (ch == '`') {
            const Cursor start = save();
            templateStartLine_ = start.line;
            templateStartCol_ = start.col;
            advanceAscii(1);
            emit(TokenKind::TemplateChunk, start, 1);
            templateBraceStack_.push_back(0);
            mode_ = Mode::TemplateText;
            return;
        }
        if (ch == '@' && isIdentStart(peek(1))) {
            const Cursor start = save();
            advanceAscii(1);
            while (isIdentPart(peek())) advanceAscii(1);
            emit(TokenKind::Attribute, start, col_ - start.col);
            return;
        }
        if (ch == '#' && isIdentStart(peek(1))) {
            const Cursor start = save();
            advanceAscii(1);
            while (isIdentPart(peek())) advanceAscii(1);
            emit(TokenKind::MacroStringify, start, col_ - start.col);
            return;
        }
        if (isAsciiDigit(ch)) {
            scanNumber();
            return;
        }
        if (isIdentStart(ch)) {
            scanIdentifier();
            return;
        }

        // Track nested braces inside template literal interpolations (${...})
        if (ch == '{') {
            if (!templateBraceStack_.empty()) {
                ++templateBraceStack_.back();
            }
            matchOperator("{", 1, TokenKind::Punctuation);
            return;
        }
        if (ch == '}') {
            if (!templateBraceStack_.empty()) {
                if (templateBraceStack_.back() == 0) {
                    const Cursor start = save();
                    advanceAscii(1);
                    emit(TokenKind::TemplateExprEnd, start, 1);
                    mode_ = Mode::TemplateText;
                    return;
                }
                --templateBraceStack_.back();
            }
            matchOperator("}", 1, TokenKind::Punctuation);
            return;
        }

        // 3-char operators
        if (matchOperator(">>>", 3)) return;
        if (matchOperator("**=", 3)) return;
        if (matchOperator("...", 3)) return;

        // 2-char operators
        if (matchOperator("<<", 2)) return;
        if (matchOperator(">>", 2)) return;
        if (matchOperator("**", 2)) return;
        if (matchOperator("+=", 2)) return;
        if (matchOperator("-=", 2)) return;
        if (matchOperator("*=", 2)) return;
        if (matchOperator("/=", 2)) return;
        if (matchOperator("%=", 2)) return;
        if (matchOperator("&=", 2)) return;
        if (matchOperator("|=", 2)) return;
        if (matchOperator("^=", 2)) return;
        if (matchOperator("++", 2)) return;
        if (matchOperator("--", 2)) return;
        if (matchOperator("==", 2)) return;
        if (matchOperator("!=", 2)) return;
        if (matchOperator("<=", 2)) return;
        if (matchOperator(">=", 2)) return;
        if (matchOperator("&&", 2)) return;
        if (matchOperator("||", 2)) return;
        if (matchOperator("??", 2)) return;
        if (matchOperator("?.", 2)) return;
        if (matchOperator("->", 2)) return;
        if (matchOperator("=>", 2)) return;
        if (matchOperator("::", 2)) return;

        // 1-char punctuation & operators
        if (ch == '(' || ch == ')' || ch == '[' || ch == ']' ||
            ch == ',' || ch == ';' || ch == '.') {
            const Cursor start = save();
            advanceAscii(1);
            emit(TokenKind::Punctuation, start, 1);
            return;
        }
        if (ch == '+' || ch == '-' || ch == '*' || ch == '/' || ch == '%' ||
            ch == '=' || ch == '!' || ch == '<' || ch == '>' ||
            ch == '&' || ch == '|' || ch == '^' || ch == '~' ||
            ch == '?' || ch == ':') {
            const Cursor start = save();
            advanceAscii(1);
            emit(TokenKind::Operator, start, 1);
            return;
        }

        // Unexpected character (keep UTF-16 position accurate)
        const Cursor start = save();
        const uint32_t width = consumeUtf8Char(src_, pos_);
        col_ += width;
        emit(TokenKind::Error, start, width);
        result_.diagnostics.push_back({
            start.line,
            start.col,
            width,
            "Unexpected character '" + src_.substr(start.pos, pos_ - start.pos) + "'"
        });
    }
};

} // namespace

bool Lexer::isKeyword(const std::string& word) {
    static const std::unordered_set<std::string> kKeywords = {
        "if", "els", "wh", "fr", "in", "of", "brk", "cont", "sw", "ret",
        "try", "cth", "fin", "thr",
        "asc", "ascST", "awt", "spn", "jn", "wrk",
        "imp", "frm", "pub",
        "obj", "enum", "typ", "type", "let", "macro", "extern", "unsafe",
        "size", "as", "new", "self",
        "and", "or", "not"
    };
    return kKeywords.count(word) > 0;
}

bool Lexer::isTypeKeyword(const std::string& word) {
    static const std::unordered_set<std::string> kTypes = {
        "num", "int", "float", "f32",
        "i8", "i16", "i32", "i64", "i128",
        "u8", "u16", "u32", "u64", "u128",
        "byte", "ptr", "str", "bool", "void", "any",
        "BigInt", "Prm", "sym"
    };
    return kTypes.count(word) > 0;
}

bool Lexer::isConstantLiteral(const std::string& word) {
    static const std::unordered_set<std::string> kConstants = {
        "true", "false", "nil", "und", "nan", "Infinity"
    };
    return kConstants.count(word) > 0;
}

const char* Lexer::tokenKindName(TokenKind kind) {
    switch (kind) {
        case TokenKind::EndOfFile: return "EndOfFile";
        case TokenKind::Newline: return "Newline";
        case TokenKind::Identifier: return "Identifier";
        case TokenKind::Keyword: return "Keyword";
        case TokenKind::TypeKeyword: return "TypeKeyword";
        case TokenKind::ConstantLiteral: return "ConstantLiteral";
        case TokenKind::Number: return "Number";
        case TokenKind::String: return "String";
        case TokenKind::TemplateChunk: return "TemplateChunk";
        case TokenKind::TemplateExprStart: return "TemplateExprStart";
        case TokenKind::TemplateExprEnd: return "TemplateExprEnd";
        case TokenKind::Attribute: return "Attribute";
        case TokenKind::MacroStringify: return "MacroStringify";
        case TokenKind::LineComment: return "LineComment";
        case TokenKind::BlockComment: return "BlockComment";
        case TokenKind::Operator: return "Operator";
        case TokenKind::Punctuation: return "Punctuation";
        case TokenKind::Error: return "Error";
    }
    return "Unknown";
}

LexResult Lexer::tokenize(const std::string& source, bool includeComments, bool includeNewlines) {
    Scanner scanner(source, includeComments, includeNewlines);
    return scanner.run();
}
