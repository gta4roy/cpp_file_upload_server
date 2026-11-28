#include "encryption/aes_gcm.hpp"

#include "log.hpp"
#include "model/api_error.hpp"

#include <openssl/evp.h>
#include <openssl/rand.h>

#include <memory>
#include <stdexcept>

namespace fileserver {
namespace {

constexpr int kKeyBytes = 32;
constexpr int kNonceBytes = 12;
constexpr int kTagBytes = 16;

int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    return -1;
}

std::vector<std::uint8_t> decode_hex_key(const std::string& hex) {
    if (hex.empty()) {
        return {};
    }
    if (hex.size() != static_cast<std::size_t>(kKeyBytes * 2)) {
        throw std::runtime_error(
            "Encryption key must be 64 hex characters (32 bytes for AES-256-GCM)");
    }
    std::vector<std::uint8_t> key(kKeyBytes);
    for (int i = 0; i < kKeyBytes; ++i) {
        const int hi = hex_value(hex[static_cast<std::size_t>(i * 2)]);
        const int lo = hex_value(hex[static_cast<std::size_t>(i * 2 + 1)]);
        if (hi < 0 || lo < 0) {
            throw std::runtime_error("Encryption key must be a valid hex-encoded string");
        }
        key[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((hi << 4) | lo);
    }
    return key;
}

struct EvpCipherCtxDeleter {
    void operator()(EVP_CIPHER_CTX* ctx) const noexcept {
        EVP_CIPHER_CTX_free(ctx);
    }
};

using EvpCipherCtxPtr = std::unique_ptr<EVP_CIPHER_CTX, EvpCipherCtxDeleter>;

}  // namespace

AesGcmCipher::AesGcmCipher(std::string key_hex) : key_(decode_hex_key(key_hex)) {}

std::vector<std::uint8_t> AesGcmCipher::encrypt(const std::vector<std::uint8_t>& plaintext) const {
    if (key_.empty()) {
        throw ApiError(ErrorCode::BadRequest, "Encryption key is not configured on this server.");
    }

    std::vector<std::uint8_t> nonce(kNonceBytes);
    if (RAND_bytes(nonce.data(), kNonceBytes) != 1) {
        throw ApiError(ErrorCode::InternalError,
                       "An unexpected error occurred while processing the request.");
    }

    EvpCipherCtxPtr ctx(EVP_CIPHER_CTX_new());
    if (!ctx) {
        throw ApiError(ErrorCode::InternalError,
                       "An unexpected error occurred while processing the request.");
    }

    if (EVP_EncryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, nullptr, nullptr) != 1 ||
        EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, kNonceBytes, nullptr) != 1 ||
        EVP_EncryptInit_ex(ctx.get(), nullptr, nullptr, key_.data(), nonce.data()) != 1) {
        throw ApiError(ErrorCode::InternalError,
                       "An unexpected error occurred while processing the request.");
    }

    std::vector<std::uint8_t> ciphertext(plaintext.size());
    int out_len = 0;
    int total = 0;
    if (!plaintext.empty()) {
        if (EVP_EncryptUpdate(ctx.get(), ciphertext.data(), &out_len, plaintext.data(),
                              static_cast<int>(plaintext.size())) != 1) {
            throw ApiError(ErrorCode::InternalError,
                           "An unexpected error occurred while processing the request.");
        }
        total = out_len;
    }
    if (EVP_EncryptFinal_ex(ctx.get(), ciphertext.data() + total, &out_len) != 1) {
        throw ApiError(ErrorCode::InternalError,
                       "An unexpected error occurred while processing the request.");
    }
    total += out_len;
    ciphertext.resize(static_cast<std::size_t>(total));

    std::vector<std::uint8_t> tag(kTagBytes);
    if (EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_GET_TAG, kTagBytes, tag.data()) != 1) {
        throw ApiError(ErrorCode::InternalError,
                       "An unexpected error occurred while processing the request.");
    }

    std::vector<std::uint8_t> payload;
    payload.reserve(nonce.size() + ciphertext.size() + tag.size());
    payload.insert(payload.end(), nonce.begin(), nonce.end());
    payload.insert(payload.end(), ciphertext.begin(), ciphertext.end());
    payload.insert(payload.end(), tag.begin(), tag.end());
    return payload;
}

std::vector<std::uint8_t> AesGcmCipher::decrypt(const std::vector<std::uint8_t>& payload) const {
    if (key_.empty()) {
        throw ApiError(ErrorCode::InternalError,
                       "An unexpected error occurred while processing the request.");
    }
    if (payload.size() < static_cast<std::size_t>(kNonceBytes + kTagBytes)) {
        throw ApiError(ErrorCode::DecryptionFailed, "Unable to decrypt the requested file.");
    }

    const std::uint8_t* nonce = payload.data();
    const std::uint8_t* tag = payload.data() + payload.size() - kTagBytes;
    const std::uint8_t* ciphertext = payload.data() + kNonceBytes;
    const int ciphertext_len = static_cast<int>(payload.size() - kNonceBytes - kTagBytes);

    EvpCipherCtxPtr ctx(EVP_CIPHER_CTX_new());
    if (!ctx) {
        throw ApiError(ErrorCode::DecryptionFailed, "Unable to decrypt the requested file.");
    }

    if (EVP_DecryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, nullptr, nullptr) != 1 ||
        EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, kNonceBytes, nullptr) != 1 ||
        EVP_DecryptInit_ex(ctx.get(), nullptr, nullptr, key_.data(), nonce) != 1) {
        throw ApiError(ErrorCode::DecryptionFailed, "Unable to decrypt the requested file.");
    }

    std::vector<std::uint8_t> plaintext(static_cast<std::size_t>(ciphertext_len));
    int out_len = 0;
    int total = 0;
    if (ciphertext_len > 0) {
        if (EVP_DecryptUpdate(ctx.get(), plaintext.data(), &out_len, ciphertext, ciphertext_len) != 1) {
            throw ApiError(ErrorCode::DecryptionFailed, "Unable to decrypt the requested file.");
        }
        total = out_len;
    }
    if (EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_TAG, kTagBytes,
                            const_cast<std::uint8_t*>(tag)) != 1) {
        throw ApiError(ErrorCode::DecryptionFailed, "Unable to decrypt the requested file.");
    }
    if (EVP_DecryptFinal_ex(ctx.get(), plaintext.data() + total, &out_len) != 1) {
        log_warn("AES-GCM authentication failed during decrypt");
        throw ApiError(ErrorCode::DecryptionFailed, "Unable to decrypt the requested file.");
    }
    total += out_len;
    plaintext.resize(static_cast<std::size_t>(total));
    return plaintext;
}

}  // namespace fileserver
