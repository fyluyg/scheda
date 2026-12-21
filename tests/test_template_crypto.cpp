//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_template_crypto.cpp
/// \brief       C ABI round-trip tests for encrypted templates: the
///              SCHEDA-SEC v1 payload produced by the crypto core (as
///              tools/tpl_encrypt does) must load transparently through
///              sc_report_load_file / sc_report_load_string once a key
///              is registered, and be rejected cleanly when the key is
///              missing, wrong or the payload was tampered with.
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
/// 2026-12-18 | 0.1.1 | fylu | Temp path folded into common/plat/plat_util.hpp
//********************************************************************
#include "test_framework.hpp"

#include "core/secure_template.hpp"
#include "plat/plat_util.hpp"
#include "scheda.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>

using namespace scheda::secure_template;

namespace {

/// Deterministic test key: seed + i*7.
void make_key(uint8_t key[k_key_len], uint8_t seed)
{
    for (size_t i = 0; i < k_key_len; ++i)
        key[i] = (uint8_t)(seed + i * 7);
}

const char *k_template =
    "<Report name=\"CryptTest\"><Page width=\"595\" height=\"842\">"
    "<Data geometry=\"0,0,515,24\" datasource=\"customers\">"
    "<Text geometry=\"0,0,300,24\" content=\"$D{name}\"/>"
    "</Data></Page></Report>";

const char *k_json =
    "[{\"name\":\"Alice\",\"qty\":2}]";

/// Load + render + check page count: proves the decrypted text reached
/// the XML parser and the model is fully usable.
bool load_and_render(sc_report_t r, const std::string &payload)
{
    if (sc_report_load_string(r, payload.data(), payload.size()) != SC_OK)
        return false;
    if (sc_report_add_datasource_json(r, "customers", k_json, 0) != SC_OK)
        return false;
    return sc_report_render(r) == SC_OK && sc_report_page_count(r) >= 1;
}

int test_load_string_roundtrip()
{
    uint8_t key[k_key_len];
    make_key(key, 0x11);

    std::string payload, error;
    CHECK(encrypt(k_template, 42, key, payload, error));

    sc_report_t r = sc_report_open();
    CHECK(r != nullptr);
    CHECK_EQ(sc_report_set_template_key(r, 42, key, k_key_len), SC_OK);
    CHECK(load_and_render(r, payload));
    sc_report_close(r);
    return suite_summary("test_load_string_roundtrip");
}

int test_load_file_roundtrip()
{
    uint8_t key[k_key_len];
    make_key(key, 0x22);

    std::string payload, error;
    CHECK(encrypt(k_template, 7, key, payload, error));

    const std::string path = scheda::plat::join(
        scheda::plat::temp_dir(), "scheda_tpl_crypto_test.bin");
    {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        CHECK(out.good());
        out.write(payload.data(),
                  static_cast<std::streamsize>(payload.size()));
        out.close();
    }

    sc_report_t r = sc_report_open();
    CHECK(r != nullptr);
    CHECK_EQ(sc_report_set_template_key(r, 7, key, k_key_len), SC_OK);
    CHECK_EQ(sc_report_load_file(r, path.c_str()), SC_OK);
    CHECK_EQ(sc_report_add_datasource_json(r, "customers", k_json, 0), SC_OK);
    CHECK_EQ(sc_report_render(r), SC_OK);
    CHECK(sc_report_page_count(r) >= 1);
    sc_report_close(r);
    std::remove(path.c_str());
    return suite_summary("test_load_file_roundtrip");
}

int test_missing_key_rejected()
{
    uint8_t key[k_key_len];
    make_key(key, 0x33);

    std::string payload, error;
    CHECK(encrypt(k_template, 42, key, payload, error));

    sc_report_t r = sc_report_open();
    CHECK(r != nullptr);
    // No key registered: load must fail with a parse error and a hint.
    CHECK_EQ(sc_report_load_string(r, payload.data(), payload.size()),
             SC_ERR_PARSE);
    const std::string msg = sc_report_last_error(r);
    CHECK(msg.find("key_id 42") != std::string::npos);
    CHECK(msg.find("sc_report_set_template_key") != std::string::npos);

    // Registering the key afterwards fixes the load.
    CHECK_EQ(sc_report_set_template_key(r, 42, key, k_key_len), SC_OK);
    CHECK(load_and_render(r, payload));
    sc_report_close(r);
    return suite_summary("test_missing_key_rejected");
}

int test_tamper_rejected()
{
    uint8_t key[k_key_len];
    make_key(key, 0x44);

    std::string payload, error;
    CHECK(encrypt(k_template, 5, key, payload, error));

    // Flip one ciphertext bit: GCM authentication must refuse it.
    std::string tampered = payload;
    tampered.back() ^= 0x01;

    sc_report_t r = sc_report_open();
    CHECK(r != nullptr);
    CHECK_EQ(sc_report_set_template_key(r, 5, key, k_key_len), SC_OK);
    CHECK_EQ(sc_report_load_string(r, tampered.data(), tampered.size()),
             SC_ERR_PARSE);
    const std::string msg = sc_report_last_error(r);
    CHECK(msg.find("tag mismatch") != std::string::npos);

    // A header bit flip (AAD-covered key_id) is also rejected.
    std::string tampered_hdr = payload;
    tampered_hdr[k_magic_len] ^= 0xff;
    CHECK_EQ(sc_report_load_string(r, tampered_hdr.data(),
                                   tampered_hdr.size()),
             SC_ERR_PARSE);
    sc_report_close(r);
    return suite_summary("test_tamper_rejected");
}

int test_key_rotation()
{
    uint8_t key_v1[k_key_len];
    make_key(key_v1, 0x01);
    uint8_t key_v2[k_key_len];
    make_key(key_v2, 0x02);

    std::string payload_v1, payload_v2, error;
    CHECK(encrypt(k_template, 1, key_v1, payload_v1, error));
    CHECK(encrypt(k_template, 2, key_v2, payload_v2, error));

    sc_report_t r = sc_report_open();
    CHECK(r != nullptr);
    // Both keys registered: each template loads with its own key_id.
    CHECK_EQ(sc_report_set_template_key(r, 1, key_v1, k_key_len), SC_OK);
    CHECK_EQ(sc_report_set_template_key(r, 2, key_v2, k_key_len), SC_OK);
    CHECK(load_and_render(r, payload_v1));
    CHECK(load_and_render(r, payload_v2));

    // Overwriting key_id 1's key (rotation): the old payload must now
    // fail authentication, the new one succeeds.
    uint8_t key_v3[k_key_len];
    make_key(key_v3, 0x03);
    CHECK_EQ(sc_report_set_template_key(r, 1, key_v3, k_key_len), SC_OK);
    CHECK_EQ(sc_report_load_string(r, payload_v1.data(), payload_v1.size()),
             SC_ERR_PARSE);
    std::string payload_v3, error3;
    CHECK(encrypt(k_template, 1, key_v3, payload_v3, error3));
    CHECK(load_and_render(r, payload_v3));
    sc_report_close(r);
    return suite_summary("test_key_rotation");
}

int test_plain_passthrough()
{
    sc_report_t r = sc_report_open();
    CHECK(r != nullptr);
    // Plain XML loads without any registered key.
    CHECK_EQ(sc_report_load_string(r, k_template, 0), SC_OK);
    CHECK_EQ(sc_report_add_datasource_json(r, "customers", k_json, 0), SC_OK);
    CHECK_EQ(sc_report_render(r), SC_OK);
    sc_report_close(r);
    return suite_summary("test_plain_passthrough");
}

int test_key_validation()
{
    uint8_t key[k_key_len];
    make_key(key, 0x55);

    sc_report_t r = sc_report_open();
    CHECK(r != nullptr);
    CHECK_EQ(sc_report_set_template_key(r, 1, nullptr, k_key_len),
             SC_ERR_INVALID_ARG);
    CHECK_EQ(sc_report_set_template_key(r, 1, key, k_key_len - 1),
             SC_ERR_INVALID_ARG);
    const std::string msg = sc_report_last_error(r);
    CHECK(msg.find("32 bytes") != std::string::npos);
    CHECK_EQ(sc_report_set_template_key(r, 1, key, k_key_len), SC_OK);
    sc_report_close(r);
    return suite_summary("test_key_validation");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_load_string_roundtrip();
    fails += test_load_file_roundtrip();
    fails += test_missing_key_rejected();
    fails += test_tamper_rejected();
    fails += test_key_rotation();
    fails += test_plain_passthrough();
    fails += test_key_validation();
    printf("test_template_crypto: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
