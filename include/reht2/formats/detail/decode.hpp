#pragma once

#include <reht2/base/reader.hpp>
#include <reht2/base/result.hpp>

namespace reht2::formats::detail {

// An invalid field aborts the private decode. Public parsers return a Diagnostic.
class Decoder {
public:
    explicit Decoder(const std::string& path) : path_(path) {}

protected:
    [[noreturn]] void fail(std::size_t offset, const char* field, const char* reason) const {
        throw base::Diagnostic{path_, offset, field, reason};
    }

    std::string name(base::Reader r, const char* field, bool fixed_width = false) const {
        std::string result;
        while (const auto c = r.u8()) {
            if (*c == 0 && !result.empty() && (fixed_width || !r.remaining())) return result;
            if (*c < 32 || *c > 126) fail(r.offset() - 1, field, "invalid_ascii");
            result.push_back(static_cast<char>(*c));
        }
        fail(r.offset(), field, "missing_terminator");
    }

    const std::string& path_;
};

} // namespace reht2::formats::detail
