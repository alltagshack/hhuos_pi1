#pragma once

#include <stdint.h>

/*
 * Minimal USB HID keyboard driver for the BCM2835 DWC2 host
 * controller (Raspberry Pi 1).
 *
 * The kernel runs without an MMU, so the physical addresses of the
 * transfer buffers can be handed directly to the controller's DMA
 * registers (with the BCM2835 bus-address offset). A QEMU USB keyboard
 * (-device usb-kbd, optionally behind the emulated hub) or a keyboard
 * on a hub port of a real Pi is enumerated at boot and polled as a
 * boot-protocol keyboard. The decoded bytes go into a small queue that
 * the Interact thread drains next to UART0.
 */
class UsbKeyboard {
public:
    enum DeviceKind : uint8_t {
        EMPTY = 0,
        HUB = 1,
        KEYBOARD = 2,
        OTHER = 3,
        UNKNOWN = 4
    };

    struct PortInfo {
        uint16_t status = 0;
        uint8_t address = 0;
        uint8_t speed = 0;
        uint8_t deviceClass = 0;
        uint8_t kind = EMPTY;
        uint16_t vendor = 0;
        uint16_t product = 0;
        uint16_t configTotal = 0;
        const char* error = nullptr;
    };

    /// Snapshot for the shell's "usb" command and diagnostics.
    struct Info {
        bool initialized = false;
        bool ready = false;
        uint32_t hprt0 = 0;

        uint8_t rootSpeed = 0;
        uint8_t rootAddress = 0;
        uint8_t rootClass = 0;
        uint8_t rootKind = EMPTY;
        uint16_t rootVendor = 0;
        uint16_t rootProduct = 0;

        uint8_t hubPorts = 0;
        PortInfo ports[15];

        uint8_t keyboardAddress = 0;
        uint8_t keyboardInterface = 0;
        uint8_t keyboardEndpoint = 0;
        uint16_t keyboardMps = 0;
        uint8_t keyboardSpeed = 0;
        bool keyboardSplit = false;
        uint8_t keyboardHubAddress = 0;
        uint8_t keyboardHubPort = 0;

        const char* error = nullptr;
        uint32_t lastHcint = 0;
        uint32_t lastHctsiz = 0;
        uint32_t lastHcchar = 0;
        uint32_t lastHcsplt = 0;
        uint32_t lastHcdma = 0;

        /* Live register snapshot taken by sample() for debugging. */
        bool usbPowerOk = false;
        bool powerQueryBeforeOk = false;
        bool powerCallOk = false;
        bool powerQueryAfterOk = false;
        uint32_t powerBefore = 0;
        uint32_t powerSetResult = 0;
        uint32_t powerAfter = 0;
        uint32_t coreGusbcfg = 0;
        uint32_t coreGahbcfg = 0;
        uint32_t coreHcfg = 0;
        uint32_t coreGintsts = 0;
        uint32_t setupGusbcfg = 0;
        uint32_t setupGahbcfg = 0;
        uint32_t setupHcfg = 0;
        uint32_t setupHprt0 = 0;
        uint32_t setupGintsts = 0;
        uint32_t hfir = 0;
        uint32_t hfnum = 0;
        uint32_t gsnpsid = 0;
        uint32_t ghwcfg2 = 0;
        uint32_t ghwcfg3 = 0;
        uint32_t ghwcfg4 = 0;
        uint32_t gusbcfg = 0;
        uint32_t gahbcfg = 0;
        uint32_t grstctl = 0;
        uint32_t gotgctl = 0;
        uint32_t gintsts = 0;
        uint32_t hcfg = 0;
        uint32_t pcgctl = 0;
        uint32_t grxfsiz = 0;
        uint32_t gnptxfsiz = 0;
        uint32_t hptxfsiz = 0;
        uint32_t hprt0Now = 0;
        uint32_t hcintNow = 0;
        uint32_t hccharNow = 0;
        uint32_t hctsizNow = 0;
        uint32_t hcspltNow = 0;
        uint32_t hcdmaNow = 0;
    };

    /// Singleton: get the keyboard instance.
    static UsbKeyboard* me()
    {
        static UsbKeyboard instance;
        return &instance;
    }

    /**
     * Initialize the controller, reset the port and enumerate the
     * keyboard, descending through one hub level if necessary. Safe
     * to call when no device is attached: it just returns false and
     * leaves the driver disabled.
     */
    bool init();

    /// Poll the interrupt endpoint (throttled to the 10 ms system tick).
    void poll();

    bool readReady() const { return _head != _tail; }
    unsigned char read();

    /// Last detected topology and transfer state, for the shell.
    const Info& info() const { return _info; }

    /// Refresh the live DWC2 register snapshot in info().
    void sample();

private:
    UsbKeyboard() = default;
    UsbKeyboard(const UsbKeyboard&) = delete;
    void operator=(const UsbKeyboard&) = delete;

    /// USB device currently addressed by the control transfers.
    struct Target {
        uint8_t address = 0;
        uint8_t ep0Mps = 8;
        uint8_t speed = 0;      ///< 0 high, 1 full, 2 low
        bool split = false;     ///< full/low-speed device behind HS hub
        uint8_t hubAddress = 0;
        uint8_t hubPort = 0;
    };

    bool readDeviceDescriptor(uint8_t* desc);
    bool readConfigDescriptor(uint8_t* config, uint32_t& total);
    bool setAddress(uint8_t address);
    bool configureKeyboard();
    bool enumerateHub();
    bool getPortStatus(uint8_t port, uint16_t& status);
    bool setPortFeature(uint8_t port, uint8_t feature);
    bool clearPortFeature(uint8_t port, uint8_t feature);

    bool control(uint8_t requestType, uint8_t request, uint16_t value,
                 uint16_t index, uint16_t length, uint8_t* data);
    bool transfer(uint8_t ep, uint8_t type, bool in, uint8_t& pid,
                  uint32_t length, uint16_t mps, uint32_t timeoutUs,
                  uint32_t& hcint, int& actual);
    bool channelAttempt(uint8_t ep, uint8_t type, bool in, uint8_t& pid,
                        uint32_t length, uint16_t mps, bool completeSplit,
                        uint32_t timeoutUs, uint32_t& hcint, int& actual);
    bool interruptIn();
    void processReport(const uint8_t* report);
    void keyPressed(uint8_t code, uint8_t modifiers);
    void push(uint8_t ch);
    void pushSequence(const char* seq, int len);

    bool _ready = false;
    bool _initialized = false;
    bool _rootHighSpeed = false;

    Target _target;
    Info _info;

    uint8_t _epNum = 1;
    uint8_t _ifaceNum = 0;
    uint16_t _intrMps = 8;
    uint8_t _intrPid = 0;
    uint16_t _configTotal = 0;
    const char* _configError = nullptr;

    uint8_t _lastKeys[6] = {0, 0, 0, 0, 0, 0};
    bool _capsLock = false;
    unsigned long _lastPoll = 0;

    uint8_t _queue[32] = {};
    uint8_t _head = 0;
    uint8_t _tail = 0;

    /// DMA buffer for setup packets, descriptors and HID reports.
    alignas(16) volatile uint8_t _dma[128] = {};
};
