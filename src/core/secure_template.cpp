//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        secure_template.cpp
/// \brief       AES-256-GCM + "SCHEDA-SEC v1" container implementation.
///
///              GCM construction per NIST SP 800-38D:
///              - H = E_K(0^128), GHASH in GF(2^128) with reduction
///                polynomial x^128 + x^7 + x^2 + x + 1 (bit-serial, fine
///                for kilobyte-sized templates);
///              - CTR mode with J0 = nonce(96) || 0^31 || 1 and a 32-bit
///                big-endian counter starting at 1;
///              - tag = GHASH(AAD || 0-pad || C || 0-pad || len(AAD) ||
///                len(C)) xor E_K(J0), both lengths as 64-bit bit counts.
///              The unit test (test_core) checks the NIST 256-bit vectors.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-14
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-14 | 0.1.0 | fylu | Initial version
//********************************************************************
#include "core/secure_template.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <random>

namespace scheda {
namespace secure_template {

namespace {

// ── AES-256 (FIPS-197, encryption direction only) ───────────────────────

/// Rijndael S-box.
const uint8_t k_sbox[256] = {
    0x63, 0x7c, 0x77, 0x7b, 0xf2, 0x6b, 0x6f, 0xc5, 0x30, 0x01, 0x67, 0x2b,
    0xfe, 0xd7, 0xab, 0x76, 0xca, 0x82, 0xc9, 0x7d, 0xfa, 0x59, 0x47, 0xf0,
    0xad, 0xd4, 0xa2, 0xaf, 0x9c, 0xa4, 0x72, 0xc0, 0xb7, 0xfd, 0x93, 0x26,
    0x36, 0x3f, 0xf7, 0xcc, 0x34, 0xa5, 0xe5, 0xf1, 0x71, 0xd8, 0x31, 0x15,
    0x04, 0xc7, 0x23, 0xc3, 0x18, 0x96, 0x05, 0x9a, 0x07, 0x12, 0x80, 0xe2,
    0xeb, 0x27, 0xb2, 0x75, 0x09, 0x83, 0x2c, 0x1a, 0x1b, 0x6e, 0x5a, 0xa0,
    0x52, 0x3b, 0xd6, 0xb3, 0x29, 0xe3, 0x2f, 0x84, 0x53, 0xd1, 0x00, 0xed,
    0x20, 0xfc, 0xb1, 0x5b, 0x6a, 0xcb, 0xbe, 0x39, 0x4a, 0x4c, 0x58, 0xcf,
    0xd0, 0xef, 0xaa, 0xfb, 0x43, 0x4d, 0x33, 0x85, 0x45, 0xf9, 0x02, 0x7f,
    0x50, 0x3c, 0x9f, 0xa8, 0x51, 0xa3, 0x40, 0x8f, 0x92, 0x9d, 0x38, 0xf5,
    0xbc, 0xb6, 0xda, 0x21, 0x10, 0xff, 0xf3, 0xd2, 0xcd, 0x0c, 0x13, 0xec,
    0x5f, 0x97, 0x44, 0x17, 0xc4, 0xa7, 0x7e, 0x3d, 0x64, 0x5d, 0x19, 0x73,
    0x60, 0x81, 0x4f, 0xdc, 0x22, 0x2a, 0x90, 0x88, 0x46, 0xee, 0xb8, 0x14,
    0xde, 0x5e, 0x0b, 0xdb, 0xe0, 0x32, 0x3a, 0x0a, 0x49, 0x06, 0x24, 0x5c,
    0xc2, 0xd3, 0xac, 0x62, 0x91, 0x95, 0xe4, 0x79, 0xe7, 0xc8, 0x37, 0x6d,
    0x8d, 0xd5, 0x4e, 0xa9, 0x6c, 0x56, 0xf4, 0xea, 0x65, 0x7a, 0xae, 0x08,
    0xba, 0x78, 0x25, 0x2e, 0x1c, 0xa6, 0xb4, 0xc6, 0xe8, 0xdd, 0x74, 0x1f,
    0x4b, 0xbd, 0x8b, 0x8a, 0x70, 0x3e, 0xb5, 0x66, 0x48, 0x03, 0xf6, 0x0e,
    0x61, 0x35, 0x57, 0xb9, 0x86, 0xc1, 0x1d, 0x9e, 0xe1, 0xf8, 0x98, 0x11,
    0x69, 0xd9, 0x8e, 0x94, 0x9b, 0x1e, 0x87, 0xe9, 0xce, 0x55, 0x28, 0xdf,
    0x8c, 0xa1, 0x89, 0x0d, 0xbf, 0xe6, 0x42, 0x68, 0x41, 0x99, 0x2d, 0x0f,
    0xb0, 0x54, 0xbb, 0x16};

/// xtime: multiply by x in GF(2^8) modulo x^8 + x^4 + x^3 + x + 1.
uint8_t xtime(uint8_t a)
{
    return (uint8_t)((a << 1) ^ ((a & 0x80) ? 0x1b : 0x00));
}

/// AES-256 key expansion: 32-byte key → 240-byte round-key buffer
/// (60 words, 14 rounds). Column-major word layout, as in FIPS-197.
void aes_key_expand_256(const uint8_t key[32], uint8_t rk[240])
{
    std::memcpy(rk, key, 32);
    uint8_t temp[4];
    uint8_t rcon = 0x01;
    for (int i = 8; i < 60; ++i)
    {
        std::memcpy(temp, rk + (i - 1) * 4, 4);
        if (i % 8 == 0)
        {
            // RotWord + SubWord + Rcon
            const uint8_t t = temp[0];
            temp[0] = (uint8_t)(k_sbox[temp[1]] ^ rcon);
            temp[1] = k_sbox[temp[2]];
            temp[2] = k_sbox[temp[3]];
            temp[3] = k_sbox[t];
            rcon = xtime(rcon);
        }
        else if (i % 8 == 4)
        {
            // SubWord only (AES-256's extra schedule step)
            for (int j = 0; j < 4; ++j)
                temp[j] = k_sbox[temp[j]];
        }
        for (int j = 0; j < 4; ++j)
            rk[i * 4 + j] = (uint8_t)(rk[(i - 8) * 4 + j] ^ temp[j]);
    }
}

/// Encrypt one 16-byte block in place (state is column-major).
void aes_enc_block(uint8_t s[16], const uint8_t rk[240])
{
    for (int i = 0; i < 16; ++i)
        s[i] ^= rk[i];
    for (int round = 1; round <= 13; ++round)
    {
        // SubBytes + ShiftRows into a scratch buffer (row r shifts left r).
        uint8_t t[16];
        t[0] = k_sbox[s[0]];
        t[4] = k_sbox[s[4]];
        t[8] = k_sbox[s[8]];
        t[12] = k_sbox[s[12]];
        t[1] = k_sbox[s[5]];
        t[5] = k_sbox[s[9]];
        t[9] = k_sbox[s[13]];
        t[13] = k_sbox[s[1]];
        t[2] = k_sbox[s[10]];
        t[6] = k_sbox[s[14]];
        t[10] = k_sbox[s[2]];
        t[14] = k_sbox[s[6]];
        t[3] = k_sbox[s[15]];
        t[7] = k_sbox[s[3]];
        t[11] = k_sbox[s[7]];
        t[15] = k_sbox[s[11]];
        // MixColumns + AddRoundKey, column by column.
        for (int c = 0; c < 4; ++c)
        {
            const uint8_t a0 = t[4 * c];
            const uint8_t a1 = t[4 * c + 1];
            const uint8_t a2 = t[4 * c + 2];
            const uint8_t a3 = t[4 * c + 3];
            const uint8_t x0 = xtime(a0);
            const uint8_t x1 = xtime(a1);
            const uint8_t x2 = xtime(a2);
            const uint8_t x3 = xtime(a3);
            s[4 * c] = (uint8_t)(x0 ^ (x1 ^ a1) ^ a2 ^ a3);
            s[4 * c + 1] = (uint8_t)(a0 ^ x1 ^ (x2 ^ a2) ^ a3);
            s[4 * c + 2] = (uint8_t)(a0 ^ a1 ^ x2 ^ (x3 ^ a3));
            s[4 * c + 3] = (uint8_t)((x0 ^ a0) ^ a1 ^ a2 ^ x3);
            for (int j = 0; j < 4; ++j)
                s[4 * c + j] ^= rk[round * 16 + 4 * c + j];
        }
    }
    // Final round (14): SubBytes + ShiftRows + AddRoundKey, no MixColumns.
    uint8_t t[16];
    t[0] = k_sbox[s[0]];
    t[4] = k_sbox[s[4]];
    t[8] = k_sbox[s[8]];
    t[12] = k_sbox[s[12]];
    t[1] = k_sbox[s[5]];
    t[5] = k_sbox[s[9]];
    t[9] = k_sbox[s[13]];
    t[13] = k_sbox[s[1]];
    t[2] = k_sbox[s[10]];
    t[6] = k_sbox[s[14]];
    t[10] = k_sbox[s[2]];
    t[14] = k_sbox[s[6]];
    t[3] = k_sbox[s[15]];
    t[7] = k_sbox[s[3]];
    t[11] = k_sbox[s[7]];
    t[15] = k_sbox[s[11]];
    for (int i = 0; i < 16; ++i)
        s[i] = (uint8_t)(t[i] ^ rk[14 * 16 + i]);
}

// ── GCM (SP 800-38D) ────────────────────────────────────────────────────

/// Bit-reverse a 16-byte block: out[i] = reverse(in[15 - i]).
void rev_block(uint8_t out[16], const uint8_t in[16])
{
    for (int i = 0; i < 16; ++i)
    {
        const uint8_t b = in[15 - i];
        uint8_t r = 0;
        for (int j = 0; j < 8; ++j)
            r = (uint8_t)((r << 1) | ((b >> j) & 1));
        out[i] = r;
    }
}

/// 128-bit multiply in GF(2^128) with reduction polynomial
/// x^128 + x^7 + x^2 + x + 1. LSB-first bit order: bit i of word 0 is the
/// coefficient of x^i. r = a * b.
void gf_mul128(uint8_t r[16], const uint8_t a[16], const uint8_t b[16])
{
    uint64_t x0 = 0, x1 = 0; // accumulator
    uint64_t y0 = 0, y1 = 0; // b (doubling)
    uint64_t a0 = 0, a1 = 0;
    // Little-endian load: int bit 8k+j = byte (15 - k) bit j.
    for (int k = 0; k < 8; ++k)
    {
        y0 |= uint64_t(b[15 - k]) << (8 * k);
        y1 |= uint64_t(b[7 - k]) << (8 * k);
        a0 |= uint64_t(a[15 - k]) << (8 * k);
        a1 |= uint64_t(a[7 - k]) << (8 * k);
    }
    for (int i = 0; i < 128; ++i)
    {
        const uint64_t bit =
            (i < 64) ? ((a0 >> i) & 1) : ((a1 >> (i - 64)) & 1);
        if (bit)
        {
            x0 ^= y0;
            x1 ^= y1;
        }
        // y = y * x: shift left; a carry out of bit 127 reduces to
        // x^7 + x^2 + x + 1 = 0x87 at bit 0.
        const uint64_t carry = y1 >> 63;
        y1 = (y1 << 1) | (y0 >> 63);
        y0 <<= 1;
        if (carry)
            y0 ^= 0x87;
    }
    for (int k = 0; k < 8; ++k)
    {
        r[15 - k] = (uint8_t)(x0 >> (8 * k));
        r[7 - k] = (uint8_t)(x1 >> (8 * k));
    }
}

/// x = x * y in GF(2^128) modulo x^128 + x^7 + x^2 + x + 1.
/// GCM's bit convention (verified against the NIST 256-bit vectors): the
/// block byte layout is bit-reversed relative to the natural polynomial
/// order, so the product is rev(rev(x) * rev(y)) — computed as
/// rev(gf_mul128(rev(x), rev(y))). `x` is the accumulator (result written
/// back), `y` stays intact.
void gf_mul(uint8_t x[16], const uint8_t y[16])
{
    uint8_t rx[16], ry[16], p[16];
    rev_block(rx, x);
    rev_block(ry, y);
    gf_mul128(p, rx, ry);
    rev_block(x, p);
}

/// Incremental GHASH: y = GHASH(data || ...) accumulating into y.
void ghash_update(uint8_t y[16], const uint8_t h[16], const uint8_t *data,
                  std::size_t len)
{
    while (len >= 16)
    {
        for (int j = 0; j < 16; ++j)
            y[j] ^= data[j];
        gf_mul(y, h);
        data += 16;
        len -= 16;
    }
    if (len != 0)
    {
        uint8_t last[16] = {0};
        std::memcpy(last, data, len);
        for (int j = 0; j < 16; ++j)
            y[j] ^= last[j];
        gf_mul(y, h);
    }
}

/// Increment the trailing 32-bit big-endian counter of a CTR block.
void inc32(uint8_t block[16])
{
    uint32_t v = (uint32_t(block[12]) << 24) | (uint32_t(block[13]) << 16) |
                 (uint32_t(block[14]) << 8) | uint32_t(block[15]);
    ++v;
    block[12] = (uint8_t)(v >> 24);
    block[13] = (uint8_t)(v >> 16);
    block[14] = (uint8_t)(v >> 8);
    block[15] = (uint8_t)v;
}

/// GCTR: AES-CTR keystream xor (SP 800-38D 6.5). No-op for empty input.
void gctr(const uint8_t rk[240], const uint8_t icb[16], const uint8_t *in,
          std::size_t len, uint8_t *out)
{
    uint8_t ctr[16];
    std::memcpy(ctr, icb, 16);
    for (std::size_t off = 0; off < len; off += 16)
    {
        uint8_t ek[16];
        std::memcpy(ek, ctr, 16);
        aes_enc_block(ek, rk);
        const std::size_t n = std::min<std::size_t>(16, len - off);
        for (std::size_t j = 0; j < n; ++j)
            out[off + j] = (uint8_t)(in[off + j] ^ ek[j]);
        inc32(ctr);
    }
}

/// GHASH over AAD || 0-pad || C || 0-pad || len(AAD) || len(C).
void ghash_full(const uint8_t h[16], const uint8_t *aad, std::size_t aad_len,
                const uint8_t *cipher, std::size_t cipher_len, uint8_t s[16])
{
    std::memset(s, 0, 16);
    ghash_update(s, h, aad, aad_len);
    ghash_update(s, h, cipher, cipher_len);
    uint8_t lenblk[16] = {0};
    const uint64_t aad_bits = uint64_t(aad_len) * 8;
    const uint64_t c_bits = uint64_t(cipher_len) * 8;
    for (int i = 0; i < 8; ++i)
    {
        lenblk[i] = (uint8_t)(aad_bits >> (56 - 8 * i));
        lenblk[8 + i] = (uint8_t)(c_bits >> (56 - 8 * i));
    }
    ghash_update(s, h, lenblk, 16);
}

/// Fill `out` with 12 bytes of nonce randomness: std::random_device
/// (urandom-backed on Linux) xor-ed with two clock snapshots so a
/// degenerate random_device still produces varying nonces.
void random_nonce(uint8_t out[k_nonce_len])
{
    uint64_t seed = 0;
    std::random_device rd;
    for (int i = 0; i < 4; ++i)
        seed = (seed << 16) ^ uint64_t(rd());
    seed ^= uint64_t(
        std::chrono::steady_clock::now().time_since_epoch().count());
    seed ^= uint64_t(
        std::chrono::system_clock::now().time_since_epoch().count());
    std::mt19937_64 rng(seed);
    for (std::size_t i = 0; i < k_nonce_len; ++i)
        out[i] = (uint8_t)rng();
}

} // namespace

// ── Container format ────────────────────────────────────────────────────

bool is_encrypted(const std::string &data)
{
    return data.size() >= k_header_len &&
           std::memcmp(data.data(), k_magic, k_magic_len) == 0;
}

bool header_key_id(const std::string &data, uint32_t &key_id)
{
    if (!is_encrypted(data))
        return false;
    const uint8_t *p = reinterpret_cast<const uint8_t *>(data.data());
    key_id = (uint32_t(p[k_magic_len]) << 24) |
             (uint32_t(p[k_magic_len + 1]) << 16) |
             (uint32_t(p[k_magic_len + 2]) << 8) |
             uint32_t(p[k_magic_len + 3]);
    return true;
}

bool encrypt(const std::string &plain, uint32_t key_id,
             const uint8_t key[k_key_len], std::string &out,
             std::string &error)
{
    if (plain.size() > (std::size_t(1) << 32))
    {
        error = "template too large to encrypt (> 4 GiB)";
        return false;
    }
    // magic || key_id || nonce || tag || ciphertext
    std::string payload;
    payload.reserve(k_header_len + k_tag_len + plain.size());
    payload.append(k_magic, k_magic_len);
    payload.push_back((char)(key_id >> 24));
    payload.push_back((char)(key_id >> 16));
    payload.push_back((char)(key_id >> 8));
    payload.push_back((char)key_id);
    payload.append(k_nonce_len, '\0');
    payload.append(k_tag_len, '\0');
    payload.append(plain);

    uint8_t *nonce =
        reinterpret_cast<uint8_t *>(&payload[k_magic_len + 4]);
    uint8_t *tag = reinterpret_cast<uint8_t *>(&payload[k_header_len]);
    uint8_t *cipher =
        reinterpret_cast<uint8_t *>(&payload[k_header_len + k_tag_len]);
    random_nonce(nonce);
    aes_gcm_encrypt(key, nonce,
                    reinterpret_cast<const uint8_t *>(payload.data()),
                    k_header_len,
                    reinterpret_cast<const uint8_t *>(plain.data()),
                    plain.size(), cipher, tag);
    out = std::move(payload);
    return true;
}

bool decrypt(const std::string &payload, uint32_t key_id,
             const uint8_t key[k_key_len], std::string &out,
             std::string &error)
{
    uint32_t want = 0;
    if (!header_key_id(payload, want))
    {
        error = "not an encrypted template (missing SCHEDA-SEC v1 header)";
        return false;
    }
    if (want != key_id)
    {
        error = "template key_id mismatch (file uses " +
                std::to_string(want) + ", key registered for " +
                std::to_string(key_id) + ")";
        return false;
    }
    if (payload.size() < k_header_len + k_tag_len)
    {
        error = "encrypted template payload too short";
        return false;
    }
    const uint8_t *p = reinterpret_cast<const uint8_t *>(payload.data());
    const uint8_t *nonce = p + k_magic_len + 4;
    const uint8_t *tag = p + k_header_len;
    const uint8_t *cipher = p + k_header_len + k_tag_len;
    const std::size_t cipher_len = payload.size() - k_header_len - k_tag_len;
    out.resize(cipher_len);
    if (!aes_gcm_decrypt(key, nonce, p, k_header_len, cipher, cipher_len, tag,
                         reinterpret_cast<uint8_t *>(&out[0])))
    {
        error = "template decryption failed: authentication tag mismatch "
                "(wrong key or tampered file)";
        out.clear();
        return false;
    }
    return true;
}

// ── Low-level AES-256-GCM ───────────────────────────────────────────────

void aes_gcm_encrypt(const uint8_t key[k_key_len], const uint8_t nonce[12],
                     const uint8_t *aad, std::size_t aad_len,
                     const uint8_t *plain, std::size_t plain_len,
                     uint8_t *cipher, uint8_t tag[16])
{
    uint8_t rk[240];
    aes_key_expand_256(key, rk);
    uint8_t h[16] = {0};
    aes_enc_block(h, rk); // H = E_K(0^128)
    uint8_t j0[16] = {0};
    std::memcpy(j0, nonce, 12);
    j0[15] = 1; // J0 = nonce || 0^31 || 1

    // SP 800-38D 6.1: ciphertext CTR starts at inc32(J0); the tag masks
    // GHASH with E_K(J0).
    uint8_t ctr_init[16];
    std::memcpy(ctr_init, j0, 16);
    inc32(ctr_init);
    gctr(rk, ctr_init, plain, plain_len, cipher);
    uint8_t s[16];
    ghash_full(h, aad, aad_len, cipher, plain_len, s);
    uint8_t ej0[16];
    std::memcpy(ej0, j0, 16);
    aes_enc_block(ej0, rk);
    for (int i = 0; i < 16; ++i)
        tag[i] = (uint8_t)(s[i] ^ ej0[i]);
}

bool aes_gcm_decrypt(const uint8_t key[k_key_len], const uint8_t nonce[12],
                     const uint8_t *aad, std::size_t aad_len,
                     const uint8_t *cipher, std::size_t cipher_len,
                     const uint8_t tag[16], uint8_t *plain)
{
    uint8_t rk[240];
    aes_key_expand_256(key, rk);
    uint8_t h[16] = {0};
    aes_enc_block(h, rk);
    uint8_t j0[16] = {0};
    std::memcpy(j0, nonce, 12);
    j0[15] = 1;

    // Authenticate before releasing any plaintext.
    uint8_t s[16];
    ghash_full(h, aad, aad_len, cipher, cipher_len, s);
    uint8_t ej0[16];
    std::memcpy(ej0, j0, 16);
    aes_enc_block(ej0, rk);
    uint8_t diff = 0; // constant-time compare: XOR-accumulate
    for (int i = 0; i < 16; ++i)
        diff |= (uint8_t)((s[i] ^ ej0[i]) ^ tag[i]);
    if (diff != 0)
        return false;

    uint8_t ctr_init[16];
    std::memcpy(ctr_init, j0, 16);
    inc32(ctr_init);
    gctr(rk, ctr_init, cipher, cipher_len, plain);
    return true;
}

} // namespace secure_template
} // namespace scheda
