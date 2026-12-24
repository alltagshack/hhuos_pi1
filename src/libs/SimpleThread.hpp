#ifndef __SimpleThread_hpp__
#define __SimpleThread_hpp__ 1

#include "threads/Thread.hpp"

/**
 * A Thread implementation with the main() as parameter in constructor.
 *
 * Pi1 difference: the Pi4 project uses std::function here. With
 * -ffreestanding and the current toolchain no C++ standard library is
 * available, so a plain function pointer is used. All call sites use
 * capture-less lambdas, which convert to function pointers.
 *
 * @see the Shell.cpp for examples.
 */
template <class T>
class SimpleThread : public Thread {

private:
    /// we do not want copying instances
    SimpleThread(const SimpleThread& copy) = delete;
    void operator=(SimpleThread const&) = delete;

    T _para;
    void (*_foo)(T&);

public:
    SimpleThread(T para, void (*foo)(T&), bool cooperative = false)
        : Thread(cooperative)
    {
        _para = para;
        _foo = foo;
    }

    char* name() { return "a Simple Thread"; }

    void main() { _foo(_para); }
};

#endif
