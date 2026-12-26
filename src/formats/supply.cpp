#include <reht2/formats/supply.hpp>
#include <reht2/formats/detail/cursor.hpp>

namespace reht2::formats {
base::Result<SupplyTable> supply_table(const std::string& path,base::ByteView bytes) {
    try {
        detail::Cursor c(path,base::Reader(bytes));
        if (bytes.size>supply_limit) c.error("stock","size_limit");
        c.magic("RHTO");
        c.expect(1,"version");
        SupplyTable out{};
        out.count=c.count("products",1024);
        if (!out.count) c.error("products","empty");
        const auto key=c.r.u64_le();
        if (!key) c.error("catalogue","truncated");
        out.catalogue=*key;
        for (auto& town:out.stock) {
            const auto n=c.count("stock",out.count);
            std::vector<bool> used(out.count);
            for (std::uint32_t j=0;j<n;++j) {
                auto i=c.count("product",out.count-1);
                if (used[i]) c.error("product","duplicate");
                used[i]=true;
                town.push_back(i);
            }
        }
        c.finish("stock");
        return out;
    } catch (const base::Diagnostic& d) { return d; }
}
} // namespace reht2::formats
