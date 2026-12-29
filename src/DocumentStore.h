#ifndef ZUV_DOCUMENT_STORE_H
#define ZUV_DOCUMENT_STORE_H

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

struct Position {
    uint32_t line = 0;      // 0-based line index
    uint32_t character = 0; // 0-based UTF-16 code unit offset
};

struct Document {
    std::string uri;
    std::string text;
    int64_t version = 0;
    std::vector<size_t> lineStarts; // byte offset of each line start
};

class DocumentStore {
public:
    void open(const std::string& uri, std::string text, int64_t version);
    bool updateFull(const std::string& uri, std::string text, int64_t version);
    bool applyIncrementalChange(
        const std::string& uri,
        uint32_t startLine,
        uint32_t startChar,
        uint32_t endLine,
        uint32_t endChar,
        const std::string& replacement,
        int64_t version
    );
    void close(const std::string& uri);

    const Document* get(const std::string& uri) const;
    std::vector<std::string> allUris() const;

    static std::vector<size_t> computeLineStarts(const std::string& text);
    static size_t offsetFromPosition(const Document& doc, uint32_t line, uint32_t utf16Char);
    static Position positionFromOffset(const Document& doc, size_t byteOffset);
    static size_t utf16Length(const std::string& utf8, size_t start = 0, size_t byteLen = std::string::npos);

private:
    std::unordered_map<std::string, Document> documents_;
};

#endif // ZUV_DOCUMENT_STORE_H
