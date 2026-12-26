#pragma once

#include <reht2/base/result.hpp>
#include <string_view>

namespace reht2::formats::detail {

// Common bounded lexer for external parenthesised tables.
class Table {
protected:
    Table(const std::string& path, std::string_view text, const char* field)
        : path_(path), text_(text), field_(field) {}
    const std::string& path_;
    std::string_view text_;
    const char* field_;
    std::size_t pos_ = 0;

    [[noreturn]] void fail(const char* why) const {
        throw base::Diagnostic{path_, pos_, field_, why};
    }
    char peek() {
        while (pos_ < text_.size() && std::string_view(" \t\r\n").find(text_[pos_]) != text_.npos)
            ++pos_;
        if (pos_ == text_.size()) fail("truncated");
        return text_[pos_];
    }
    void expect(char c) {
        if (peek() != c) fail("unexpected_token");
        ++pos_;
    }
    std::string_view token() {
        peek();
        const auto start = pos_;
        while (pos_ < text_.size() && std::string_view(" \t\r\n()\"").find(text_[pos_]) == text_.npos)
            ++pos_;
        if (pos_ == start || pos_ - start > 64) fail("invalid_token");
        return text_.substr(start, pos_ - start);
    }
    std::string identifier() {
        const auto s = token();
        if (s.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != s.npos)
            fail("invalid_identifier");
        return std::string(s);
    }
};
} // namespace reht2::formats::detail
