#pragma once

#include "fixtures.hpp"
#include <reht2/adapters/memory.hpp>
#include <reht2/ports/store.hpp>

#include <utility>

namespace fixture {

class Store final : public reht2::ports::IReadStore {
public:
    using Files = std::map<std::string, Bytes>;
    explicit Store(Files files) : files_(std::move(files)) {
        std::vector<std::string> paths;
        for (const auto& pair : files_) paths.push_back(pair.first);
        index_ = std::get<reht2::ports::ResourceIndex>(reht2::ports::ResourceIndex::build(paths));
    }

    const reht2::ports::ResourceIndex& index() const noexcept override { return index_; }

    std::unique_ptr<reht2::ports::IByteSource> open(std::string_view relative) const override {
        const auto* name = index_.find(relative);
        if (!name) return nullptr;
        const auto& b = files_.at(*name);
        return std::make_unique<reht2::adapters::MemorySource>(reht2::base::ByteView{b.data(), b.size()});
    }

private:
    Files files_;
    reht2::ports::ResourceIndex index_;
};

} // namespace fixture
