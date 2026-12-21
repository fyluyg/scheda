//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_secure_template.cpp
/// \brief       Unit tests for the AES-256-GCM primitive and the
///              SCHEDA-SEC v1 template container (rev4 P1 模板加密).
///
///              Vectors: NIST SP 800-38D Test Cases 13-15 (256-bit key,
///              empty AAD); the primitive was additionally cross-checked
///              against OpenSSL EVP on 200 random (key, nonce, AAD,
///              plaintext) combinations during development.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-14
//********************************************************************
#include "test_framework.hpp"

#include "core/secure_template.hpp"

#include <cstring>
#include <string>
#include <vector>

using namespace scheda::secure_template;

namespace {

/// Parse a hex string into bytes ("" → empty).
std::vector<uint8_t> hex(const char *s)
{
    std::vector<uint8_t> out;
    const size_t n = std::strlen(s);
    out.reserve(n / 2);
    for (size_t i = 0; i + 1 < n; i += 2)
    {
        unsigned v = 0;
        for (int j = 0; j < 2; ++j)
        {
            const char c = s[i + j];
            v <<= 4;
            if (c >= '0' && c <= '9')
                v |= (unsigned)(c - '0');
            else if (c >= 'a' && c <= 'f')
                v |= (unsigned)(c - 'a' + 10);
            else
                return out; // malformed input: give up
        }
        out.push_back((uint8_t)v);
    }
    return out;
}

std::string hex_of(const uint8_t *p, size_t n)
{
    static const char digits[] = "0123456789abcdef";
    std::string s;
    s.reserve(n * 2);
    for (size_t i = 0; i < n; ++i)
    {
        s.push_back(digits[p[i] >> 4]);
        s.push_back(digits[p[i] & 0xf]);
    }
    return s;
}

/// Derive a deterministic key from a seed byte.
void make_key(uint8_t key[k_key_len], uint8_t seed)
{
    for (size_t i = 0; i < k_key_len; ++i)
        key[i] = (uint8_t)(seed + i * 7);
}

int test_nist_vectors()
{
    struct Vec
    {
        const char *key;
        const char *iv;
        const char *pt;
        const char *ct;
        const char *tag;
    };
    const Vec vecs[] = {
        // Test Case 13: empty plaintext.
        {"0000000000000000000000000000000000000000000000000000000000000000",
         "000000000000000000000000", "", "",
         "530f8afbc74536b9a963b4f1c4cb738b"},
        // Test Case 14: single zero block.
        {"0000000000000000000000000000000000000000000000000000000000000000",
         "000000000000000000000000", "00000000000000000000000000000000",
         "cea7403d4d606b6e074ec5d3baf39d18",
         "d0d1c8a799996bf0265b98b5d48ab919"},
        // Test Case 15: four blocks, non-zero key and IV.
        {"feffe9928665731c6d6a8f9467308308feffe9928665731c6d6a8f9467308308",
         "cafebabefacedbaddecaf888",
         "d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a72"
         "1c3c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b391aafd255",
         "522dc1f099567d07f47f37a32a84427d643a8cdcbfe5c0c97598a2bd2555d1aa"
         "8cb08e48590dbb3da7b08b1056828838c5f61e6393ba7a0abcc9f662898015ad",
         "b094dac5d93471bdec1a502270e3cc6c"}};

    for (const Vec &v : vecs)
    {
        const auto key = hex(v.key);
        const auto iv = hex(v.iv);
        const auto pt = hex(v.pt);
        const auto want_ct = hex(v.ct);
        const auto want_tag = hex(v.tag);
        CHECK(key.size() == k_key_len);
        CHECK(iv.size() == k_nonce_len);

        std::vector<uint8_t> ct(pt.size()), tag(k_tag_len);
        aes_gcm_encrypt(key.data(), iv.data(), nullptr, 0, pt.data(),
                        pt.size(), ct.data(), tag.data());
        CHECK(hex_of(ct.data(), ct.size()) ==
              hex_of(want_ct.data(), want_ct.size()));
        CHECK(hex_of(tag.data(), k_tag_len) ==
              hex_of(want_tag.data(), k_tag_len));

        // Decryption direction with the produced tag.
        std::vector<uint8_t> back(pt.size());
        CHECK(aes_gcm_decrypt(key.data(), iv.data(), nullptr, 0, ct.data(),
                              ct.size(), tag.data(), back.data()));
        CHECK(hex_of(back.data(), back.size()) ==
              hex_of(pt.data(), pt.size()));
    }
    return suite_summary("test_nist_vectors");
}

int test_aad_authentication()
{
    uint8_t key[k_key_len];
    make_key(key, 0x42);
    std::vector<uint8_t> iv(12, 0x07);
    const std::string pt = "attack at dawn";
    const std::string aad = "header:v1:key_id:7";
    std::vector<uint8_t> ct(pt.size()), tag(16);
    aes_gcm_encrypt(key, iv.data(),
                    reinterpret_cast<const uint8_t *>(aad.data()), aad.size(),
                    reinterpret_cast<const uint8_t *>(pt.data()), pt.size(),
                    ct.data(), tag.data());

    std::vector<uint8_t> out(pt.size());
    // Right AAD decrypts.
    CHECK(aes_gcm_decrypt(key, iv.data(),
                          reinterpret_cast<const uint8_t *>(aad.data()),
                          aad.size(), ct.data(), ct.size(), tag.data(),
                          out.data()));
    CHECK(memcmp(out.data(), pt.data(), pt.size()) == 0);
    // Tampered AAD fails authentication.
    const std::string aad2 = "header:v1:key_id:8";
    CHECK(!aes_gcm_decrypt(
        key, iv.data(), reinterpret_cast<const uint8_t *>(aad2.data()),
        aad2.size(), ct.data(), ct.size(), tag.data(), out.data()));
    return suite_summary("test_aad_authentication");
}

int test_container_roundtrip()
{
    uint8_t key[k_key_len];
    make_key(key, 0x03);

    const std::string plain =
        "<?xml version=\"1.0\"?><template><field>$D{name}</field></template>";
    std::string payload, error;
    CHECK(encrypt(plain, 42, key, payload, error));

    CHECK(is_encrypted(payload));
    CHECK_EQ(payload.size(), k_header_len + k_tag_len + plain.size());
    // Magic intact at offset 0.
    CHECK(memcmp(payload.data(), k_magic, k_magic_len) == 0);

    uint32_t kid = 0;
    CHECK(header_key_id(payload, kid));
    CHECK_EQ(kid, 42);

    std::string out;
    CHECK(decrypt(payload, 42, key, out, error));
    CHECK_STR(out, plain);
    return suite_summary("test_container_roundtrip");
}

int test_nonce_uniqueness()
{
    uint8_t key[k_key_len] = {0};
    const std::string plain = "same plaintext";
    std::string p1, p2, error;
    CHECK(encrypt(plain, 1, key, p1, error));
    CHECK(encrypt(plain, 1, key, p2, error));
    // Same key/plaintext, different nonce → different payload.
    CHECK(p1 != p2);
    return suite_summary("test_nonce_uniqueness");
}

int test_tamper_detection()
{
    uint8_t key[k_key_len] = {0};
    const std::string plain = "tamper me";
    std::string payload, error;
    CHECK(encrypt(plain, 7, key, payload, error));

    // Flip one bit of the ciphertext (last byte).
    std::string tampered = payload;
    tampered.back() ^= 0x01;
    std::string out;
    CHECK(!decrypt(tampered, 7, key, out, error));
    CHECK(error.find("tag mismatch") != std::string::npos);
    CHECK(out.empty());

    // Flip one bit of the AAD-covered header (key_id byte).
    std::string tampered_hdr = payload;
    tampered_hdr[k_magic_len] ^= 0xff;
    CHECK(!decrypt(tampered_hdr, 7, key, out, error));
    return suite_summary("test_tamper_detection");
}

int test_wrong_key_and_key_id()
{
    uint8_t key[k_key_len];
    make_key(key, 0x00);
    uint8_t other[k_key_len];
    make_key(other, 0x7f);

    std::string payload, error;
    CHECK(encrypt("secret", 9, key, payload, error));

    // Wrong key: authentication fails.
    std::string out;
    CHECK(!decrypt(payload, 9, other, out, error));
    CHECK(error.find("tag mismatch") != std::string::npos);

    // Right key, wrong key_id.
    CHECK(!decrypt(payload, 10, key, out, error));
    CHECK(error.find("key_id mismatch") != std::string::npos);
    return suite_summary("test_wrong_key_and_key_id");
}

int test_plain_input_detection()
{
    uint32_t kid = 0;
    CHECK(!is_encrypted(""));
    CHECK(!is_encrypted("SCHEDA-SEC"));
    CHECK(!is_encrypted("<template/>"));
    CHECK(!header_key_id("<template/>", kid));
    // A plain XML template can never collide with the magic: the magic is
    // not valid XML. Anything that DOES start with the magic is treated as
    // encrypted; a truncated payload then fails cleanly at decrypt.
    CHECK(is_encrypted("SCHEDA-SEC v1 without payload"));

    uint8_t key[k_key_len] = {0};
    std::string out, error;
    CHECK(!decrypt("<template/>", 0, key, out, error));
    CHECK(error.find("not an encrypted template") != std::string::npos);
    // Truncated encrypted payload: detected, refused with a clear error.
    const std::string truncated = std::string(k_magic, k_magic_len) +
                                  std::string(4, '\0') +  // key_id = 0
                                  std::string(20, '\0');  // nonce + < 16 tag
    CHECK(is_encrypted(truncated));
    CHECK(!decrypt(truncated, 0, key, out, error));
    CHECK(error.find("too short") != std::string::npos);
    return suite_summary("test_plain_input_detection");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_nist_vectors();
    fails += test_aad_authentication();
    fails += test_container_roundtrip();
    fails += test_nonce_uniqueness();
    fails += test_tamper_detection();
    fails += test_wrong_key_and_key_id();
    fails += test_plain_input_detection();
    printf("test_secure_template: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
