#pragma once
#include <reht2/base/result.hpp>
#include <string_view>
#include <vector>

namespace reht2::formats {
// Non-owning fields. The input must outlive the rows.
struct Row {
    std::string source;
    std::size_t offset;
    std::vector<std::string_view> fields;
    [[noreturn]] void fail(const char* reason) const;
    void size(std::size_t n) const;
    int number(std::size_t i,int lo,int hi,int radix=10) const;
    std::string token(std::size_t i) const;
};
std::vector<Row> rows(const std::string& category,std::string_view data,std::size_t limit=1);

} // namespace reht2::formats
