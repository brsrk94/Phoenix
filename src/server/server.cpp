// server.cpp — Phoenix relay server
//
// Responsibilities:
//   - Accept TCP connections
//   - Manage rooms (create / join)
//   - Relay encrypted messages between room members
//   - Forward public keys and encrypted room keys (key exchange)
//   - The server NEVER sees plaintext messages
//
// Usage: ./phoenix_server [port]   (default port: 9090)

#include <boost/asio.hpp>
#include <iostream>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <deque>
#include <mutex>
#include <atomic>
#include <cstring>
#include "../common/protocol.hpp"
#include "../common/crypto.hpp"

namespace asio = boost::asio;
using tcp = asio::ip::tcp;

// ---------------------------------------------------------------------------
// Forward declarations
// ---------------------------------------------------------------------------
class Session;
class Server;

using SessionPtr = std::shared_ptr<Session>;

// ---------------------------------------------------------------------------
// Room — a named group of connected sessions
// ---------------------------------------------------------------------------
struct Room {
    std::string code;
    std::string creator_id;                      // session id of creator
    std::unordered_map<std::string, SessionPtr> members; // id → session
};

// ---------------------------------------------------------------------------
// Session — one TCP connection
// ---------------------------------------------------------------------------
class Session : public std::enable_shared_from_this<Session> {
public:
    Session(tcp::socket socket, Server& server, std::string id)
        : socket_(std::move(socket))
        , server_(server)
        , id_(std::move(id))
    {}

    const std::string& id() const { return id_; }
    const std::string& room_code() const { return room_code_; }
    const std::string& public_key_b64() const { return pubkey_b64_; }

    void set_room(const std::string& code) { room_code_ = code; }
    void set_pubkey(const std::string& pk) { pubkey_b64_ = pk; }

    void start() {
        read_header();
    }

    // Enqueue a message for sending (thread-safe via strand-like sequencing)
    void send(const phoenix::Message& msg) {
        auto data = std::make_shared<std::vector<uint8_t>>(msg.serialize());
        bool was_empty;
        {
            std::lock_guard<std::mutex> lock(write_mu_);
            was_empty = write_queue_.empty();
            write_queue_.push_back(data);
        }
        if (was_empty) do_write();
    }

    void disconnect();

private:
    void read_header() {
        auto self = shared_from_this();
        asio::async_read(socket_, asio::buffer(hdr_buf_, 4),
            [this, self](boost::system::error_code ec, size_t) {
                if (ec) { disconnect(); return; }
                uint32_t len = phoenix::Message::decode_length(hdr_buf_);
                if (len == 0 || len > 1024 * 1024) { disconnect(); return; }
                read_body(len);
            });
    }

    void read_body(uint32_t len) {
        body_buf_.resize(len);
        auto self = shared_from_this();
        asio::async_read(socket_, asio::buffer(body_buf_),
            [this, self](boost::system::error_code ec, size_t) {
                if (ec) { disconnect(); return; }
                try {
                    std::string json(body_buf_.begin(), body_buf_.end());
                    auto msg = phoenix::Message::from_json(json);
                    handle_message(msg);
                } catch (const std::exception& e) {
                    std::cerr << "[session " << id_ << "] parse error: "
                              << e.what() << "\n";
                }
                read_header();
            });
    }

    void handle_message(const phoenix::Message& msg);

    void do_write() {
        std::shared_ptr<std::vector<uint8_t>> data;
        {
            std::lock_guard<std::mutex> lock(write_mu_);
            if (write_queue_.empty()) return;
            data = write_queue_.front();
        }
        auto self = shared_from_this();
        asio::async_write(socket_, asio::buffer(*data),
            [this, self, data](boost::system::error_code ec, size_t) {
                if (ec) { disconnect(); return; }
                {
                    std::lock_guard<std::mutex> lock(write_mu_);
                    write_queue_.pop_front();
                }
                do_write();
            });
    }

    tcp::socket socket_;
    Server& server_;
    std::string id_;
    std::string room_code_;
    std::string pubkey_b64_;

    uint8_t hdr_buf_[4]{};
    std::vector<uint8_t> body_buf_;

    std::mutex write_mu_;
    std::deque<std::shared_ptr<std::vector<uint8_t>>> write_queue_;
};

// ---------------------------------------------------------------------------
// Server — accepts connections, manages rooms
// ---------------------------------------------------------------------------
class Server {
public:
    Server(asio::io_context& io, uint16_t port)
        : acceptor_(io, tcp::endpoint(tcp::v4(), port))
    {
        phoenix::crypto::init();
        std::cout << "\n"
                     "     _,=\"( _  )\"=,_\n"
                     "   _,'    \\_>\\_/    ',_\n"
                     "   .7,     {  }     ,\\.\n"
                     "    '/:,  .m  m.  ,:\\''\n"
                     "      ')\",(/  \\),\"('\n"
                     "         '{\"!!\"}'\n"
                     "\n"
                     "    P H O E N I X   S E R V E R\n\n";
        std::cout << "[server] Listening on port " << port << "\n";
        do_accept();
    }

    // Room management -------------------------------------------------------

    std::string create_room(SessionPtr creator) {
        std::lock_guard<std::mutex> lock(rooms_mu_);
        std::string code;
        do {
            code = phoenix::crypto::generate_room_code();
        } while (rooms_.count(code));

        Room room;
        room.code = code;
        room.creator_id = creator->id();
        room.members[creator->id()] = creator;
        rooms_[code] = std::move(room);
        creator->set_room(code);

        std::cout << "[server] Room " << code << " created by session "
                  << creator->id() << "\n";
        return code;
    }

    bool join_room(const std::string& code, SessionPtr joiner) {
        std::lock_guard<std::mutex> lock(rooms_mu_);
        auto it = rooms_.find(code);
        if (it == rooms_.end()) return false;

        auto& room = it->second;
        room.members[joiner->id()] = joiner;
        joiner->set_room(code);

        std::cout << "[server] Session " << joiner->id()
                  << " joined room " << code << "\n";
        return true;
    }

    void broadcast_to_room(const std::string& code,
                           const phoenix::Message& msg,
                           const std::string& exclude_id = "") {
        std::lock_guard<std::mutex> lock(rooms_mu_);
        auto it = rooms_.find(code);
        if (it == rooms_.end()) return;
        for (auto& [sid, session] : it->second.members) {
            if (sid != exclude_id)
                session->send(msg);
        }
    }

    void send_to_session_in_room(const std::string& code,
                                 const std::string& target_id,
                                 const phoenix::Message& msg) {
        std::lock_guard<std::mutex> lock(rooms_mu_);
        auto it = rooms_.find(code);
        if (it == rooms_.end()) return;
        auto sit = it->second.members.find(target_id);
        if (sit != it->second.members.end())
            sit->second->send(msg);
    }

    // Collect existing members' info for a newly joined session
    std::vector<std::pair<std::string, std::string>>
    get_members(const std::string& code, const std::string& exclude_id) {
        std::lock_guard<std::mutex> lock(rooms_mu_);
        std::vector<std::pair<std::string, std::string>> result;
        auto it = rooms_.find(code);
        if (it == rooms_.end()) return result;
        for (auto& [sid, session] : it->second.members) {
            if (sid != exclude_id)
                result.emplace_back(sid, session->public_key_b64());
        }
        return result;
    }

    std::string get_room_creator(const std::string& code) {
        std::lock_guard<std::mutex> lock(rooms_mu_);
        auto it = rooms_.find(code);
        return it != rooms_.end() ? it->second.creator_id : "";
    }

    void remove_from_room(const std::string& code, const std::string& sid) {
        std::lock_guard<std::mutex> lock(rooms_mu_);
        auto it = rooms_.find(code);
        if (it == rooms_.end()) return;
        it->second.members.erase(sid);
        if (it->second.members.empty()) {
            std::cout << "[server] Room " << code << " is empty, removing\n";
            rooms_.erase(it);
        }
    }

private:
    void do_accept() {
        acceptor_.async_accept(
            [this](boost::system::error_code ec, tcp::socket socket) {
                if (!ec) {
                    std::string sid = "S" + std::to_string(next_id_++);
                    std::cout << "[server] New connection: session " << sid
                              << " from " << socket.remote_endpoint() << "\n";
                    auto session = std::make_shared<Session>(
                        std::move(socket), *this, std::move(sid));
                    session->start();
                }
                do_accept();
            });
    }

    tcp::acceptor acceptor_;
    std::atomic<uint64_t> next_id_{1};

    std::mutex rooms_mu_;
    std::unordered_map<std::string, Room> rooms_;
};

// ---------------------------------------------------------------------------
// Session — message handling implementation (needs Server to be complete)
// ---------------------------------------------------------------------------
void Session::handle_message(const phoenix::Message& msg) {
    const auto t = msg.type();

    if (t == "create") {
        // Client wants to create a new room
        pubkey_b64_ = msg.get("pubkey");
        std::string code = server_.create_room(shared_from_this());

        phoenix::Message reply;
        reply["type"]  = "created";
        reply["room"]  = code;
        send(reply);

    } else if (t == "join") {
        // Client wants to join an existing room
        std::string code = msg.get("room");
        pubkey_b64_ = msg.get("pubkey");

        if (!server_.join_room(code, shared_from_this())) {
            phoenix::Message err;
            err["type"]    = "error";
            err["message"] = "Room not found: " + code;
            send(err);
            return;
        }

        // Confirm join to the joiner
        phoenix::Message reply;
        reply["type"] = "joined";
        reply["room"] = code;
        send(reply);

        // Send existing members' pubkeys to the joiner
        auto members = server_.get_members(code, id_);
        for (auto& [mid, mpk] : members) {
            phoenix::Message pk_msg;
            pk_msg["type"]    = "pubkey";
            pk_msg["session"] = mid;
            pk_msg["key"]     = mpk;
            send(pk_msg);
        }

        // Notify existing members about the new joiner
        phoenix::Message joined_msg;
        joined_msg["type"]    = "user_joined";
        joined_msg["session"] = id_;
        joined_msg["pubkey"]  = pubkey_b64_;
        server_.broadcast_to_room(code, joined_msg, id_);

    } else if (t == "room_key") {
        // Creator is sending the encrypted room key to a specific joiner
        std::string target = msg.get("target");
        phoenix::Message fwd;
        fwd["type"]    = "room_key";
        fwd["payload"] = msg.get("payload");
        fwd["from"]    = id_;
        fwd["pubkey"]  = pubkey_b64_;
        server_.send_to_session_in_room(room_code_, target, fwd);

    } else if (t == "msg") {
        // Encrypted message — broadcast to all other room members
        phoenix::Message fwd;
        fwd["type"]    = "message";
        fwd["room"]    = room_code_;
        fwd["payload"] = msg.get("payload");
        fwd["from"]    = id_;
        server_.broadcast_to_room(room_code_, fwd, id_);

    } else {
        std::cerr << "[session " << id_ << "] Unknown message type: "
                  << t << "\n";
    }
}

void Session::disconnect() {
    boost::system::error_code ec;
    socket_.shutdown(tcp::socket::shutdown_both, ec);
    socket_.close(ec);
    if (!room_code_.empty()) {
        // Notify others
        phoenix::Message leave;
        leave["type"]    = "user_left";
        leave["session"] = id_;
        server_.broadcast_to_room(room_code_, leave, id_);
        server_.remove_from_room(room_code_, id_);
        std::cout << "[server] Session " << id_ << " disconnected from room "
                  << room_code_ << "\n";
    }
}

// ---------------------------------------------------------------------------
// Main
// ---------------------------------------------------------------------------
int main(int argc, char* argv[]) {
    try {
        uint16_t port = 9090;
        if (argc > 1) port = static_cast<uint16_t>(std::stoi(argv[1]));

        asio::io_context io;
        Server server(io, port);
        io.run();
    } catch (const std::exception& e) {
        std::cerr << "[fatal] " << e.what() << "\n";
        return 1;
    }
    return 0;
}
