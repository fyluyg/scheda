//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        main.cpp
/// \brief       Sample 41: encrypted template round trip.
///
///              Packages the plain 41_template_crypto.xml into a
///              "SCHEDA-SEC v1" AES-256-GCM container with the same
///              crypto core that tools/tpl_encrypt links (in production
///              the payload is produced by that tool and shipped instead
///              of the plain XML), then walks the host side of the
///              contract:
///
///                1. load without a key      -> SC_ERR_PARSE (the error
///                                             names the key_id and the
///                                             fix-up call)
///                2. register the key, load  -> render + SVG export
///                3. flip one ciphertext bit -> SC_ERR_PARSE ("tag
///                                             mismatch", plaintext
///                                             never released)
///
///              Usage: sample_41_template_crypto [out_dir]
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-17
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-17 | 0.1.0 | fylu | Initial version
//********************************************************************
#include "scheda.h"

#include "core/secure_template.hpp"
#include "plat/plat_util.hpp"
#include "sample_util.hpp"

#include <cstdio>
#include <string>

using namespace scheda::secure_template;

namespace
{

/// Deterministic sample key (seed + i*7, same scheme as the crypto tests).
void make_key(uint8_t key[k_key_len], uint8_t seed)
{
    for (std::size_t i = 0; i < k_key_len; ++i)
        key[i] = static_cast<uint8_t>(seed + i * 7);
}

const uint32_t k_key_id = 42;

const char *k_items =
    R"([{"name":"Alice","qty":3},
    {"name":"Bob","qty":5},
    {"name":"Carol","qty":2}])";

/// Read the template copied next to the executable.
bool read_template(const char *path, std::string &out)
{
    return scheda::plat::read_file(path, out) && !out.empty();
}

int fails = 0;

/// One pass of the pipeline: register key -> load -> data -> render ->
/// export SVG. Returns 0 on success.
int render_payload(sc_report_t report, const std::string &payload,
                    const char *out_dir, const char *base)
{
    int rc = sc_report_load_string(report, payload.data(), payload.size());
    std::printf("[%s] load_string = %d (%s)\n", base, rc,
                sc_report_last_error(report));
    if (rc != SC_OK)
        return 1;

    rc = sc_report_add_datasource_json(report, "items", k_items, 0);
    std::printf("[%s] add_datasource_json = %d (%s)\n", base, rc,
                sc_report_last_error(report));
    if (rc != SC_OK)
        return 1;

    rc = sc_report_render(report);
    std::printf("[%s] render = %d, pages = %d (%s)\n", base, rc,
                sc_report_page_count(report), sc_report_last_error(report));
    if (rc != SC_OK)
        return 1;

    rc = sc_report_export_svg(report, out_dir, base);
    std::printf("[%s] export_svg = %d (%s)\n", base, rc,
                sc_report_last_error(report));
    return rc == SC_OK ? 0 : 1;
}

} // namespace

int main(int argc, char **argv)
{
    const char *out_dir = argc > 1 ? argv[1] : "out";
    const std::string tpl =
        sample_util::resource(argv[0], "41_template_crypto.xml");

    // ── Package the plain template (production: tools/tpl_encrypt) ──
    std::string xml;
    if (!read_template(tpl.c_str(), xml))
    {
        std::printf("cannot read template: %s\n", tpl.c_str());
        return 1;
    }
    uint8_t key[k_key_len];
    make_key(key, 0x11);
    std::string payload, error;
    if (!encrypt(xml, k_key_id, key, payload, error))
    {
        std::printf("encrypt failed: %s\n", error.c_str());
        return 1;
    }
    std::printf("encrypted template: %zu plain bytes -> %zu container "
                "bytes (key_id %u)\n",
                xml.size(), payload.size(), static_cast<unsigned>(k_key_id));

    if (!sample_util::ensure_dir(out_dir))
    {
        std::printf("failed to create output dir: %s\n", out_dir);
        return 1;
    }
    const std::string sec_path =
        std::string(out_dir) + "/41_template_crypto.sec";
    {
        std::ofstream out(sec_path, std::ios::binary | std::ios::trunc);
        if (!out)
        {
            std::printf("cannot write %s\n", sec_path.c_str());
            return 1;
        }
        out.write(payload.data(),
                  static_cast<std::streamsize>(payload.size()));
    }
    std::printf("container written to %s\n", sec_path.c_str());

    sc_report_t report = sc_report_open();
    if (report == nullptr)
    {
        std::printf("failed to open report\n");
        return 1;
    }

    // ── 1. No key registered: the load must fail with a fix-up hint ──
    int rc = sc_report_load_string(report, payload.data(), payload.size());
    std::printf("[no-key] load_string = %d (%s)\n", rc,
                sc_report_last_error(report));
    if (rc == SC_OK)
        ++fails;

    // ── 2. Register the key, then the same payload loads and renders ──
    rc = sc_report_set_template_key(report, k_key_id, key, k_key_len);
    std::printf("[key] set_template_key = %d (%s)\n", rc,
                sc_report_last_error(report));
    if (rc != SC_OK)
        ++fails;
    else
        fails += render_payload(report, payload, out_dir, "41_crypto");

    // ── 3. Tampered payload: GCM authentication must refuse it ──
    std::string tampered = payload;
    tampered.back() ^= 0x01;
    rc = sc_report_load_string(report, tampered.data(), tampered.size());
    std::printf("[tampered] load_string = %d (%s)\n", rc,
                sc_report_last_error(report));
    if (rc == SC_OK)
        ++fails;

    sc_report_close(report);
    std::printf("sample_41_template_crypto: %s\n",
                fails == 0 ? "ok" : "failed");
    return fails != 0 ? 1 : 0;
}
