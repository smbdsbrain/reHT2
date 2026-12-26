#include <reht2/adapters/datagram.hpp>
#include <stdexcept>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#elif defined(__unix__) || defined(__APPLE__)
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace reht2::adapters {
#if defined(_WIN32) || defined(__unix__) || defined(__APPLE__)
namespace {
#ifdef _WIN32
using Length=int;
using BufferSize=int;
using Handle=SOCKET;
constexpr Handle invalid=INVALID_SOCKET;
#else
using Length=socklen_t;
using BufferSize=std::size_t;
using Handle=int;
constexpr Handle invalid=-1;
#endif
sockaddr_in native(Address p) {
    if (p.port>65535) throw std::invalid_argument("invalid port");
    sockaddr_in a{};
    a.sin_family=AF_INET;
    a.sin_port=htons(static_cast<unsigned short>(p.port));
    a.sin_addr.s_addr=p.ipv4;
    return a;
}
}
struct Socket::Impl {
    Handle h=invalid;
    unsigned bound=0;
    Impl() {
#ifdef _WIN32
        WSADATA info{};
        if (WSAStartup(MAKEWORD(2,2),&info)) throw std::runtime_error("network init");
#endif
    }
    ~Impl() {
#ifdef _WIN32
        if (h!=invalid) closesocket(h);
        WSACleanup();
#else
        if (h!=invalid) close(h);
#endif
    }
};
Address Address::parse(const std::string& ip,unsigned port) {
    in_addr a{};
    if (inet_pton(AF_INET,ip.c_str(),&a)!=1 || port>65535) throw std::invalid_argument("expected IPv4 and port");
    return {a.s_addr,port};
}
Socket::Socket(Address local):port_(std::make_unique<Impl>()) {
    auto& h=port_->h;
    h=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    if (h==invalid) throw std::runtime_error("UDP unavailable");
    auto addr=native(local);
    if (bind(h,reinterpret_cast<const sockaddr*>(&addr),sizeof(addr))) throw std::runtime_error("UDP bind failed");
    Length len=sizeof(addr);
    if (getsockname(h,reinterpret_cast<sockaddr*>(&addr),&len)) throw std::runtime_error("UDP address");
    port_->bound=ntohs(addr.sin_port);
#ifdef _WIN32
    u_long flag=1;
    if (ioctlsocket(h,FIONBIO,&flag)) throw std::runtime_error("UDP mode");
#else
    if (fcntl(h,F_SETFL,O_NONBLOCK)<0) throw std::runtime_error("UDP mode");
#endif
}
bool Socket::send(Address to,base::ByteView b) const {
    if (!b.size || b.size>1400 || !b.data) return false;
    auto a=native(to);
    return sendto(port_->h,reinterpret_cast<const char*>(b.data),static_cast<BufferSize>(b.size),0,
                  reinterpret_cast<sockaddr*>(&a),sizeof(a))==static_cast<int>(b.size);
}
bool Socket::receive(Datagram& d) const {
    sockaddr_in a{};
    Length len=sizeof(a);
    const auto n=recvfrom(port_->h,reinterpret_cast<char*>(d.bytes.data()),static_cast<BufferSize>(d.bytes.size()),
                          0,reinterpret_cast<sockaddr*>(&a),&len);
    if (n<=0) return false;
    d.source={a.sin_addr.s_addr,ntohs(a.sin_port)};
    d.size=static_cast<std::size_t>(n);
    return true;
}
#else
struct Socket::Impl { unsigned bound=0; };
Address Address::parse(const std::string&,unsigned) { throw std::runtime_error("UDP unavailable"); }
Socket::Socket(Address) { throw std::runtime_error("UDP unavailable"); }
bool Socket::send(Address,base::ByteView) const { return false; }
bool Socket::receive(Datagram&) const { return false; }
#endif
Socket::~Socket()=default;
unsigned Socket::port() const { return port_->bound; }
} // namespace reht2::adapters
