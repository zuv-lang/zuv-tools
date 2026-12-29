#include "DocumentStore.h"

#include <algorithm>

namespace {

// Decodes one UTF-8 code point starting at text[pos], advancing pos,
// and returns the number of UTF-16 code units required (1 or 2).
uint32_t nextUtf16Units(const std::string& text, size_t& pos) {
    const unsigned char lead = static_cast<unsigned char>(text[pos]);
    if (lead < 0x80) {
        ++pos;
        return 1;
    }
    if ((lead & 0xE0) == 0xC0 && pos + 1 < text.size()) {
        const unsigned char b1 = static_cast<unsigned char>(text[pos + 1]);
        if ((b1 & 0xC0) == 0x80) {
            pos += 2;
            return 1;
        }
    } else if ((lead & 0xF0) == 0xE0 && pos + 2 < text.size()) {
        const unsigned char b1 = static_cast<unsigned char>(text[pos + 1]);
        const unsigned char b2 = static_cast<unsigned char>(text[pos + 2]);
        if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80) {
            pos += 3;
            return 1;
        }
    } else if ((lead & 0xF8) == 0xF0 && pos + 3 < text.size()) {
        const unsigned char b1 = static_cast<unsigned char>(text[pos + 1]);
        const unsigned char b2 = static_cast<unsigned char>(text[pos + 2]);
        const unsigned char b3 = static_cast<unsigned char>(text[pos + 3]);
        if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80 && (b3 & 0xC0) == 0x80) {
            pos += 4;
            return 2; // supplementary plane -> UTF-16 surrogate pair
        }
    }
    ++pos;
    return 1;
}

size_t lineContentEnd(const Document& doc, uint32_t line) {
    size_t end = (static_cast<size_t>(line) + 1 < doc.lineStarts.size())
        ? doc.lineStarts[line + 1]
        : doc.text.size();
    if (end > doc.lineStarts[line] && doc.text[end - 1] == '\n') {
        --end;
    }
    if (end > doc.lineStarts[line] && doc.text[end - 1] == '\r') {
        --end;
    }
    return end;
}

} // namespace

std::vector<size_t> DocumentStore::computeLineStarts(const std::string& text) {
    std::vector<size_t> starts;
    starts.push_back(0);
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') {
                ++i;
            }
            starts.push_back(i + 1);
        } else if (text[i] == '\n') {
            starts.push_back(i + 1);
        }
    }
    return starts;
}

size_t DocumentStore::utf16Length(const std::string& utf8, size_t start, size_t byteLen) {
    if (start >= utf8.size()) return 0;
    const size_t limit = (byteLen == std::string::npos || start + byteLen > utf8.size())
        ? utf8.size()
        : start + byteLen;
    size_t pos = start;
    size_t units = 0;
    while (pos < limit) {
        units += nextUtf16Units(utf8, pos);
    }
    return units;
}

size_t DocumentStore::offsetFromPosition(const Document& doc, uint32_t line, uint32_t utf16Char) {
    if (doc.lineStarts.empty()) {
        return 0;
    }
    if (line >= doc.lineStarts.size()) {
        return doc.text.size();
    }
    size_t pos = doc.lineStarts[line];
    const size_t end = lineContentEnd(doc, line);
    uint32_t units = 0;
    while (pos < end && units < utf16Char) {
        const size_t prev = pos;
        const uint32_t step = nextUtf16Units(doc.text, pos);
        if (units + step > utf16Char) {
            return prev;
        }
        units += step;
    }
    return pos;
}

Position DocumentStore::positionFromOffset(const Document& doc, size_t byteOffset) {
    Position result;
    if (doc.lineStarts.empty()) {
        return result;
    }
    const size_t clamped = std::min(byteOffset, doc.text.size());
    auto it = std::upper_bound(doc.lineStarts.begin(), doc.lineStarts.end(), clamped);
    const size_t lineIdx = (it == doc.lineStarts.begin())
        ? 0
        : static_cast<size_t>((it - doc.lineStarts.begin()) - 1);
    result.line = static_cast<uint32_t>(lineIdx);

    size_t pos = doc.lineStarts[lineIdx];
    const size_t end = std::min(clamped, lineContentEnd(doc, result.line));
    uint32_t units = 0;
    while (pos < end) {
        units += nextUtf16Units(doc.text, pos);
    }
    result.character = units;
    return result;
}

void DocumentStore::open(const std::string& uri, std::string text, int64_t version) {
    Document doc;
    doc.uri = uri;
    doc.text = std::move(text);
    doc.version = version;
    doc.lineStarts = computeLineStarts(doc.text);
    documents_[uri] = std::move(doc);
}

bool DocumentStore::updateFull(const std::string& uri, std::string text, int64_t version) {
    auto it = documents_.find(uri);
    if (it == documents_.end()) {
        open(uri, std::move(text), version);
        return false;
    }
    it->second.text = std::move(text);
    it->second.version = version;
    it->second.lineStarts = computeLineStarts(it->second.text);
    return true;
}

bool DocumentStore::applyIncrementalChange(
    const std::string& uri,
    uint32_t startLine,
    uint32_t startChar,
    uint32_t endLine,
    uint32_t endChar,
    const std::string& replacement,
    int64_t version
) {
    auto it = documents_.find(uri);
    if (it == documents_.end()) {
        return false;
    }
    Document& doc = it->second;
    const size_t startOffset = offsetFromPosition(doc, startLine, startChar);
    const size_t endOffset = std::max(startOffset, offsetFromPosition(doc, endLine, endChar));
    doc.text.replace(startOffset, endOffset - startOffset, replacement);
    doc.version = version;
    doc.lineStarts = computeLineStarts(doc.text);
    return true;
}

void DocumentStore::close(const std::string& uri) {
    documents_.erase(uri);
}

const Document* DocumentStore::get(const std::string& uri) const {
    auto it = documents_.find(uri);
    return it == documents_.end() ? nullptr : &it->second;
}

std::vector<std::string> DocumentStore::allUris() const {
    std::vector<std::string> uris;
    uris.reserve(documents_.size());
    for (const auto& kv : documents_) {
        uris.push_back(kv.first);
    }
    return uris;
}
