// crypto.cpp — libsodium wrapper implementation

#include "crypto.hpp"
#include <sodium.h>
#include <random>
#include <algorithm>
#include <cstring>

namespace phoenix::crypto {

// ---------------------------------------------------------------------------
// Initialisation
// ---------------------------------------------------------------------------
void init() {
    if (sodium_init() < 0)
        throw std::runtime_error("libsodium initialisation failed");
}

// ---------------------------------------------------------------------------
// Key generation
// ---------------------------------------------------------------------------
KeyPair generate_keypair() {
    KeyPair kp;
    kp.pk.resize(crypto_box_PUBLICKEYBYTES);
    kp.sk.resize(crypto_box_SECRETKEYBYTES);
    crypto_box_keypair(kp.pk.data(), kp.sk.data());
    return kp;
}

std::vector<uint8_t> generate_room_key() {
    std::vector<uint8_t> key(crypto_secretbox_KEYBYTES);
    randombytes_buf(key.data(), key.size());
    return key;
}

std::string generate_room_code() {
    static const char charset[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    constexpr size_t code_len = 6;
    std::string code(code_len, ' ');
    uint8_t buf[code_len];
    randombytes_buf(buf, code_len);
    for (size_t i = 0; i < code_len; ++i)
        code[i] = charset[buf[i] % (sizeof(charset) - 1)];
    return code;
}

// ---------------------------------------------------------------------------
// Base64 helpers (sodium variant: URL-safe, no padding)
// ---------------------------------------------------------------------------
std::string to_base64(const uint8_t* data, size_t len) {
    const size_t b64_maxlen = sodium_base64_ENCODED_LEN(len, sodium_base64_VARIANT_URLSAFE_NO_PADDING);
    std::string out(b64_maxlen, '\0');
    sodium_bin2base64(&out[0], b64_maxlen, data, len,
                      sodium_base64_VARIANT_URLSAFE_NO_PADDING);
    // sodium null-terminates; trim
    out.resize(std::strlen(out.c_str()));
    return out;
}

std::string to_base64(const std::vector<uint8_t>& data) {
    return to_base64(data.data(), data.size());
}

std::vector<uint8_t> from_base64(const std::string& encoded) {
    std::vector<uint8_t> out(encoded.size()); // always enough
    size_t bin_len = 0;
    if (sodium_base642bin(out.data(), out.size(),
                          encoded.c_str(), encoded.size(),
                          nullptr, &bin_len, nullptr,
                          sodium_base64_VARIANT_URLSAFE_NO_PADDING) != 0)
        throw std::runtime_error("Base64 decode failed");
    out.resize(bin_len);
    return out;
}

// ---------------------------------------------------------------------------
// Symmetric encryption — crypto_secretbox (XSalsa20-Poly1305)
// Wire format: nonce (24 bytes) || ciphertext (msg + 16-byte MAC)
// ---------------------------------------------------------------------------
std::string encrypt_message(const std::string& plaintext,
                            const std::vector<uint8_t>& key) {
    if (key.size() != crypto_secretbox_KEYBYTES)
        throw std::runtime_error("Invalid key size for secretbox");

    const size_t pt_len = plaintext.size();
    const size_t ct_len = crypto_secretbox_MACBYTES + pt_len;

    // nonce || ciphertext
    std::vector<uint8_t> buf(crypto_secretbox_NONCEBYTES + ct_len);
    uint8_t* nonce = buf.data();
    uint8_t* ct    = buf.data() + crypto_secretbox_NONCEBYTES;

    randombytes_buf(nonce, crypto_secretbox_NONCEBYTES);
    crypto_secretbox_easy(ct,
                          reinterpret_cast<const uint8_t*>(plaintext.data()),
                          pt_len, nonce, key.data());

    return to_base64(buf);
}

std::string decrypt_message(const std::string& ciphertext_b64,
                            const std::vector<uint8_t>& key) {
    if (key.size() != crypto_secretbox_KEYBYTES)
        throw std::runtime_error("Invalid key size for secretbox");

    auto buf = from_base64(ciphertext_b64);

    if (buf.size() < crypto_secretbox_NONCEBYTES + crypto_secretbox_MACBYTES)
        throw std::runtime_error("Ciphertext too short");

    const uint8_t* nonce = buf.data();
    const uint8_t* ct    = buf.data() + crypto_secretbox_NONCEBYTES;
    const size_t ct_len  = buf.size() - crypto_secretbox_NONCEBYTES;

    std::vector<uint8_t> pt(ct_len - crypto_secretbox_MACBYTES);
    if (crypto_secretbox_open_easy(pt.data(), ct, ct_len, nonce, key.data()) != 0)
        throw std::runtime_error("Decryption failed (authentication error)");

    return std::string(pt.begin(), pt.end());
}

// ---------------------------------------------------------------------------
// Asymmetric encryption — crypto_box (X25519 + XSalsa20-Poly1305)
// Used to securely transmit the room key from creator → joiner.
// Wire format: nonce (24 bytes) || ciphertext (data + 16-byte MAC)
// ---------------------------------------------------------------------------
std::string encrypt_for(const std::vector<uint8_t>& data,
                        const std::vector<uint8_t>& recipient_pk,
                        const std::vector<uint8_t>& sender_sk) {
    const size_t ct_len = crypto_box_MACBYTES + data.size();
    std::vector<uint8_t> buf(crypto_box_NONCEBYTES + ct_len);
    uint8_t* nonce = buf.data();
    uint8_t* ct    = buf.data() + crypto_box_NONCEBYTES;

    randombytes_buf(nonce, crypto_box_NONCEBYTES);
    if (crypto_box_easy(ct, data.data(), data.size(),
                        nonce, recipient_pk.data(), sender_sk.data()) != 0)
        throw std::runtime_error("crypto_box_easy failed");

    return to_base64(buf);
}

std::vector<uint8_t> decrypt_from(const std::string& ciphertext_b64,
                                  const std::vector<uint8_t>& sender_pk,
                                  const std::vector<uint8_t>& recipient_sk) {
    auto buf = from_base64(ciphertext_b64);

    if (buf.size() < crypto_box_NONCEBYTES + crypto_box_MACBYTES)
        throw std::runtime_error("Ciphertext too short for crypto_box");

    const uint8_t* nonce = buf.data();
    const uint8_t* ct    = buf.data() + crypto_box_NONCEBYTES;
    const size_t ct_len  = buf.size() - crypto_box_NONCEBYTES;

    std::vector<uint8_t> pt(ct_len - crypto_box_MACBYTES);
    if (crypto_box_open_easy(pt.data(), ct, ct_len,
                             nonce, sender_pk.data(), recipient_sk.data()) != 0)
        throw std::runtime_error("crypto_box decryption failed");

    return pt;
}

} // namespace phoenix::crypto
