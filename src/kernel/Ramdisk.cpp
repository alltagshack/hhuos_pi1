#include "kernel/Ramdisk.hpp"

#include "OS.hpp"

/* The image produced by tools/mkramdisk.py, linked in as data. */
extern uint8_t _binary_ramdisk_bin_start[];
extern uint8_t _binary_ramdisk_bin_end[];

namespace {

constexpr uint32_t MAGIC = 0x444d4152; /* "RAMD" little endian */
constexpr uint32_t HEAD = 12;          /* magic + count + total */
constexpr uint32_t REC = 40;           /* one record */
constexpr uint32_t NAME = 32;          /* name field of a record */
constexpr uint32_t CAP = 32u << 20;    /* no image is bigger */

/* Byte wise: the ARMv6 faults unaligned word accesses. */
uint32_t le32(const uint8_t* p)
{
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8)
        | (static_cast<uint32_t>(p[2]) << 16)
        | (static_cast<uint32_t>(p[3]) << 24);
}

char lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

/**
 * The image in use with its checked header: nullptr when the magic,
 * the size or the record count does not hold. The size of the
 * external image comes from its own header, the linked one must match
 * its symbols.
 */
const uint8_t* checked(uint32_t* size, uint32_t* count)
{
    const uint8_t* img;
    uint32_t total;
    if (OS::ramdiskAddr != 0) {
        img = reinterpret_cast<const uint8_t*>(OS::ramdiskAddr);
        if (le32(img) != MAGIC) {
            return nullptr;
        }
        total = le32(img + 8);
    } else {
        img = _binary_ramdisk_bin_start;
        total = static_cast<uint32_t>(
            _binary_ramdisk_bin_end - _binary_ramdisk_bin_start);
        if (total < HEAD || le32(img) != MAGIC || le32(img + 8) != total) {
            return nullptr;
        }
    }
    const uint32_t n = le32(img + 4);
    if (total < HEAD || total > CAP || n > (total - HEAD) / REC) {
        return nullptr;
    }
    *size = total;
    *count = n;
    return img;
}

} // namespace

namespace Ramdisk {

const uint8_t* image(uint32_t* size)
{
    uint32_t count;
    return checked(size, &count);
}

unsigned count()
{
    uint32_t total;
    uint32_t n;
    if (checked(&total, &n) == nullptr) {
        return 0;
    }
    return n;
}

bool entry(unsigned i, const char** name, unsigned* loadAddr, uint32_t* size)
{
    uint32_t total;
    uint32_t n;
    const uint8_t* img = checked(&total, &n);
    if (img == nullptr || i >= n) {
        return false;
    }
    const uint8_t* rec = img + HEAD + i * REC;
    unsigned k = 0;
    while (k < NAME && rec[k] != 0) {
        ++k;
    }
    const uint32_t len = le32(rec + 32);
    const uint32_t off = le32(rec + 36);
    if (k == NAME || len < 2 || off > total || len > total - off) {
        return false;
    }
    *name = reinterpret_cast<const char*>(rec);
    *loadAddr = static_cast<unsigned>(img[off])
        | (static_cast<unsigned>(img[off + 1]) << 8);
    *size = len;
    return true;
}

const uint8_t* file(const char* name, uint32_t* size)
{
    uint32_t total;
    uint32_t n;
    const uint8_t* img = checked(&total, &n);
    if (img == nullptr || name == nullptr) {
        return nullptr;
    }
    for (uint32_t i = 0; i < n; ++i) {
        const uint8_t* rec = img + HEAD + i * REC;
        const char* a = reinterpret_cast<const char*>(rec);
        unsigned k = 0;
        while (k < NAME && a[k] != 0 && name[k] != 0
                && lower(a[k]) == lower(name[k])) {
            ++k;
        }
        if (k == NAME || a[k] != 0 || name[k] != 0) {
            continue; /* not the file (or not terminated) */
        }
        const uint32_t len = le32(rec + 32);
        const uint32_t off = le32(rec + 36);
        if (len < 2 || off > total || len > total - off) {
            return nullptr;
        }
        *size = len;
        return img + off;
    }
    return nullptr;
}

} // namespace Ramdisk
