#ifndef __Shell_include__
#define __Shell_include__ 1

#include "threads/Thread.hpp"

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
     * Line buffer and queue in one: the input thread (Interact)
     * appends characters at _count, the shell cuts at the first
     * newline and executes. Characters that arrive while a line is
     * executed stay behind the '\0' of that line and become the next
     * line after clean(). _count is written by the input thread and
     * read by the shell, so it has to be volatile; addChar(), del()
     * and clean() additionally run with interrupts off, which keeps
     * the other thread from being scheduled in between.
     */
    volatile int _count;

    /// The emulated C64, as long as it is running.
    C64* _c64;

    /**
     * Where the keystrokes go: true while the C64 has the keyboard.
     * Written by the shell thread (the "c64" commands) and read by
     * the input thread, so it has to be volatile like _count.
     */
    volatile bool _c64Kbd;

    /// A first '~' was seen while the C64 has the keyboard.
    bool _tilde;

    void clean (int end = -1);

public:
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
     * Forward a keystroke to the emulated C64 while it has the
     * keyboard. Two '~' in a row give the keyboard back to the
     * shell, the character itself is echoed here (the screen
     * mirror of VESA::print goes to the serial console).
     * @return true when the character was consumed.
     */
    bool toC64 (char c);

    /**
     * Forward a whole escape sequence of the terminal (arrows, F
     * keys, home, ...) to the emulated C64 while it has the keyboard.
     * @return false when the shell has the keyboard; sequences the
     * machine has no key for are dropped, not passed on.
     */
    bool toC64Seq (const char* seq, uint8_t len);

    /**
     * try Execute _line.
     * The Main loop of the Shell Thread tries to execute the Shell-Line.
     * @return is true, if it was possible to execute the command in _line
     */
    bool tryExecute ();
};

#endif
