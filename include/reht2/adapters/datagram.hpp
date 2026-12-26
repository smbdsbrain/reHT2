#pragma once
#include <reht2/base/reader.hpp>
#include <array>
#include <memory>
#include <string>

namespace reht2::adapters {
struct Address {
    std::uint32_t ipv4=0;
    unsigned port=0;
    bool operator==(const Address& b) const noexcept { return ipv4==b.ipv4 && port==b.port; }
    static Address parse(const std::string&,unsigned);
};
struct Datagram {
    std::array<std::uint8_t,1500> bytes{};
    std::size_t size=0;
    Address source{};
};
class Socket {
    struct Impl;
    std::unique_ptr<Impl> port_;
public:
    explicit Socket(Address local);
    ~Socket();
    unsigned port() const;
    bool send(Address,base::ByteView) const;
    bool receive(Datagram&) const;
};
} // namespace reht2::adapters
