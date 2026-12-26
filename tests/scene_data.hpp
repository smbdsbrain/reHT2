#pragma once
#include "store.hpp"
#include <reht2/formats/scene.hpp>

namespace fixture {
using namespace reht2;
namespace {
base::ByteView view(const Bytes& data) { return {data.data(), data.size()}; }

template<class T>
base::Diagnostic error(base::Result<T> result) {
    auto* e = std::get_if<base::Diagnostic>(&result);
    CHECK(e && !e->path.empty() && !e->field.empty() && !e->reason.empty());
    return *e;
}

void push(Bytes& b, std::uint32_t value) { append(b, word(value)); }
void label(Bytes& b, std::string_view text) {
    CHECK(text.size() <= 32);
    b.insert(b.end(), text.begin(), text.end());
    b.resize(b.size() + 32 - text.size());
}

void token(Bytes& b, std::string_view text) {
    b.insert(b.end(), text.begin(), text.end());
    b.push_back(0);
}

void node(Bytes& b, std::string_view name, std::uint32_t kind) {
    push(b,333);
    label(b,name);
    push(b,kind);
}

// One room, a vertex pool, one indexed quad. Optional instance via a separate space.
Bytes map_data(bool instance = false, std::uint32_t flags = 0) {
    Bytes b{'b','3','d',0};
    for (auto v : {0u,6u,9u,15u,0u,1u}) push(b,v);
    label(b,"tile");
    push(b,111);
    node(b,"room",19);
    push(b,1);
    if (instance) {
        node(b,"copy",18);
        append(b,Bytes(16));
        label(b,"world");
        label(b,"group");
        push(b,555);
        push(b,555);
        node(b,"world",24);
        for (auto v : {1,0,0, 0,1,0, 0,0,1, 5,7,9}) {
            push(b,0);
            put_float(b,b.size()-4,static_cast<float>(v));
        }
        push(b,0);
        push(b,0);
        push(b,555);
        node(b,"group",4);
        append(b,Bytes(80));
        push(b,1);
    }
    node(b,"pool",7);
    append(b,Bytes(48));
    push(b,4);
    for (int i = 0; i < 4; ++i) {
        append(b,Bytes(20));
        put_float(b,b.size()-20,static_cast<float>(i));
    }
    push(b,1);
    push(b,444);
    node(b,"face",8);
    append(b,Bytes(16));
    for (auto v : {1u,flags,0u,0u,0u,4u}) push(b,v);
    for (std::uint32_t i = 0; i < 4; ++i) {
        push(b,i);
        if (flags & 2) {
            push(b,0x3f800000);
            push(b,0x3f000000);
        }
    }
    for (auto v : {555u,555u,555u,222u}) push(b,v);
    const auto words = static_cast<std::uint32_t>(b.size()/4);
    put(b,4,words);
    put(b,20,words-15);
    return b;
}

Bytes texture() {
    Bytes b{12,0,2,0,0,0,0,0,0,0,0,0,2,0,2,0,16,0};
    append(b,block("LOFF",word(38)));
    append(b,{0x1f,0,0,0,0,0xf8,0xe0,7}); // bottom blue/black, top red/green
    Bytes mip;
    for (auto v : {1u,1u,1u,2u}) push(mip,v);
    append(mip,{0xff,0xff});
    append(b,block("LVMP",mip));
    Bytes masks;
    for (auto v : {0xf800u,0x7e0u,0x1fu,0u}) push(masks,v);
    append(b,block("PFRM",masks));
    append(b,block("ENDR",{}));
    return b;
}

Bytes archive(std::string_view material) {
    Bytes b;
    token(b,"TEXTUREFILES 1");
    token(b,"../not-a-path");
    const auto image = texture();
    push(b,static_cast<std::uint32_t>(image.size()));
    append(b,image);
    token(b,"COLORS 1");
    token(b,"0.500");
    token(b,"MATERIALS 1");
    token(b,material);
    return b;
}
} // namespace
} // namespace fixture
