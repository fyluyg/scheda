//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        fuzz_driver.cpp
/// \brief       Standalone replay driver for the fuzz target: feeds every
///              file of a corpus directory through LLVMFuzzerTestOneInput.
///
///              This is the smoke-test mode that runs on any compiler (no
///              libFuzzer needed): a crash/ASAN report in any seed fails
///              the run. Under clang the same corpus seeds the real
///              libFuzzer binary (SCHEDA_BUILD_FUZZERS=ON).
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
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, std::size_t size);

namespace {

bool read_file(const std::string &path, std::vector<uint8_t> &out)
{
    std::FILE *f = std::fopen(path.c_str(), "rb");
    if (f == nullptr)
        return false;
    std::fseek(f, 0, SEEK_END);
    const long len = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (len <= 0)
    {
        std::fclose(f);
        return false;
    }
    out.resize(static_cast<std::size_t>(len));
    const std::size_t got =
        std::fread(out.data(), 1, out.size(), f);
    std::fclose(f);
    out.resize(got);
    return true;
}

} // namespace

int main(int argc, char **argv)
{
    const char *dir = (argc > 1) ? argv[1] : ".";
    if (!std::filesystem::is_directory(dir))
    {
        std::fprintf(stderr, "fuzz_driver: not a directory: %s\n", dir);
        return 2;
    }

    std::vector<std::string> inputs;
    for (const auto &entry : std::filesystem::directory_iterator(dir))
    {
        if (entry.is_regular_file())
            inputs.push_back(entry.path().string());
    }
    std::sort(inputs.begin(), inputs.end());
    if (inputs.empty())
    {
        std::fprintf(stderr, "fuzz_driver: no inputs in %s\n", dir);
        return 2;
    }

    int failures = 0;
    for (const auto &path : inputs)
    {
        std::vector<uint8_t> data;
        if (!read_file(path, data))
        {
            std::fprintf(stderr, "fuzz_driver: cannot read %s\n",
                         path.c_str());
            ++failures;
            continue;
        }
        LLVMFuzzerTestOneInput(data.data(), data.size());
        std::printf("  ok %s (%zu bytes)\n", path.c_str(), data.size());
    }

    std::printf("fuzz_driver: %zu inputs, %d failures\n", inputs.size(),
                failures);
    return failures == 0 ? 0 : 1;
}
