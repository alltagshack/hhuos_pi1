#pragma once

#include <stddef.h>
#include <stdint.h>

#include "heap/MM.hpp"

class Serial;
class Shell;

/*
 * OS namespace.
 * It collects some very important objects and values of the system.
 */
namespace OS {

/// Counts the PIT ticks (1 tick = 10 ms).
extern volatile unsigned long systime;

/// The active memory manager.
extern MM* mm;

/// The shell thread.
extern Shell* shell;

/// The serial interface (used as keyboard replacement).
extern Serial* serial;

/// Address of the ramdisk image (config.txt loads it, default 0x100000).
extern uint64_t ramdiskAddr;

/**
 * Context frame of the currently dispatched thread.
 * The assembly exception entry stores the frame on the stack of the
 * interrupted thread and passes the pointer to the dispatcher; this is
 * the Pi1 counterpart of the os_regs array in the Pi4 project.
 */
extern uint32_t* context;

} // namespace OS

void* operator new(size_t size);
void* operator new[](size_t size);
void operator delete(void* ptr);
void operator delete[](void* ptr);
void operator delete(void* ptr, size_t size);
void operator delete[](void* ptr, size_t size);
