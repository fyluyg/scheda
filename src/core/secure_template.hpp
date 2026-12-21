//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        secure_template.hpp
/// \brief       AES-256-GCM template encryption ("SCHEDA-SEC v1" container).
///
///              Two-layer design:
///              - a self-contained AES-256-GCM primitive (FIPS-197 /
///                SP 800-38D, encryption direction only — GCM needs no
///                inverse cipher) that keeps the minimal build free of any
///                external crypto dependency;
///              - a versioned container format on top:
///                `SCHEDA-SEC v1` magic + key_id (u32 BE) + nonce (12 B) +
///                GCM tag (16 B) + ciphertext. The header is authenticated
///                as AAD, so magic/key_id tampering is detected too.
///              The C ABI only *decrypts* (sc_report_load_file/string);
///              encryption lives in tools/tpl_encrypt, which links the same
///              code. Threat model per the rev4 prereq: encryption raises
///              the bar for copying templates, it is not absolute secrecy
///              (a host-side key can always be extracted by a determined
///              client).
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-14
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-14 | 0.1.0 | fylu | Initial version: AES-256-GCM + SCHEDA-SEC v1
///                              container (rev4 P1 模板加密/防篡改)
//********************************************************************
#ifndef SCHEDA_CORE_SECURE_TEMPLATE_HPP_
#define SCHEDA_CORE_SECURE_TEMPLATE_HPP_

#include <cstddef>
#include <cstdint>
#include <string>

namespace scheda {
namespace secure_template {

/// Container magic (13 bytes). Never valid XML, so a plain template can
/// never start with it and detection has no false positives.
constexpr char k_magic[] = "SCHEDA-SEC v1";
constexpr std::size_t k_magic_len = 13;
constexpr std::size_t k_key_len = 32;   ///< AES-256 key size
constexpr std::size_t k_nonce_len = 12; ///< GCM standard IV size (96 bit)
constexpr std::size_t k_tag_len = 16;   ///< GCM authentication tag

/// Header authenticated as GCM AAD: magic + key_id + nonce.
constexpr std::size_t k_header_len = k_magic_len + 4 + k_nonce_len;

/// True when `data` starts with the SCHEDA-SEC v1 magic.
bool is_encrypted(const std::string &data);

/// Extract the key_id from an encrypted payload's header (big-endian u32).
/// False when the payload is not an encrypted template.
bool header_key_id(const std::string &data, uint32_t &key_id);

/// Encrypt `plain` into the SCHEDA-SEC v1 container under `key` (32 bytes)
/// and `key_id`. False + `error` on failure (e.g. > 4 GiB input).
bool encrypt(const std::string &plain, uint32_t key_id,
             const uint8_t key[k_key_len], std::string &out,
             std::string &error);

/// Decrypt a SCHEDA-SEC v1 payload. False + `error` when the magic is
/// missing, key_id differs, or the GCM tag does not authenticate (wrong
/// key / tampered file — the plaintext is then never released).
bool decrypt(const std::string &payload, uint32_t key_id,
             const uint8_t key[k_key_len], std::string &out,
             std::string &error);

// ── Low-level AES-256-GCM (exposed for NIST-vector unit tests) ──────────

/// GCM authenticated encryption: ciphertext + 16-byte tag. `aad` and
/// `plain` may be null when their lengths are zero.
void aes_gcm_encrypt(const uint8_t key[k_key_len], const uint8_t nonce[12],
                     const uint8_t *aad, std::size_t aad_len,
                     const uint8_t *plain, std::size_t plain_len,
                     uint8_t *cipher, uint8_t tag[16]);

/// GCM authenticated decryption: false (and no plaintext released) when
/// the tag fails to authenticate.
bool aes_gcm_decrypt(const uint8_t key[k_key_len], const uint8_t nonce[12],
                     const uint8_t *aad, std::size_t aad_len,
                     const uint8_t *cipher, std::size_t cipher_len,
                     const uint8_t tag[16], uint8_t *plain);

} // namespace secure_template
} // namespace scheda

#endif // SCHEDA_CORE_SECURE_TEMPLATE_HPP_
