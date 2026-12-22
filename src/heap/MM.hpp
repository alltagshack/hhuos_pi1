#pragma once

#include <stdint.h>

/*
 * Memory management interface, ported from the Pi4 project.
 *
 * The heap is split into two areas so a reserved region (for example the
 * framebuffer) can sit between them. On the Pi1 the second area is currently
 * unused and both boundaries are defined by the linker script.
 */
class MM {
public:
    struct Area {
        uint32_t startAddr;
        uint32_t endAddr;
    };

    static Area areas[2];

    /// Stack size for each thread in 32-bit words (16 KiB).
    static const uint32_t APP_STACK = 4096;

    virtual void free(void* ptr) = 0;
    virtual void* alloc(uint32_t reqSize) = 0;
    virtual void freeById(uint32_t id) = 0;
    virtual void dump() = 0;
    virtual uint32_t unused() = 0;

    virtual ~MM() {}

protected:
    MM() {}

    /// All pointers returned by alloc() are aligned to this value.
    static const uint8_t PTR_ALLIGN = 8;

private:
    MM(const MM&) = delete;
    void operator=(MM const&) = delete;
};
