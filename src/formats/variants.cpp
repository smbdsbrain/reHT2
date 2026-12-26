#include <reht2/formats/variants.hpp>
#include <reht2/formats/detail/table.hpp>

#include <charconv>
#include <set>
#include <utility>

namespace reht2::formats {
namespace {
class Parser : private detail::Table {
    std::uint32_t integer(std::uint32_t limit) {
        const auto value=token();
        const auto end=value.data()+value.size();
        std::uint32_t n=0;
        const auto r=std::from_chars(value.data(),end,n);
        if (r.ec!=std::errc{} || r.ptr!=end || n>limit) fail("invalid_integer");
        return n;
    }
    void role(VariantRow& r) {
        const auto word=token();
        if (word!="dumb" && word!="trucker" && word!="mafia" && word!="police" && word!="none")
            fail("unknown_role");
        for (const auto& seen:r.roles) if (seen==word) fail("duplicate_role");
        r.roles.emplace_back(word);
    }
    VariantRow row() {
        VariantRow r;
        expect('(');
        r.offset=pos_-1;
        if (token()!="vehicle") fail("expected_vehicle");
        r.key=identifier();
        expect('"');
        const auto begin=pos_;
        while (pos_<text_.size() && text_[pos_]!='"' && pos_-begin<30) ++pos_;
        const auto node=text_.substr(begin,pos_-begin);
        if (node.empty() || node.size()>=30 || node.find_first_not_of(
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_")!=node.npos)
            fail("invalid_node");
        expect('"');
        r.node=node;
        r.color=integer(255);
        r.category=token();
        if (r.category!="car" && r.category!="lorry" && r.category!="tractor" &&
            r.category!="semitrailer") fail("unknown_category");
        if (peek()=='(') {
            expect('(');
            while (peek()!=')') role(r);
            expect(')');
            if (r.roles.empty()) fail("empty_roles");
        } else role(r);
        r.price=integer(1000000000);
        r.horsepower=integer(100000);
        if (!r.horsepower || (!r.price && r.category!="semitrailer")) fail("invalid_spec");
        expect('(');
        std::set<std::string> seen;
        while (peek()!=')') {
            if (r.category!="tractor" || r.trailers.size()>=256) fail("invalid_trailers");
            auto id=identifier();
            if (!seen.insert(id).second) fail("duplicate_trailer");
            r.trailers.push_back(std::move(id));
        }
        expect(')');
        if (peek()!=')') {
            if (r.category!="semitrailer" || integer(1)!=1) fail("invalid_suffix");
            r.tanker=true;
        }
        expect(')');
        return r;
    }
public:
    Parser(const std::string& path,std::string_view text) : Table(path,text,"evehicles") {}
    std::vector<VariantRow> read() {
        expect('(');
        std::vector<VariantRow> rows;
        std::set<std::string> keys;
        while (peek()!=')') {
            if (rows.size()>=4096) fail("too_many_rows");
            auto v=row();
            if (!keys.insert(v.key).second) fail("duplicate_key");
            rows.push_back(std::move(v));
        }
        expect(')');
        if (rows.empty() || text_.find_first_not_of(" \t\r\n",pos_)!=text_.npos) fail("invalid_table");
        return rows;
    }
};
} // namespace

base::Result<std::vector<VariantRow>> parse_variants(const std::string& path,base::ByteView bytes) {
    if (!bytes.data || !bytes.size || bytes.size>variants_limit)
        return base::Diagnostic{path,0,"evehicles","invalid_buffer"};
    try {
        return Parser(path,{reinterpret_cast<const char*>(bytes.data),bytes.size}).read();
    } catch (const base::Diagnostic& error) {
        return error;
    }
}
} // namespace reht2::formats
