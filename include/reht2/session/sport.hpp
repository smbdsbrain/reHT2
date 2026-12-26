#pragma once
#include <reht2/base/reader.hpp>
#include <reht2/sim/sport.hpp>
#include <reht2/session/drive.hpp>

namespace reht2::session {
enum class Request : unsigned { join,ready,drive,leave };
struct ClientUpdate {
    Request request=Request::join;
    unsigned nonce=0,sequence=0,round=1,id=0;
    std::uint64_t dataset=0;
    model::Contestant player{};
    model::SportInput input{};
    unsigned keys=0;
};
// Sample the same pedal ramps as the main driving window on the host's
// physics clock, regardless of render rate, transport jitter or key repeats.
class SportControls {
    KeyPedals pedals_{};
public:
    model::SportInput sample(model::SportInput,unsigned keys,double speed) noexcept;
};
struct ServerUpdate {
    sim::Admission result=sim::Admission::ok;
    unsigned nonce=0,sequence=0,id=0;
    std::uint64_t dataset=0;
    bool final=false;
    model::SportFrame frame{};
};
using Packet=std::vector<std::uint8_t>;
inline constexpr unsigned packet_limit=1400;
Packet encode(const ClientUpdate&);
Packet encode(const ServerUpdate&);
std::optional<ClientUpdate> command(base::ByteView);
std::optional<ServerUpdate> snapshot(base::ByteView);

// Each frame is self-contained. A late packet cannot rewind the local clock.
class Spectator {
    unsigned nonce_,sequence_=0,id_=0;
    std::uint64_t data_;
    model::SportFrame frame_{};
    bool final_=false;
public:
    Spectator(unsigned nonce,std::uint64_t dataset):nonce_(nonce),data_(dataset) {}
    bool accept(ServerUpdate);
    bool final() const noexcept { return final_; }
    unsigned id() const noexcept { return id_; }
    const model::SportFrame& frame() const noexcept { return frame_; }
};
} // namespace reht2::session
