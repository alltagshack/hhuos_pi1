/*
 * Build the ramdisk image from the PRG files of a directory.
 *
 * The image ends up as sdcard/ramdisk.bin next to kernel.img. The Pi
 * firmware loads it to the address of `ramfsaddr` in config.txt
 * (0x100000, the area up to 0x180000 is reserved in src/link.ld) and
 * the kernel reads it from there. Layout, all numbers little endian:
 *
 *     0   magic   "RAMD"
 *     4   u32     count           number of files
 *     8   u32     total           size of the whole image in bytes
 *     12  count records, 40 bytes each:
 *         char    name[32]        NUL terminated file name
 *         u32     size            file size in bytes
 *         u32     offset          absolute offset in the image
 *     ... the files themselves, a .prg starts with its load address
 *
 * The recipe in the Makefile runs on every build because make cannot
 * depend on the file names one by one (they contain spaces). The image
 * is therefore only rewritten when the content changed, so the file on
 * the SD card stays untouched when nothing moved.
 *
 * Usage:
 *   tools/mkramdisk <prg-dir> <out>
 */

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr uint32_t HEAD = 12;  /* magic + count + total */
constexpr uint32_t REC = 40;   /* one record: name[32] + size + offset */
constexpr uint32_t NAME = 32;  /* name field of a record */
constexpr uint32_t MAX = 0x80000; /* 0x100000..0x180000 is reserved */

const char* const USAGE =
    "usage: mkramdisk <prg-dir> <out>\n";

void put32(std::vector<uint8_t>& out, uint32_t v)
{
    out.push_back(static_cast<uint8_t>(v));
    out.push_back(static_cast<uint8_t>(v >> 8));
    out.push_back(static_cast<uint8_t>(v >> 16));
    out.push_back(static_cast<uint8_t>(v >> 24));
}

bool endsWithPrg(const std::string& name)
{
    if (name.size() < 4) {
        return false;
    }
    std::string suffix = name.substr(name.size() - 4);
    for (char& c : suffix) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return suffix == ".prg";
}

bool readAll(const fs::path& file, std::vector<uint8_t>& data)
{
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return false;
    }
    data.assign(std::istreambuf_iterator<char>(in),
                std::istreambuf_iterator<char>());
    return true;
}

/**
 * The image of all *.prg files in src, sorted by name: false when the
 * directory cannot be read, otherwise the result (warnings go to
 * stderr, skipped files are counted like the caller did before).
 */
bool build(const fs::path& src, std::vector<uint8_t>& out)
{
    std::vector<std::string> names;
    try {
        for (const auto& entry : fs::directory_iterator(src)) {
            std::string name = entry.path().filename().string();
            if (endsWithPrg(name)) {
                names.push_back(name);
            }
        }
    } catch (const fs::filesystem_error& e) {
        fprintf(stderr, "mkramdisk: error: %s\n", e.what());
        return false;
    }
    std::sort(names.begin(), names.end());

    /* The record table is laid out for every name found, a skipped
     * file only leaves its slot unused (offsets stay absolute). */
    uint32_t pos = HEAD + REC * static_cast<uint32_t>(names.size());
    std::vector<std::string> kept;
    std::vector<std::vector<uint8_t>> blobs;
    std::vector<uint32_t> sizes;
    std::vector<uint32_t> offsets;
    for (const std::string& name : names) {
        if (name.size() >= NAME) {
            fprintf(stderr, "mkramdisk: warning: '%s' is too long, "
                    "skipped\n", name.c_str());
            continue;
        }
        std::vector<uint8_t> data;
        if (!readAll(src / name, data)) {
            fprintf(stderr, "mkramdisk: warning: '%s' cannot be read, "
                    "skipped\n", name.c_str());
            continue;
        }
        if (data.size() < 3) { /* two address bytes plus something */
            fprintf(stderr, "mkramdisk: warning: '%s' is too short, "
                    "skipped\n", name.c_str());
            continue;
        }
        kept.push_back(name);
        sizes.push_back(static_cast<uint32_t>(data.size()));
        offsets.push_back(pos);
        blobs.push_back(std::move(data));
        pos += sizes.back();
    }

    out.clear();
    out.reserve(pos);
    out.insert(out.end(), {'R', 'A', 'M', 'D'});
    put32(out, static_cast<uint32_t>(blobs.size()));
    put32(out, pos);
    for (size_t i = 0; i < blobs.size(); i++) {
        const size_t base = out.size();
        out.resize(base + NAME, 0);
        memcpy(&out[base], kept[i].data(), kept[i].size());
        put32(out, sizes[i]);
        put32(out, offsets[i]);
    }
    for (const std::vector<uint8_t>& blob : blobs) {
        out.insert(out.end(), blob.begin(), blob.end());
    }
    return true;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc != 3) {
        fprintf(stderr, "%s", USAGE);
        return 2;
    }
    std::vector<uint8_t> data;
    if (!build(argv[1], data)) {
        return 1;
    }
    if (data.size() > MAX) {
        fprintf(stderr, "mkramdisk: error: image is %zu bytes, the limit "
                "is %u (0x100000..0x180000 is reserved for it)\n",
                data.size(), MAX);
        return 1;
    }
    /* Content stable: an unchanged image keeps its modification time
     * and the file on the SD card stays as it is. */
    std::vector<uint8_t> old;
    if (readAll(argv[2], old) && old == data) {
        return 0;
    }
    std::ofstream out(argv[2], std::ios::binary | std::ios::trunc);
    if (!out) {
        fprintf(stderr, "mkramdisk: error: cannot write %s\n", argv[2]);
        return 1;
    }
    out.write(reinterpret_cast<const char*>(data.data()),
              static_cast<std::streamsize>(data.size()));
    if (!out) {
        fprintf(stderr, "mkramdisk: error: cannot write %s\n", argv[2]);
        return 1;
    }
    const uint32_t count = data.size() >= HEAD + 4
        ? static_cast<uint32_t>(data[4])
            | (static_cast<uint32_t>(data[5]) << 8)
            | (static_cast<uint32_t>(data[6]) << 16)
            | (static_cast<uint32_t>(data[7]) << 24)
        : 0;
    printf("mkramdisk: %s: %u files, %zu bytes\n", argv[2], count,
           data.size());
    return 0;
}
