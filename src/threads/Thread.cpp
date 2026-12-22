#include "threads/Thread.hpp"

#include "OS.hpp"
#include "devices/CPU.hpp"
#include "devices/Uart.hpp"
#include "heap/MM.hpp"
#include "threads/Scheduler.hpp"

Thread::Thread(bool cooperative)
{
    _id = Scheduler::_nextid++;
    _mode = cooperative ? Thread::MODE::co_fresh : Thread::MODE::fresh;
    _stackPointer = new uint32_t[MM::APP_STACK];
    _stack = _stackPointer;
    _stackPointer += MM::APP_STACK;
    _time = 0;
}

Thread::~Thread()
{
    delete[] _stack;
}

void Thread::start()
{
    _time = OS::systime;
    main();

    if (_mode == Thread::MODE::cooperate) {
        /* A finished cooperative thread wakes the scheduler up. */
        Scheduler::_mode = Scheduler::MODE::RUNNING;
    }

    /* Thread suicide. */
    Scheduler::kill(this);

    /* Wait until the scheduler deletes me. */
    for (;;) {
        CPU::me().wait();
    }
}

void Thread::dump()
{
    Uart::puts(" ");
    Uart::putDec(_id);
    Uart::puts(" ");
    Uart::putDec(OS::systime - _time);
    Uart::puts("ms ");

    switch (_mode) {
    case MODE::fresh:
        Uart::puts("fresh     ");
        break;
    case MODE::young:
        Uart::puts("young     ");
        break;
    case MODE::normal:
        Uart::puts("normal    ");
        break;
    case MODE::co_fresh:
        Uart::puts("co. fresh ");
        break;
    case MODE::co_young:
        Uart::puts("co. young ");
        break;
    case MODE::cooperate:
        Uart::puts("cooperate ");
        break;
    default:
        Uart::puts("KILLED    ");
        break;
    }

    Uart::puts("'");
    Uart::puts(name());
    Uart::puts("'\n");
}
