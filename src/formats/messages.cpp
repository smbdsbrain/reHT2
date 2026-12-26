#include <reht2/formats/messages.hpp>
#include <reht2/formats/detail/table.hpp>

namespace reht2::formats {
namespace {
class Parser : private detail::Table {
    std::string message() {
        expect('"');
        std::string result;
        unsigned parameters=0;
        while (pos_<text_.size()) {
            auto c=text_[pos_++];
            if (c=='"' && !result.empty()) return result;
            if (static_cast<unsigned char>(c)<32 || c=='"' || result.size()>=512) fail("invalid_message");
            if (c=='\\') {
                if (pos_==text_.size()) fail("truncated");
                c=text_[pos_++];
                if (c=='n') c='\n';
                else if (c!='\\' && c!='"') fail("invalid_escape");
            } else if (c=='%') {
                if (pos_==text_.size()) fail("truncated");
                result.push_back('%');
                c=text_[pos_++];
                if (c!='%' && ((c!='s' && c!='g' && c!='d') || ++parameters>1)) fail("invalid_parameter");
            }
            if (static_cast<unsigned char>(c)>=128) {
                const auto lead=static_cast<unsigned char>(c);
                if (lead<0xc2 || lead>0xf4) fail("invalid_utf8");
                const unsigned extra=lead<0xe0 ? 1u : lead<0xf0 ? 2u : 3u;
                if (pos_+extra>text_.size()) fail("truncated");
                for (unsigned j=0;j<extra;++j) {
                    const auto next=static_cast<unsigned char>(text_[pos_+j]);
                    if ((next&0xc0)!=0x80 || (!j && ((lead==0xe0 && next<0xa0) || (lead==0xed && next>=0xa0) ||
                        (lead==0xf0 && next<0x90) || (lead==0xf4 && next>=0x90)))) fail("invalid_utf8");
                }
                result.append(text_,pos_-1,extra+1);
                pos_+=extra;
            } else result.push_back(c);
            if (result.size()>512) fail("invalid_message");
        }
        fail("truncated");
    }
public:
    Parser(const std::string& path,std::string_view text) : Table(path,text,"messages") {}
    Messages read() {
        Messages table;
        expect('(');
        while (peek()!=')') {
            if (table.size()>=512) fail("too_many_rows");
            expect('(');
            const auto key=identifier();
            expect('.');
            if (!table.emplace(key,message()).second) fail("duplicate_key");
            expect(')');
        }
        expect(')');
        if (table.empty() || text_.find_first_not_of(" \t\r\n",pos_)!=text_.npos) fail("invalid_table");
        return table;
    }
};
} // namespace

base::Result<Messages> parse_messages(const std::string& path,base::ByteView bytes) {
    if (!bytes.data || !bytes.size || bytes.size>messages_limit)
        return base::Diagnostic{path,0,"messages","invalid_buffer"};
    try {
        return Parser(path,{reinterpret_cast<const char*>(bytes.data),bytes.size}).read();
    } catch (const base::Diagnostic& error) { return error; }
}
} // namespace reht2::formats
