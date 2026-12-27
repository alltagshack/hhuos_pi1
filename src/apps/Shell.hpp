#ifndef __Shell_include__
#define __Shell_include__ 1

#include "threads/Thread.hpp"
#include "libs/Font.hpp"

/// a limit for the max chars in a shell command
#define Shell_MAXLINE 100

class C64;

/**
 * Command Shell (ported from the Pi4 project).
 * This is a command shell to start threads, see memory chunks and
 * processes and more.
 */
class Shell : public Thread {

private:
    /// we do not want copying instances
    Shell (const Shell &copy) = delete;
    void operator= (Shell const &) = delete;

    char _line[Shell_MAXLINE];
    /**
     * _count is written by the Interact thread and read by the shell
     * thread, so it has to be volatile: the compiler must not keep it in
     * a register across the polling loop.
     */
    volatile int _count;

    /// The emulated C64, as long as it is running.
    C64* _c64;

    void clean ();

public:
    Font _font;
    Shell ();

    char * name () {return "SHELL";}
    void main ();
    
    /**
     * Add Character.
     * Method to add a charater to the Shell line.
     */
    void addChar (char c);
    
    void del ();

    /**
     * try Execute _line.
     * The Main loop of the Shell Thread tries to execute the Shell-Line.
     * @return is true, if it was possible to execute the command in _line
     */
    bool tryExecute ();
};

#endif
