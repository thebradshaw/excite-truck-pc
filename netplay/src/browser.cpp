#include "netplay/browser.h"

namespace netplay {

void RoomBrowser::Refresh(const std::string& url) {
    if (conn_) conn_->Close();
    conn_ = Connection::Open(url);
    state_ = State::Asking;
    error_.clear();
}

void RoomBrowser::Update() {
    if (!conn_) return;
    Event e;
    while (conn_ && conn_->Poll(e)) {
        switch (e.kind) {
            case Event::Connected:
                conn_->Send(EncodeList());
                break;
            case Event::Message: {
                Reader r(e.data);
                const Msg type = Msg(r.u8());
                if (type == Msg::RoomList) {
                    std::vector<RoomInfo> rooms;
                    if (DecodeRoomList(r, rooms)) {
                        rooms_ = std::move(rooms);
                        answered_ = true;
                        state_ = State::Done;
                    } else {
                        error_ = "The server sent a list this version doesn't understand.";
                        state_ = State::Failed;
                    }
                    conn_->Close();
                    conn_.reset();
                } else if (type == Msg::Error) {
                    const ErrorCode code = ErrorCode(r.u8());
                    const std::string text = r.str();
                    error_ = text.empty() ? ErrorText(code) : text;
                    state_ = State::Failed;
                    conn_->Close();
                    conn_.reset();
                }
                break;
            }
            case Event::Closed:
                if (state_ == State::Asking) {
                    // An older server closes without a list: it can't list rooms.
                    error_ = e.reason.empty() ? "The server didn't send the list (it may need updating)." : e.reason;
                    state_ = State::Failed;
                }
                conn_.reset();
                break;
        }
    }
}

} // namespace netplay
