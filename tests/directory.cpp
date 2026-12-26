#include "fixtures.hpp"

#include <reht2/adapters/directory.hpp>

#include <fstream>

using namespace reht2;

static void save(const char* path, const fixture::Bytes& bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    out.close();
    CHECK(out.good());
}

int main(int argc, char** argv) {
    // CheckInspect runs the process in a new private CTest working directory.
    CHECK(std::filesystem::create_directory("Data"));
    CHECK(std::filesystem::create_directory("Data/eNv"));
    auto tech = fixture::tech();
    if (argc == 2 && std::string_view(argv[1]) == "--powered") {
        fixture::put(tech, 57 + 2376, 0); // Clear the trailer marker for the driving test.
    }
    save("Data/VeHiClE.TeCh", tech);
    save("Data/eNv/ZX.Way", fixture::way());
    save("outside", fixture::way(false));

    auto opened = adapters::open_directory("Data");
    CHECK(std::holds_alternative<std::unique_ptr<ports::IReadStore>>(opened));
    const auto& store = std::get<std::unique_ptr<ports::IReadStore>>(opened);
    CHECK(store->index().names().size() == 2 && !store->open("../outside"));
    auto file = store->open("ENV\\zx.WAY");
    CHECK(file && file->size() == fixture::way().size());
    std::uint8_t dst[4]{};
    CHECK(file->read_at(8, dst, 4).count == 4 && !std::memcmp(dst, "MNAM", 4));
    CHECK(file->read_at(0, dst, 4).count == 4 && !std::memcmp(dst, "WTWR", 4));
    CHECK(file->read_at(file->size(), nullptr, 0).error == ports::IoError::none);
    CHECK(file->read_at(file->size() - 1, dst, 2).error == ports::IoError::invalid_range);
    CHECK(file->read_at(UINT64_MAX, dst, 1).error == ports::IoError::invalid_range);
    CHECK(file->read_at(0, nullptr, 1).error == ports::IoError::invalid_range);
}
