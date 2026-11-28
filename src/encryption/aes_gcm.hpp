#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace fileserver {

// AES-256-GCM with on-disk layout: nonce (12) || ciphertext || tag (16).
class AesGcmCipher {
public:
    // key_hex must be 64 hex characters (32 bytes). Empty means encryption is unavailable.
    explicit AesGcmCipher(std::string key_hex);

    bool has_key() const noexcept {
        return !key_.empty();
    }

    std::vector<std::uint8_t> encrypt(const std::vector<std::uint8_t>& plaintext) const;
    std::vector<std::uint8_t> decrypt(const std::vector<std::uint8_t>& payload) const;

private:
    std::vector<std::uint8_t> key_;
};

}  // namespace fileserver
