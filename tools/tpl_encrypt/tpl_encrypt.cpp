//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        tpl_encrypt.cpp
/// \brief       CLI packaging tool: wraps a report template in the
///              "SCHEDA-SEC v1" AES-256-GCM container (or unwraps one
///              for verification). Keys stay on the host side; the
///              engine only ever decrypts at load time.
///
///              Usage:
///                tpl_encrypt --key-id N (--key HEX | --key-file PATH
///                | --key-env NAME) [--decrypt] INPUT [OUTPUT]
///
///              OUTPUT defaults to stdout. --key-env is the safest
///              option (hex string stored outside the shell history).
///              In --decrypt mode the key_id is read from the payload
///              header, so --key-id is not needed.
///
/// \version     v0.1.1
/// \author      fylu
/// \date        2026-12-14
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-14 | 0.1.0 | fylu | Initial version
/// 2026-12-18 | 0.1.1 | fylu | read_file folded into
///                            common/plat/plat_util.hpp
//********************************************************************
#include "core/secure_template.hpp"

#include "plat/plat_util.hpp"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

namespace
{

using namespace scheda::secure_template;

void usage()
{
    std::cerr
        << "usage: tpl_encrypt --key-id N (--key HEX | --key-file PATH |\n"
        << "         --key-env NAME) [--decrypt] INPUT [OUTPUT]\n"
        << "\n"
        << "  Wraps INPUT (a plain .xml template) in a SCHEDA-SEC v1\n"
        << "  AES-256-GCM container; with --decrypt it unwraps and\n"
        << "  verifies the authentication tag instead.\n"
        << "\n"
        << "  --key-id N    numeric key id stored in the container header\n"
        << "                (omit in --decrypt mode: it is read back from\n"
        << "                the payload and reported)\n"
        << "  --key HEX     32-byte key as 64 hex characters\n"
        << "  --key-file F  raw 32-byte key file\n"
        << "  --key-env V   key as 64 hex characters in $V (keeps the key\n"
        << "                out of the shell history)\n"
        << "  OUTPUT        defaults to stdout\n";
}

bool read_file(const std::string &path, std::string &out, std::string &error)
{
    // Shared file read (common/plat/plat_util.hpp); the error text stays
    // tool-specific.
    if (!scheda::plat::read_file(path, out))
    {
        error = "cannot open \"" + path + "\"";
        return false;
    }
    return true;
}

bool write_out(const std::string &path, const std::string &data,
                std::string &error)
{
    if (path.empty() || path == "-")
    {
        std::cout.write(data.data(),
                        static_cast<std::streamsize>(data.size()));
        return std::cout.good();
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out)
    {
        error = "cannot write \"" + path + "\"";
        return false;
    }
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    if (!out.good())
    {
        error = "write failed: \"" + path + "\"";
        return false;
    }
    return true;
}

int hex_val(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

/// Fill `key` from 64 hex characters; false + `error` otherwise.
bool parse_hex_key(const char *hex, uint8_t key[k_key_len],
                    std::string &error)
{
    if (std::strlen(hex) != 2 * k_key_len)
    {
        error = "key must be exactly 64 hex characters (32 bytes)";
        return false;
    }
    for (std::size_t i = 0; i < k_key_len; ++i)
    {
        const int hi = hex_val(hex[2 * i]);
        const int lo = hex_val(hex[2 * i + 1]);
        if (hi < 0 || lo < 0)
        {
            error = "key contains non-hex characters";
            return false;
        }
        key[i] = (uint8_t)((hi << 4) | lo);
    }
    return true;
}

/// Resolve the key from one of the three mutually exclusive sources.
bool resolve_key(const char *key_hex, const char *key_file,
                    const char *key_env, uint8_t key[k_key_len],
                    std::string &error)
{
    if (key_hex != nullptr)
        return parse_hex_key(key_hex, key, error);
    if (key_file != nullptr)
    {
        std::string raw;
        if (!read_file(key_file, raw, error))
            return false;
        if (raw.size() != k_key_len)
        {
            error = "key file must contain exactly 32 raw bytes (got " +
                    std::to_string(raw.size()) + ")";
            return false;
        }
        std::memcpy(key, raw.data(), k_key_len);
        return true;
    }
    if (key_env != nullptr)
    {
        const char *v = std::getenv(key_env);
        if (v == nullptr)
        {
            error = std::string("environment variable ") + key_env +
                    " is not set";
            return false;
        }
        return parse_hex_key(v, key, error);
    }
    error = "no key source given (use --key, --key-file or --key-env)";
    return false;
}

} // namespace

int main(int argc, char **argv)
{
    uint32_t key_id = 0;
    bool have_key_id = false;
    bool decrypt_mode = false;
    const char *key_hex = nullptr;
    const char *key_file = nullptr;
    const char *key_env = nullptr;
    const char *input = nullptr;
    const char *output = nullptr;

    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        if (a == "--key-id" && i + 1 < argc)
        {
            char *end = nullptr;
            const unsigned long v = std::strtoul(argv[++i], &end, 0);
            if (end == argv[i] || *end != '\0' || v > 0xffffffffUL)
            {
                std::cerr << "tpl_encrypt: --key-id must be an integer in "
                             "[0, 4294967295]\n";
                return 1;
            }
            key_id = (uint32_t)v;
            have_key_id = true;
        }
        else if (a == "--key" && i + 1 < argc)
            key_hex = argv[++i];
        else if (a == "--key-file" && i + 1 < argc)
            key_file = argv[++i];
        else if (a == "--key-env" && i + 1 < argc)
            key_env = argv[++i];
        else if (a == "--decrypt")
            decrypt_mode = true;
        else if (a == "-h" || a == "--help")
        {
            usage();
            return 0;
        }
        else if (a.size() >= 1 && a[0] == '-' && a != "-")
        {
            std::cerr << "tpl_encrypt: unknown option \"" << a << "\"\n";
            usage();
            return 1;
        }
        else if (input == nullptr)
            input = argv[i];
        else if (output == nullptr)
            output = argv[i];
        else
        {
            std::cerr << "tpl_encrypt: too many positional arguments\n";
            usage();
            return 1;
        }
    }

    if (input == nullptr)
    {
        usage();
        return 1;
    }
    const int key_sources =
        (key_hex != nullptr) + (key_file != nullptr) + (key_env != nullptr);
    if (key_sources > 1)
    {
        std::cerr << "tpl_encrypt: give exactly one of --key, --key-file, "
                     "--key-env\n";
        return 1;
    }
    if (!decrypt_mode && !have_key_id)
    {
        std::cerr << "tpl_encrypt: --key-id is required when encrypting\n";
        return 1;
    }

    uint8_t key[k_key_len];
    std::string error;
    if (!resolve_key(key_hex, key_file, key_env, key, error))
    {
        std::cerr << "tpl_encrypt: " << error << "\n";
        return 1;
    }

    std::string data;
    if (!read_file(input, data, error))
    {
        std::cerr << "tpl_encrypt: " << error << "\n";
        return 1;
    }

    std::string result;
    if (!decrypt_mode)
    {
        if (!encrypt(data, key_id, key, result, error))
        {
            std::cerr << "tpl_encrypt: " << error << "\n";
            return 1;
        }
    }
    else
    {
        uint32_t payload_key_id = 0;
        if (!header_key_id(data, payload_key_id))
        {
            std::cerr << "tpl_encrypt: input is not a SCHEDA-SEC v1 payload\n";
            return 1;
        }
        if (!decrypt(data, payload_key_id, key, result, error))
        {
            std::cerr << "tpl_encrypt: " << error << "\n";
            return 1;
        }
        std::cerr << "tpl_encrypt: decrypted with key_id "
                  << payload_key_id << " (tag verified)\n";
    }

    if (!write_out(output == nullptr ? "" : output, result, error))
    {
        std::cerr << "tpl_encrypt: " << error << "\n";
        return 1;
    }
    return 0;
}
