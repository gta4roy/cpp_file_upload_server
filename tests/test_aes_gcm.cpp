#include "encryption/aes_gcm.hpp"
#include "model/api_error.hpp"
#include "test_framework.hpp"
#include "test_helpers.hpp"

#include <cstdint>
#include <string>
#include <vector>

using fileserver::AesGcmCipher;
using fileserver::ApiError;
using fileserver::ErrorCode;
using fileserver::test::kTestEncryptionKey;

TEST(AesGcmRoundTrip) {
    AesGcmCipher cipher(kTestEncryptionKey);
    const std::vector<std::uint8_t> plaintext{'s', 'e', 'c', 'r', 'e', 't'};
    const auto payload = cipher.encrypt(plaintext);
    REQUIRE(payload.size() == plaintext.size() + 12 + 16);
    REQUIRE(payload != plaintext);
    const auto decoded = cipher.decrypt(payload);
    REQUIRE(decoded == plaintext);
}

TEST(AesGcmRejectsTamperedCiphertext) {
    AesGcmCipher cipher(kTestEncryptionKey);
    auto payload = cipher.encrypt(std::vector<std::uint8_t>{'a', 'b', 'c'});
    payload.back() ^= 0xFF;
    try {
        cipher.decrypt(payload);
        REQUIRE(false);
    } catch (const ApiError& error) {
        REQUIRE(error.code() == ErrorCode::DecryptionFailed);
        REQUIRE(std::string(error.message()).find("key") == std::string::npos);
    }
}
