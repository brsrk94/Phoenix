// client.cpp — Phoenix CLI chat client
//
// Usage:
//   ./phoenix create [host] [port]     — create a new room
//   ./phoenix join <CODE> [host] [port] — join an existing room
//
// Features:
//   - Async networking with Boost.Asio
//   - E2E encryption: messages encrypted with shared room key (crypto_secretbox)
//   - Key exchange via crypto_box (X25519)
//   - Non-blocking stdin reading via posix::stream_descriptor

#include <boost/asio.hpp>
#include <boost/asio/posix/stream_descriptor.hpp>
#include <iostream>
#include <string>
#include <vector>
#include <functional>
#include <cstring>
#include <atomic>
#include <unistd.h>
#include "../common/protocol.hpp"
#include "../common/crypto.hpp"

namespace asio = boost::asio;
using tcp = asio::ip::tcp;

// ANSI colour codes for terminal output
namespace colours {
    const char* RESET   = "\033[0m";
    const char* BOLD    = "\033[1m";
    const char* DIM     = "\033[2m";
    const char* RED     = "\033[31m";
    const char* GREEN   = "\033[32m";
    const char* YELLOW  = "\033[33m";
    const char* CYAN    = "\033[36m";
    const char* MAGENTA = "\033[35m";
}

// ---------------------------------------------------------------------------
// PhoenixClient
// ---------------------------------------------------------------------------
class PhoenixClient {
public:
    PhoenixClient(asio::io_context& io,
                  const std::string& host, uint16_t port,
                  const std::string& mode,
                  const std::string& room_code = "")
        : io_(io)
        , socket_(io)
        , stdin_desc_(io, ::dup(STDIN_FILENO))
        , mode_(mode)
        , join_code_(room_code)
    {
        phoenix::crypto::init();
        keys_ = phoenix::crypto::generate_keypair();

        // Resolve and connect
        tcp::resolver resolver(io);
        auto endpoints = resolver.resolve(host, std::to_string(port));
        asio::async_connect(socket_, endpoints,
            [this](boost::system::error_code ec, const tcp::endpoint& ep) {
                if (ec) {
                    print_error("Connection failed: " + ec.message());
                    return;
                }
                print_system("Connected to server at " +
                             ep.address().to_string() + ":" +
                             std::to_string(ep.port()));
                on_connected();
            });
    }

private:
    // ------ Connection established -----------------------------------------
    void on_connected() {
        if (mode_ == "create") {
            phoenix::Message msg;
            msg["type"]   = "create";
            msg["pubkey"] = phoenix::crypto::to_base64(keys_.pk);
            send_message(msg);
            is_creator_ = true;
        } else {
            phoenix::Message msg;
            msg["type"]   = "join";
            msg["room"]   = join_code_;
            msg["pubkey"] = phoenix::crypto::to_base64(keys_.pk);
            send_message(msg);
        }
        start_reading();
    }

    // ------ Async read loop ------------------------------------------------
    void start_reading() {
        read_header();
    }

    void read_header() {
        asio::async_read(socket_, asio::buffer(hdr_buf_, 4),
            [this](boost::system::error_code ec, size_t) {
                if (ec) {
                    if (ec != asio::error::eof &&
                        ec != asio::error::operation_aborted)
                        print_error("Read error: " + ec.message());
                    else
                        print_system("Disconnected from server.");
                    return;
                }
                uint32_t len = phoenix::Message::decode_length(hdr_buf_);
                if (len == 0 || len > 1024 * 1024) {
                    print_error("Invalid message length");
                    return;
                }
                read_body(len);
            });
    }

    void read_body(uint32_t len) {
        body_buf_.resize(len);
        asio::async_read(socket_, asio::buffer(body_buf_),
            [this](boost::system::error_code ec, size_t) {
                if (ec) {
                    print_error("Read error: " + ec.message());
                    return;
                }
                try {
                    std::string json(body_buf_.begin(), body_buf_.end());
                    auto msg = phoenix::Message::from_json(json);
                    handle_server_message(msg);
                } catch (const std::exception& e) {
                    print_error(std::string("Parse error: ") + e.what());
                }
                read_header();
            });
    }

    // ------ Handle messages from server ------------------------------------
    void handle_server_message(const phoenix::Message& msg) {
        const auto t = msg.type();

        if (t == "created") {
            room_code_ = msg.get("room");
            room_key_  = phoenix::crypto::generate_room_key();
            print_banner("Room created! Share this code with others:");
            print_room_code(room_code_);
            print_system("Waiting for others to join...");

        } else if (t == "joined") {
            room_code_ = msg.get("room");
            print_system("Joined room: " + room_code_);
            print_system("Waiting for encryption key exchange...");

        } else if (t == "user_joined") {
            // A new user joined our room — we need to send them the room key
            std::string sid  = msg.get("session");
            std::string pk64 = msg.get("pubkey");

            print_system("User " + sid + " joined the room.");
            peer_pubkeys_[sid] = phoenix::crypto::from_base64(pk64);

            if (is_creator_ && !room_key_.empty()) {
                // Encrypt room key for the joiner and send it
                auto encrypted_key = phoenix::crypto::encrypt_for(
                    room_key_, peer_pubkeys_[sid], keys_.sk);

                phoenix::Message km;
                km["type"]    = "room_key";
                km["target"]  = sid;
                km["payload"] = encrypted_key;
                send_message(km);
                print_system("Sent encrypted room key to " + sid + ".");
            }

            if (!chat_started_) {
                chat_started_ = true;
                print_system("Chat is live! Type your messages below.");
                print_system("Press Ctrl+C to exit.\n");
                start_stdin_read();
            }

        } else if (t == "pubkey") {
            // Received existing member's public key (when we join)
            std::string sid  = msg.get("session");
            std::string pk64 = msg.get("key");
            peer_pubkeys_[sid] = phoenix::crypto::from_base64(pk64);

        } else if (t == "room_key") {
            // Received encrypted room key from the creator
            std::string from     = msg.get("from");
            std::string pk64     = msg.get("pubkey");
            std::string payload  = msg.get("payload");

            auto sender_pk = phoenix::crypto::from_base64(pk64);
            peer_pubkeys_[from] = sender_pk;

            room_key_ = phoenix::crypto::decrypt_from(payload, sender_pk, keys_.sk);
            print_system("Room key received — encryption established!");

            if (!chat_started_) {
                chat_started_ = true;
                print_system("Chat is live! Type your messages below.");
                print_system("Press Ctrl+C to exit.\n");
                start_stdin_read();
            }

        } else if (t == "message") {
            // Encrypted chat message from a peer
            std::string from    = msg.get("from");
            std::string payload = msg.get("payload");

            if (room_key_.empty()) {
                print_error("Received message but no room key yet!");
                return;
            }

            try {
                std::string plaintext =
                    phoenix::crypto::decrypt_message(payload, room_key_);
                print_chat(from, plaintext);
            } catch (const std::exception& e) {
                print_error("Failed to decrypt message: " +
                            std::string(e.what()));
            }

        } else if (t == "user_left") {
            std::string sid = msg.get("session");
            print_system("User " + sid + " left the room.");
            peer_pubkeys_.erase(sid);

        } else if (t == "error") {
            print_error("Server: " + msg.get("message"));
        }
    }

    // ------ Stdin reading --------------------------------------------------
    void start_stdin_read() {
        stdin_line_.clear();
        asio::async_read_until(stdin_desc_, stdin_buf_, '\n',
            [this](boost::system::error_code ec, size_t bytes) {
                if (ec) return;

                std::istream is(&stdin_buf_);
                std::string line;
                std::getline(is, line);

                // Remove trailing \r if present
                if (!line.empty() && line.back() == '\r')
                    line.pop_back();

                if (!line.empty()) {
                    send_chat(line);
                }
                start_stdin_read();
            });
    }

    void send_chat(const std::string& text) {
        if (room_key_.empty()) {
            print_error("Cannot send: no room key yet.");
            return;
        }

        auto encrypted = phoenix::crypto::encrypt_message(text, room_key_);

        phoenix::Message msg;
        msg["type"]    = "msg";
        msg["payload"] = encrypted;
        send_message(msg);

        // Echo locally
        std::cout << colours::BOLD << colours::GREEN << "  You: "
                  << colours::RESET << text << "\n" << std::flush;
    }

    // ------ Send to server -------------------------------------------------
    void send_message(const phoenix::Message& msg) {
        auto data = std::make_shared<std::vector<uint8_t>>(msg.serialize());
        asio::async_write(socket_, asio::buffer(*data),
            [data](boost::system::error_code ec, size_t) {
                if (ec) {
                    std::cerr << colours::RED << "[!] Send error: "
                              << ec.message() << colours::RESET << "\n";
                }
            });
    }

    // ------ Pretty terminal output -----------------------------------------
    void print_banner(const std::string& text) {
        std::cout << "\n" << colours::BOLD << colours::CYAN
                  << "  ╔══════════════════════════════════════╗\n"
                  << "  ║  " << text;
        // Pad to fill box
        int pad = 36 - static_cast<int>(text.size());
        for (int i = 0; i < pad; ++i) std::cout << ' ';
        std::cout << "  ║\n"
                  << "  ╚══════════════════════════════════════╝"
                  << colours::RESET << "\n";
    }

    void print_room_code(const std::string& code) {
        std::cout << "\n" << colours::BOLD << colours::YELLOW
                  << "    >>> " << code << " <<<\n\n"
                  << colours::RESET << std::flush;
    }

    void print_system(const std::string& text) {
        std::cout << colours::DIM << colours::CYAN << "  [*] "
                  << text << colours::RESET << "\n" << std::flush;
    }

    void print_error(const std::string& text) {
        std::cout << colours::BOLD << colours::RED << "  [!] "
                  << text << colours::RESET << "\n" << std::flush;
    }

    void print_chat(const std::string& from, const std::string& text) {
        // Move cursor up and clear line to avoid mixing with input
        std::cout << "\r" << colours::BOLD << colours::MAGENTA
                  << "  " << from << ": " << colours::RESET
                  << text << "\n" << std::flush;
    }

    // ------ Member variables -----------------------------------------------
    asio::io_context& io_;
    tcp::socket socket_;
    asio::posix::stream_descriptor stdin_desc_;

    std::string mode_;        // "create" or "join"
    std::string join_code_;
    std::string room_code_;
    bool is_creator_ = false;
    bool chat_started_ = false;

    phoenix::crypto::KeyPair keys_;
    std::vector<uint8_t> room_key_;
    std::unordered_map<std::string, std::vector<uint8_t>> peer_pubkeys_;

    uint8_t hdr_buf_[4]{};
    std::vector<uint8_t> body_buf_;

    std::string stdin_line_;
    asio::streambuf stdin_buf_;
};

// ---------------------------------------------------------------------------
// Main — parse CLI arguments and start client
// ---------------------------------------------------------------------------
static void print_usage() {
    std::cout << colours::BOLD << colours::CYAN
              << "\n"
                 "     _,=\"( _  )\"=,_\n"
                 "   _,'    \\_>\\_/    ',_\n"
                 "   .7,     {  }     ,\\.\n"
                 "    '/:,  .m  m.  ,:\\''\n"
                 "      ')\",(/  \\),\"('\n"
                 "         '{\"!!\"}'\n"
              << colours::RESET << "\n"
              << colours::DIM
              << "  Anonymous encrypted chat\n\n"
              << colours::RESET
              << "  Usage:\n"
              << "    phoenix create [host] [port]\n"
              << "    phoenix join <CODE> [host] [port]\n\n"
              << "  Defaults: host=127.0.0.1, port=9090\n\n";
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        print_usage();
        return 1;
    }

    std::string mode = argv[1];
    std::string host = "127.0.0.1";
    uint16_t port = 9090;
    std::string room_code;

    if (mode == "create") {
        if (argc > 2) host = argv[2];
        if (argc > 3) port = static_cast<uint16_t>(std::stoi(argv[3]));
    } else if (mode == "join") {
        if (argc < 3) {
            print_usage();
            std::cerr << "  Error: room code required for join\n\n";
            return 1;
        }
        room_code = argv[2];
        if (argc > 3) host = argv[3];
        if (argc > 4) port = static_cast<uint16_t>(std::stoi(argv[4]));
    } else {
        print_usage();
        std::cerr << "  Error: unknown command '" << mode << "'\n\n";
        return 1;
    }

    try {
        asio::io_context io;
        PhoenixClient client(io, host, port, mode, room_code);
        io.run();
    } catch (const std::exception& e) {
        std::cerr << colours::RED << "[fatal] " << e.what()
                  << colours::RESET << "\n";
        return 1;
    }
    return 0;
}
