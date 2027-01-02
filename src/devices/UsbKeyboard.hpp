#pragma once

#include <stdint.h>

/*
 * Minimal USB HID keyboard driver for the BCM2835 DWC2 host
 * controller (Raspberry Pi 1).
 *
 * The kernel runs without an MMU, so the physical addresses of the
 * transfer buffers can be handed directly to the controller's DMA
 * registers. A QEMU USB keyboard (-device usb-kbd) is enumerated at
 * boot and polled as a boot-protocol keyboard. The decoded bytes go
 * into a small queue that the Interact thread drains next to UART0.
 */
class UsbKeyboard {
public:
    /// Singleton: get the keyboard instance.
    static UsbKeyboard* me()
    {
        static UsbKeyboard instance;
        return &instance;
    }

    /**
     * Initialize the controller, reset the port and enumerate the
     * keyboard. Safe to call when no device is attached: it just
     * returns false and leaves the driver disabled.
     */
    bool init();

    /// Poll the interrupt endpoint (throttled to the 10 ms system tick).
    void poll();

    bool readReady() const { return _head != _tail; }
    unsigned char read();

private:
    UsbKeyboard() = default;
    UsbKeyboard(const UsbKeyboard&) = delete;
    void operator=(const UsbKeyboard&) = delete;

    bool enumerate();
    bool control(uint8_t requestType, uint8_t request, uint16_t value,
                 uint16_t index, uint16_t length, uint8_t* data);
    bool transfer(uint8_t ep, uint8_t type, bool in, uint8_t pid,
                  uint32_t length, uint16_t mps, uint32_t timeoutUs,
                  uint32_t& hcint, int& actual);
    bool interruptIn();
    void processReport(const uint8_t* report);
    void keyPressed(uint8_t code, uint8_t modifiers);
    void push(uint8_t ch);
    void pushSequence(const char* seq, int len);

    bool _ready = false;
    bool _initialized = false;

    uint8_t _address = 0;
    uint8_t _ep0Mps = 8;
    uint8_t _epNum = 1;
    uint16_t _intrMps = 8;

    uint8_t _lastKeys[6] = {0, 0, 0, 0, 0, 0};
    bool _capsLock = false;
    unsigned long _lastPoll = 0;

    uint8_t _queue[32] = {};
    uint8_t _head = 0;
    uint8_t _tail = 0;

    /// DMA buffer for setup packets, descriptors and HID reports.
    alignas(16) volatile uint8_t _dma[128] = {};
};
