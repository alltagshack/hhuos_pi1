#include "threads/Thread.hpp"

#include "OS.hpp"
#include "devices/CPU.hpp"
#include "devices/PIT.hpp"
#include "devices/VESA.hpp"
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
    _switches = 0;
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
    static char buff[MAXNAMELEN];
    PIT::me()->stampToTime(OS::systime - _time, buff);

    VESA::me().print(" ");
    VESA::me().print(_id, 10);
    VESA::me().print(" ");
    VESA::me().print(buff);
    VESA::me().print(" sw=");
    VESA::me().print(_switches, 10);

    switch (_mode) {
    case MODE::fresh:
        VESA::me().print(" fresh     ");
        break;
    case MODE::young:
        VESA::me().print(" young     ");
        break;
    case MODE::normal:
        VESA::me().print(" normal    ");
        break;
    case MODE::co_fresh:
        VESA::me().print(" co. fresh ");
        break;
    case MODE::co_young:
        VESA::me().print(" co. young ");
        break;
    case MODE::cooperate:
        VESA::me().print(" cooperate ");
        break;
    default:
        VESA::me().print(" KILLED    ");
        break;
    }

    VESA::me().print("'");
    VESA::me().print(name());
    VESA::me().print("'\n");
}
