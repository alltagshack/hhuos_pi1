#include "OS.hpp"

#include <stddef.h>

#include "Critical.hpp"
#include "heap/MM.hpp"

namespace OS {
volatile unsigned long systime = 0;
MM* mm = nullptr;
Shell* shell = nullptr;
Serial* serial = nullptr;
uint64_t ramdiskAddr = 0x100000; ///< where config.txt loads the image
uint32_t* context = nullptr;
} // namespace OS

extern "C" void* __dso_handle;

extern "C" void __cxa_pure_virtual()
{
    /* A pure virtual method was called: stop the system. */
    for (;;) {
    }
}

extern "C" void __cxa_atexit(void (*)(void*), void*, void*)
{
}

extern "C" int atexit(void (*)())
{
    return 0;
}

/*
 * All heap operations are protected against preemption by the scheduler.
 * In exception context the critical section restores the already
 * disabled state.
 */
void* operator new(size_t size)
{
    CriticalSection guard;
    return OS::mm->alloc(size);
}

void* operator new[](size_t size)
{
    CriticalSection guard;
    return OS::mm->alloc(size);
}

void operator delete(void* ptr)
{
    CriticalSection guard;
    OS::mm->free(ptr);
}

void operator delete[](void* ptr)
{
    CriticalSection guard;
    OS::mm->free(ptr);
}

void operator delete(void* ptr, size_t)
{
    CriticalSection guard;
    OS::mm->free(ptr);
}

void operator delete[](void* ptr, size_t)
{
    CriticalSection guard;
    OS::mm->free(ptr);
}
