#include <reht2/formats/goods.hpp>
#include <reht2/formats/detail/table.hpp>

#include <charconv>
#include <set>
#include <string_view>
#include <utility>

namespace reht2::formats {
namespace {
class Parser : private detail::Table {
    double number(double max, bool positive = false) {
        auto s = token();
        // One export writes a decimal point before the exponent as '#'.
        std::string normalized;
        const auto hash = s.find('#');
        if (hash != s.npos) {
            if (!hash || s.substr(hash,3) != "#e+" || s.substr(0,hash).find_first_not_of("0123456789") != s.npos)
                fail("invalid_number");
            normalized = s;
            normalized.erase(hash,1);
            s = normalized;
        }
        double x = 0;
        const auto end = s.data() + s.size();
        const auto r = std::from_chars(s.data(), end, x);
        if (r.ec != std::errc{} || r.ptr != end || !(x >= 0 && x <= max) || (positive && !x))
            fail("invalid_number");
        return x;
    }
    void label() {
        expect('"');
        const auto start = pos_;
        while (pos_ < text_.size() && pos_ - start <= 512) {
            const char c = text_[pos_++];
            if (c == '"') return;
            if (static_cast<unsigned char>(c) < 32) fail("invalid_label");
            if (c == '\\') {
                if (pos_ == text_.size() || (text_[pos_] != '\\' && text_[pos_] != '"'))
                    fail("invalid_escape");
                ++pos_;
            }
        }
        fail("invalid_label");
    }
    GoodsRow row() {
        GoodsRow r;
        expect('(');
        r.key = identifier();
        identifier(); // package
        r.mass = number(100000,true);
        r.volume = number(10000,true);
        expect('(');
        number(1e9); // separate base cost
        r.value = number(1e9,true);
        r.pricing = number(1);
        expect('(');
        while (peek() != ')') {
            const auto word = token();
            auto flag = word == "trucks" ? &r.trucks : word == "cars" ? &r.cars :
                        word == "illegal" ? &r.illegal : word == "fuel" ? &r.fuel :
                        word == "formafia" ? &r.mafia : nullptr;
            if (!flag || *flag) fail("invalid_flag");
            *flag = true;
        }
        expect(')');
        if (r.cars == r.trucks) fail("invalid_carrier");
        if (r.illegal) r.illicit_factor=number(100,true);
        expect(')');
        r.resistance = number(1);
        number(65535); // icon, not the cargo ID
        label();
        expect(')');
        return r;
    }
public:
    Parser(const std::string& path, std::string_view text) : Table(path,text,"merchandise") {}
    std::vector<GoodsRow> read() {
        std::vector<GoodsRow> rows;
        std::set<std::string> keys;
        expect('(');
        while (peek() != ')') {
            if (rows.size() == 1024) fail("too_many_rows");
            auto item = row();
            if (!keys.insert(item.key).second) fail("duplicate_key");
            rows.push_back(std::move(item));
        }
        expect(')');
        if (rows.empty() || text_.find_first_not_of(" \t\r\n", pos_) != text_.npos)
            fail("invalid_table");
        return rows;
    }
};
} // namespace

base::Result<std::vector<GoodsRow>> parse_goods(const std::string& path, base::ByteView bytes) {
    if (!bytes.data || !bytes.size || bytes.size > goods_limit)
        return base::Diagnostic{path,0,"merchandise","invalid_buffer"};
    try {
        return Parser(path,{reinterpret_cast<const char*>(bytes.data),bytes.size}).read();
    } catch (const base::Diagnostic& error) {
        return error;
    }
}
} // namespace reht2::formats
