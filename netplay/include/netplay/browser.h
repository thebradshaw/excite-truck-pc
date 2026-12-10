// The open games list: asks a relay which listed rooms are open (Msg::List -> Msg::RoomList).
// Polled once a frame by the launcher; never blocks.
#pragma once

#include "netplay/connection.h"
#include "netplay/protocol.h"

#include <memory>
#include <string>
#include <vector>

namespace netplay {

class RoomBrowser {
public:
    enum class State { Idle, Asking, Done, Failed };

    // Starts a new request (dropping any running one).
    void Refresh(const std::string& url);
    // Pumps the connection. Call once a frame.
    void Update();

    State GetState() const { return state_; }
    const std::vector<RoomInfo>& Rooms() const { return rooms_; }   // the last good answer
    const std::string& Error() const { return error_; }             // Failed: why, for the player
    bool EverAnswered() const { return answered_; }

private:
    std::unique_ptr<Connection> conn_;
    State state_ = State::Idle;
    std::vector<RoomInfo> rooms_;
    std::string error_;
    bool answered_ = false;
};

} // namespace netplay
