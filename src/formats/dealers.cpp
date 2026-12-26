#include <reht2/formats/dealers.hpp>
#include <reht2/formats/detail/table.hpp>

#include <set>
#include <utility>

namespace reht2::formats {
namespace {
class DealerTable : private detail::Table {
public:
    DealerTable(const std::string& path,std::string_view text) : Table(path,text,"vd") {}
    std::vector<DealerName> read() {
        std::vector<DealerName> rows;
        std::set<std::string> keys;
        expect('(');
        while (peek()!=')') {
            if (rows.size()>=4096) fail("too_many_rows");
            const auto offset=pos_;
            expect('(');
            auto key=identifier();
            if (!keys.insert(key).second) fail("duplicate_key");
            expect('.');
            expect('"');
            const auto begin=pos_;
            while (pos_<text_.size() && text_[pos_]!='"') {
                const auto c=static_cast<unsigned char>(text_[pos_]);
                if (pos_-begin>=128 || c<32 || c>126 || c=='\\') fail("invalid_label");
                ++pos_;
            }
            const auto label=text_.substr(begin,pos_-begin);
            if (label.find_first_not_of(' ')==label.npos) fail("empty_label");
            expect('"');
            expect(')');
            rows.push_back({std::move(key),std::string(label),offset});
        }
        expect(')');
        if (rows.empty() || text_.find_first_not_of(" \r\n\t",pos_)!=text_.npos) fail("invalid_table");
        return rows;
    }
};
} // namespace

base::Result<std::vector<DealerName>> parse_dealers(const std::string& path,base::ByteView bytes) {
    if (!bytes.data || !bytes.size || bytes.size>dealers_limit)
        return base::Diagnostic{path,0,"vd","invalid_buffer"};
    try {
        return DealerTable(path,{reinterpret_cast<const char*>(bytes.data),bytes.size}).read();
    } catch (const base::Diagnostic& error) {
        return error;
    }
}
} // namespace reht2::formats
