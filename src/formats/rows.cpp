#include <reht2/formats/rows.hpp>
#include <charconv>
#include <utility>

namespace reht2::formats {
[[noreturn]] void Row::fail(const char* reason) const {
    throw base::Diagnostic{source,offset,"row",reason};
}
void Row::size(std::size_t n) const {
    if (fields.size()!=n) fail("field_count");
}
int Row::number(std::size_t i,int lo,int hi,int radix) const {
    const auto text=fields.at(i);
    int n=0;
    const auto r=std::from_chars(text.data(),text.data()+text.size(),n,radix);
    if (r.ec!=std::errc{} || r.ptr!=text.data()+text.size() || n<lo || n>hi) fail("invalid_number");
    return n;
}
std::string Row::token(std::size_t i) const {
    const auto s=fields.at(i);
    if (s.empty() || s.size()>48 ||
        s.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_-")!=s.npos)
        fail("invalid_name");
    return std::string(s);
}
std::vector<Row> rows(const std::string& category,std::string_view data,std::size_t limit) {
    std::vector<Row> result;
    const auto total=data.size();
    while (!data.empty()) {
        Row row{category,total-data.size(),{}};
        const auto n=data.find('\n');
        auto line=data.substr(0,n);
        data.remove_prefix(n==data.npos ? data.size() : n+1);
        if (!line.empty() && line.back()=='\r') line.remove_suffix(1);
        if (line.empty() || line.front()=='#') continue;
        if (result.size()>=limit || line.size()>4096 || line.find('\0')!=line.npos) row.fail("row_limit");
        for (;;) {
            const auto tab=line.find('\t');
            row.fields.push_back(line.substr(0,tab));
            if (tab==line.npos) break;
            line.remove_prefix(tab+1);
        }
        result.push_back(std::move(row));
    }
    if (result.empty()) throw base::Diagnostic{category,0,"rows","empty"};
    return result;
}
} // namespace reht2::formats
