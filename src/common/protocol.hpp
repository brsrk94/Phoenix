// protocol.hpp — Message framing and simple JSON serialization for Phoenix
// Messages are length-prefixed: [4 bytes big-endian length][JSON payload]
// JSON is always a flat object with string values only.

#pragma once

#include <string>
#include <map>
#include <vector>
#include <cstdint>
#include <cstring>
#include <stdexcept>

namespace phoenix {

// ---------------------------------------------------------------------------
// Message — thin wrapper around a flat string→string map + JSON ser/deser
// ---------------------------------------------------------------------------
struct Message {
    std::map<std::string, std::string> fields;

    // Convenience accessors
    std::string& operator[](const std::string& key) { return fields[key]; }
    bool has(const std::string& key) const { return fields.count(key) > 0; }
    std::string get(const std::string& key) const {
        auto it = fields.find(key);
        return it != fields.end() ? it->second : "";
    }
    std::string type() const { return get("type"); }

    // ------ JSON serialization (flat string-only objects) ------------------

    std::string to_json() const {
        std::string out = "{";
        bool first = true;
        for (const auto& [k, v] : fields) {
            if (!first) out += ',';
            out += '"' + json_escape(k) + "\":\"" + json_escape(v) + '"';
            first = false;
        }
        out += '}';
        return out;
    }

    static Message from_json(const std::string& json) {
        Message msg;
        size_t pos = json.find('{');
        if (pos == std::string::npos)
            throw std::runtime_error("Invalid JSON: no opening brace");
        ++pos;

        while (pos < json.size()) {
            skip_ws(json, pos);
            if (pos >= json.size() || json[pos] == '}') break;
            if (json[pos] == ',') { ++pos; continue; }

            std::string key = read_string(json, pos);
            skip_ws(json, pos);
            expect(json, pos, ':'); ++pos;
            skip_ws(json, pos);
            std::string val = read_string(json, pos);
            msg.fields[key] = val;
        }
        return msg;
    }

    // ------ Wire format: 4-byte big-endian length + JSON -------------------

    std::vector<uint8_t> serialize() const {
        std::string json = to_json();
        uint32_t len = static_cast<uint32_t>(json.size());
        std::vector<uint8_t> buf(4 + len);
        buf[0] = (len >> 24) & 0xFF;
        buf[1] = (len >> 16) & 0xFF;
        buf[2] = (len >>  8) & 0xFF;
        buf[3] =  len        & 0xFF;
        std::memcpy(buf.data() + 4, json.data(), len);
        return buf;
    }

    static uint32_t decode_length(const uint8_t hdr[4]) {
        return (uint32_t(hdr[0]) << 24) | (uint32_t(hdr[1]) << 16) |
               (uint32_t(hdr[2]) <<  8) |  uint32_t(hdr[3]);
    }

private:
    static void skip_ws(const std::string& s, size_t& p) {
        while (p < s.size() && std::isspace(static_cast<unsigned char>(s[p]))) ++p;
    }

    static void expect(const std::string& s, size_t p, char c) {
        if (p >= s.size() || s[p] != c)
            throw std::runtime_error(std::string("Expected '") + c + "'");
    }

    static std::string read_string(const std::string& s, size_t& p) {
        expect(s, p, '"'); ++p;
        std::string out;
        while (p < s.size() && s[p] != '"') {
            if (s[p] == '\\' && p + 1 < s.size()) {
                ++p;
                switch (s[p]) {
                    case '"':  out += '"';  break;
                    case '\\': out += '\\'; break;
                    case 'n':  out += '\n'; break;
                    case 'r':  out += '\r'; break;
                    case 't':  out += '\t'; break;
                    default:   out += s[p]; break;
                }
            } else {
                out += s[p];
            }
            ++p;
        }
        if (p < s.size()) ++p; // skip closing quote
        return out;
    }

    static std::string json_escape(const std::string& s) {
        std::string out;
        out.reserve(s.size());
        for (char c : s) {
            switch (c) {
                case '"':  out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n";  break;
                case '\r': out += "\\r";  break;
                case '\t': out += "\\t";  break;
                default:   out += c;      break;
            }
        }
        return out;
    }
};

} // namespace phoenix
