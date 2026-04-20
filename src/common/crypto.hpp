// crypto.hpp — libsodium wrapper for Phoenix E2E encryption
//
// Key exchange: crypto_box (X25519 + XSalsa20-Poly1305)
// Message encryption: crypto_secretbox (XSalsa20-Poly1305) with shared room key
// Encoding: libsodium's built-in base64 (URL-safe, no padding)

#pragma once

#include <string>
#include <vector>
#include <cstdint>
#include <stdexcept>

namespace phoenix::crypto {

// ------- Initialisation ----------------------------------------------------

void init();

// ------- Key types ---------------------------------------------------------

struct KeyPair {
    std::vector<uint8_t> pk; // crypto_box_PUBLICKEYBYTES
    std::vector<uint8_t> sk; // crypto_box_SECRETKEYBYTES
};

// ------- Key generation ----------------------------------------------------

KeyPair generate_keypair();
std::vector<uint8_t> generate_room_key();   // crypto_secretbox_KEYBYTES random bytes
std::string generate_room_code();           // 6-char alphanumeric code

// ------- Symmetric message encryption (crypto_secretbox) -------------------

// Returns base64-encoded (nonce || ciphertext)
std::string encrypt_message(const std::string& plaintext,
                            const std::vector<uint8_t>& key);

// Accepts base64-encoded (nonce || ciphertext), returns plaintext
std::string decrypt_message(const std::string& ciphertext_b64,
                            const std::vector<uint8_t>& key);

// ------- Asymmetric encryption for key exchange (crypto_box) ---------------

// Encrypt arbitrary data for a recipient. Returns base64(nonce || ciphertext).
std::string encrypt_for(const std::vector<uint8_t>& data,
                        const std::vector<uint8_t>& recipient_pk,
                        const std::vector<uint8_t>& sender_sk);

// Decrypt data from a sender. Returns raw bytes.
std::vector<uint8_t> decrypt_from(const std::string& ciphertext_b64,
                                  const std::vector<uint8_t>& sender_pk,
                                  const std::vector<uint8_t>& recipient_sk);

// ------- Base64 helpers (using libsodium) ----------------------------------

std::string to_base64(const uint8_t* data, size_t len);
std::string to_base64(const std::vector<uint8_t>& data);
std::vector<uint8_t> from_base64(const std::string& encoded);

} // namespace phoenix::crypto
