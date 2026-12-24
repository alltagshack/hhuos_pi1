#pragma once

/*
 * Serial interface (ported from the Pi4 project).
 * Used as keyboard replacement by the Interact thread.
 */
class Serial {
public:
    virtual void write(const char* buffer) = 0;
    virtual void write(unsigned char ch) = 0;
    virtual unsigned char read() = 0;
    virtual bool readReady() = 0;
    virtual bool writeReady() = 0;

    /// Dummy: only important for a mini UART with a software buffer.
    virtual void loadOutputFifo() {}

    virtual ~Serial() {}

protected:
    Serial() {}

private:
    Serial(const Serial&) = delete;
    void operator=(const Serial&) = delete;
};
