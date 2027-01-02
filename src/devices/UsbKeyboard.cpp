#include "UsbKeyboard.hpp"

#include "OS.hpp"
#include "devices/Peripherals.hpp"
#include "devices/PIT.hpp"
#include "devices/Serial.hpp"

/*
 * BCM2835 USB OTG (DWC2) host registers. The controller is at
 * 0x20980000 and its DMA master sees the lower 512 MiB of RAM at GPU
 * bus addresses 0x00000000..0x1fffffff, which are also the CPU
 * physical addresses because the kernel runs without an MMU.
 */
namespace {

constexpr uint32_t USB_BASE = Peripherals::ADDR::BASE + 0x980000;

enum Reg : uint32_t {
    GAHBCFG   = 0x008,
    GUSBCFG   = 0x00C,
    GINTMSK   = 0x018,
    HCFG      = 0x400,
    HAINTMSK  = 0x418,
    HPRT0     = 0x440,
    HCCHAR0   = 0x500,
    HCSPLT0   = 0x504,
    HCINT0    = 0x508,
    HCINTMSK0 = 0x50C,
    HCTSIZ0   = 0x510,
    HCDMA0    = 0x514
};

constexpr uint32_t GUSBCFG_FORCE_HOST = 1u << 29;
constexpr uint32_t GUSBCFG_FORCE_DEV  = 1u << 30;

constexpr uint32_t HCFG_CLKSEL_MASK   = 0x3u;
constexpr uint32_t HCFG_CLKSEL_48MHZ  = 0x1u;

constexpr uint32_t HPRT0_SPD_MASK   = 0x3u << 17;
constexpr uint32_t HPRT0_SPD_SHIFT  = 17;
constexpr uint32_t HPRT0_PWR        = 1u << 12;
constexpr uint32_t HPRT0_RST        = 1u << 8;
constexpr uint32_t HPRT0_ENA        = 1u << 2;
constexpr uint32_t HPRT0_CONNSTS    = 1u << 0;

constexpr uint32_t HCCHAR_CHENA     = 1u << 31;
constexpr uint32_t HCCHAR_CHDIS     = 1u << 30;
constexpr uint32_t HCCHAR_DEVADDR_SHIFT = 22;
constexpr uint32_t HCCHAR_EPTYPE_SHIFT  = 18;
constexpr uint32_t HCCHAR_EPDIR     = 1u << 15;
constexpr uint32_t HCCHAR_EPNUM_SHIFT   = 11;
constexpr uint32_t HCCHAR_MPS_MASK  = 0x7FFu;

constexpr uint32_t EPTYPE_CONTROL   = 0;
constexpr uint32_t EPTYPE_INTERRUPT = 3;

constexpr uint32_t HCINT_XFERCOMPL  = 1u << 0;
constexpr uint32_t HCINT_CHHLTD     = 1u << 1;
constexpr uint32_t HCINT_ERRORS     =
      (1u << 2)  /* AHBERR */
    | (1u << 3)  /* STALL */
    | (1u << 6)  /* NYET */
    | (1u << 7)  /* XACTERR */
    | (1u << 8)  /* BBLERR */
    | (1u << 9)  /* FRMOVRUN */
    | (1u << 10) /* DATATGLERR */
    | (1u << 11) /* BNA */
    | (1u << 12) /* XCS_XACT */
    | (1u << 13) /* FRM_LIST_ROLL */;

constexpr uint32_t HCTSIZ_PKTCNT_ONE = 1u << 19;
constexpr uint32_t HCTSIZ_XFER_MASK = 0x7FFFFu;

inline uint32_t usbRead(Reg reg)
{
    return Peripherals::read32(USB_BASE + reg);
}

inline void usbWrite(Reg reg, uint32_t value)
{
    Peripherals::write32(USB_BASE + reg, value);
}

/* Number of USB HID usage codes that can be translated to a character. */
struct CharBinding {
    uint8_t code;
    char plain;
    char shifted;
};

const CharBinding CHAR_BINDINGS[] = {
    {0x1E, '1', '!'}, {0x1F, '2', '@'}, {0x20, '3', '#'},
    {0x21, '4', '$'}, {0x22, '5', '%'}, {0x23, '6', '^'},
    {0x24, '7', '&'}, {0x25, '8', '*'}, {0x26, '9', '('},
    {0x27, '0', ')'},
    {0x2C, ' ', ' '},
    {0x2D, '-', '_'}, {0x2E, '=', '+'}, {0x2F, '[', '{'},
    {0x30, ']', '}'}, {0x31, '\\', '|'}, {0x32, '#', '~'},
    {0x33, ';', ':'}, {0x34, '\'', '"'}, {0x35, '`', '~'},
    {0x36, ',', '<'}, {0x37, '.', '>'}, {0x38, '/', '?'},
    {0x64, '\\', '|'}
};

} // namespace

bool UsbKeyboard::init()
{
    if (_initialized) {
        return _ready;
    }
    _initialized = true;

    /*
     * Basic host configuration. The QEMU model starts in host mode and
     * does not need most of the clock/FIFO setup of the real hardware,
     * but forcing host mode and selecting the 48 MHz PHY clock are the
     * standard first steps for DWC2 as well.
     */
    usbWrite(GAHBCFG, 0);
    usbWrite(GINTMSK, 0);
    usbWrite(HAINTMSK, 0);
    usbWrite(GUSBCFG, (usbRead(GUSBCFG) & ~GUSBCFG_FORCE_DEV)
                      | GUSBCFG_FORCE_HOST);
    usbWrite(HCFG, (usbRead(HCFG) & ~HCFG_CLKSEL_MASK)
                   | HCFG_CLKSEL_48MHZ);

    /* Do not spend time on the reset when no keyboard is attached. */
    if (!(usbRead(HPRT0) & HPRT0_CONNSTS)) {
        return false;
    }

    /* Reset the root port and wait for the device to be enabled. */
    usbWrite(HPRT0, HPRT0_PWR | HPRT0_RST);
    PIT::me()->delay(10);
    usbWrite(HPRT0, HPRT0_PWR);
    PIT::me()->delay(10);

    const uint32_t port = usbRead(HPRT0);
    if (!(port & HPRT0_ENA)) {
        OS::serial->write("usb: port enable failed\n");
        return false;
    }

    const uint32_t speed = (port & HPRT0_SPD_MASK) >> HPRT0_SPD_SHIFT;
    _ep0Mps = (speed == 0) ? 64 : 8; /* high speed uses 64, else 8 */

    if (!enumerate()) {
        OS::serial->write("usb: enumeration failed\n");
        return false;
    }

    _ready = true;
    _lastPoll = OS::systime;
    OS::serial->write("usb: keyboard ready\n");
    return true;
}

bool UsbKeyboard::enumerate()
{
    uint8_t descriptor[64];

    /* First 8 bytes of the device descriptor to learn bMaxPacketSize0. */
    for (int i = 0; i < 8; ++i) {
        descriptor[i] = 0;
    }
    if (!control(0x80, 0x06, 0x0100, 0, 8, descriptor)) {
        return false;
    }
    if (descriptor[1] != 1) {
        return false;
    }
    const uint8_t mps = descriptor[7];
    if (mps == 8 || mps == 16 || mps == 32 || mps == 64) {
        _ep0Mps = mps;
    }

    /* Complete device descriptor. */
    for (int i = 0; i < 18; ++i) {
        descriptor[i] = 0;
    }
    if (!control(0x80, 0x06, 0x0100, 0, 18, descriptor)) {
        return false;
    }
    if (descriptor[1] != 1 || descriptor[0] < 18) {
        return false;
    }

    /* Move the device to address 1. */
    if (!control(0x00, 0x05, 1, 0, 0, nullptr)) {
        return false;
    }
    _address = 1;

    /* Configuration descriptor header, then the whole configuration. */
    uint8_t config[64];
    for (int i = 0; i < 9; ++i) {
        config[i] = 0;
    }
    if (!control(0x80, 0x06, 0x0200, 0, 9, config)) {
        return false;
    }
    if (config[1] != 2) {
        return false;
    }
    uint32_t total = static_cast<uint32_t>(config[2])
                   | (static_cast<uint32_t>(config[3]) << 8);
    if (total < 9 || total > sizeof(config)) {
        return false;
    }
    for (uint32_t i = 0; i < total; ++i) {
        config[i] = 0;
    }
    if (!control(0x80, 0x06, 0x0200, 0, static_cast<uint16_t>(total),
                 config)) {
        return false;
    }

    /* Find the boot keyboard interface and its interrupt IN endpoint. */
    bool hidKeyboard = false;
    bool foundEndpoint = false;
    uint32_t offset = 0;
    while (offset + 2 <= total) {
        const uint8_t length = config[offset];
        const uint8_t type = config[offset + 1];
        if (length < 2 || offset + length > total) {
            break;
        }
        if (type == 4 && length >= 9) {
            /* bInterfaceClass=3 (HID), subclass=1 (boot), protocol=1 */
            if (config[offset + 5] == 3 && config[offset + 6] == 1
                    && config[offset + 7] == 1) {
                hidKeyboard = true;
            }
        } else if (type == 5 && length >= 7 && hidKeyboard) {
            const uint8_t address = config[offset + 2];
            const uint8_t attributes = config[offset + 3];
            if ((address & 0x80) && (attributes & 0x3) == 3) {
                _epNum = address & 0x0F;
                _intrMps = static_cast<uint16_t>(config[offset + 4]
                           | (static_cast<uint16_t>(config[offset + 5]) << 8));
                _intrMps &= HCCHAR_MPS_MASK;
                foundEndpoint = true;
            }
        }
        offset += length;
    }
    if (!hidKeyboard || !foundEndpoint || _intrMps == 0) {
        return false;
    }

    /* Select configuration 1. */
    if (!control(0x00, 0x09, 1, 0, 0, nullptr)) {
        return false;
    }

    /* Use the 8 byte boot keyboard report and send on change only. */
    if (!control(0x21, 0x0B, 0, 0, 0, nullptr)) { /* SET_PROTOCOL */
        return false;
    }
    if (!control(0x21, 0x0A, 0, 0, 0, nullptr)) { /* SET_IDLE */
        return false;
    }
    return true;
}

bool UsbKeyboard::control(uint8_t requestType, uint8_t request,
                          uint16_t value, uint16_t index, uint16_t length,
                          uint8_t* data)
{
    /* Setup packet in the first 8 bytes of the DMA buffer. */
    _dma[0] = requestType;
    _dma[1] = request;
    _dma[2] = static_cast<uint8_t>(value & 0xFF);
    _dma[3] = static_cast<uint8_t>(value >> 8);
    _dma[4] = static_cast<uint8_t>(index & 0xFF);
    _dma[5] = static_cast<uint8_t>(index >> 8);
    _dma[6] = static_cast<uint8_t>(length & 0xFF);
    _dma[7] = static_cast<uint8_t>(length >> 8);

    uint32_t hcint = 0;
    int actual = 0;
    if (!transfer(0, EPTYPE_CONTROL, false, 3, 8, _ep0Mps, 100000,
                  hcint, actual)) {
        return false;
    }
    if ((hcint & HCINT_ERRORS) || !(hcint & HCINT_XFERCOMPL)) {
        return false;
    }

    const bool deviceToHost = (requestType & 0x80) != 0;

    if (length > 0) {
        uint16_t done = 0;
        while (done < length) {
            uint16_t chunk = static_cast<uint16_t>(length - done);
            if (chunk > _ep0Mps) {
                chunk = _ep0Mps;
            }

            if (!deviceToHost) {
                for (uint16_t i = 0; i < chunk; ++i) {
                    _dma[i] = data[done + i];
                }
            }

            if (!transfer(0, EPTYPE_CONTROL, deviceToHost, 0, chunk,
                          _ep0Mps, 100000, hcint, actual)) {
                return false;
            }
            if ((hcint & HCINT_ERRORS) || !(hcint & HCINT_XFERCOMPL)) {
                return false;
            }
            if (actual <= 0) {
                return false;
            }

            if (deviceToHost) {
                for (int i = 0; i < actual; ++i) {
                    data[done + i] = _dma[i];
                }
            }
            done = static_cast<uint16_t>(done + actual);
            if (actual < chunk) {
                break; /* short packet terminates the data stage */
            }
        }
    }

    /* Status stage: opposite direction, zero length. */
    if (!transfer(0, EPTYPE_CONTROL, !deviceToHost, 0, 0, _ep0Mps,
                  100000, hcint, actual)) {
        return false;
    }
    if ((hcint & HCINT_ERRORS) || !(hcint & HCINT_XFERCOMPL)) {
        return false;
    }
    return true;
}

bool UsbKeyboard::transfer(uint8_t ep, uint8_t type, bool in, uint8_t pid,
                           uint32_t length, uint16_t mps, uint32_t timeoutUs,
                           uint32_t& hcint, int& actual)
{
    hcint = 0;
    actual = 0;

    /* Make sure a channel left over from a timeout is halted first. */
    uint32_t old = usbRead(HCCHAR0);
    if (old & HCCHAR_CHENA) {
        usbWrite(HCCHAR0, old | HCCHAR_CHDIS);
    }

    usbWrite(HCINT0, 0xFFFFFFFF);
    usbWrite(HCINTMSK0, 0);
    usbWrite(HCSPLT0, 0);
    usbWrite(HCDMA0,
             static_cast<uint32_t>(reinterpret_cast<uintptr_t>(_dma)));
    usbWrite(HCTSIZ0, (static_cast<uint32_t>(pid & 3u) << 29)
                      | HCTSIZ_PKTCNT_ONE
                      | (length & HCTSIZ_XFER_MASK));

    const uint32_t hcchar = HCCHAR_CHENA
        | (static_cast<uint32_t>(_address) << HCCHAR_DEVADDR_SHIFT)
        | (static_cast<uint32_t>(type) << HCCHAR_EPTYPE_SHIFT)
        | (in ? HCCHAR_EPDIR : 0)
        | (static_cast<uint32_t>(ep) << HCCHAR_EPNUM_SHIFT)
        | (static_cast<uint32_t>(mps) & HCCHAR_MPS_MASK);
    usbWrite(HCCHAR0, hcchar);

    const unsigned int start = PIT::me()->counter();
    for (;;) {
        hcint = usbRead(HCINT0);
        if (hcint & HCINT_CHHLTD) {
            break;
        }
        if (PIT::me()->counter() - start >= timeoutUs) {
            /* Halt the channel so the next transfer can start cleanly. */
            const uint32_t current = usbRead(HCCHAR0);
            if (current & HCCHAR_CHENA) {
                usbWrite(HCCHAR0, current | HCCHAR_CHDIS);
            }
            usbWrite(HCINT0, 0xFFFFFFFF);
            hcint = 0;
            return false;
        }
    }

    const uint32_t remaining = usbRead(HCTSIZ0) & HCTSIZ_XFER_MASK;
    if (remaining <= length) {
        actual = static_cast<int>(length - remaining);
    }
    usbWrite(HCINT0, hcint);
    return true;
}

bool UsbKeyboard::interruptIn()
{
    uint32_t hcint = 0;
    int actual = 0;
    if (!transfer(_epNum, EPTYPE_INTERRUPT, true, 0, 8, _intrMps,
                  5000, hcint, actual)) {
        return false;
    }
    if ((hcint & HCINT_ERRORS) || !(hcint & HCINT_XFERCOMPL)) {
        return false; /* NAK: no key event pending */
    }
    if (actual <= 0) {
        return false;
    }

    uint8_t report[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    for (int i = 0; i < 8 && i < actual; ++i) {
        report[i] = _dma[i];
    }
    processReport(report);
    return true;
}

void UsbKeyboard::poll()
{
    if (!_ready) {
        return;
    }
    const unsigned long now = OS::systime;
    if (now == _lastPoll) {
        return;
    }
    _lastPoll = now;

    /*
     * QEMU's USB keyboard queues one report per key down/up event. Drain
     * the queue in one go so a quick key press is not first seen as down
     * and only ten milliseconds later as released, while still stopping
     * at the first NAK.
     */
    for (int i = 0; i < 16; ++i) {
        if (!interruptIn()) {
            break;
        }
    }
}

void UsbKeyboard::processReport(const uint8_t* report)
{
    const uint8_t modifiers = report[0];
    uint8_t keys[6];
    for (int i = 0; i < 6; ++i) {
        keys[i] = report[2 + i];
    }

    for (int i = 0; i < 6; ++i) {
        const uint8_t code = keys[i];
        if (code == 0 || code == 1 || code == 2 || code == 3) {
            continue; /* empty slot or rollover/error code */
        }
        bool held = false;
        for (int j = 0; j < 6; ++j) {
            if (_lastKeys[j] == code) {
                held = true;
                break;
            }
        }
        if (!held) {
            keyPressed(code, modifiers);
        }
    }

    for (int i = 0; i < 6; ++i) {
        _lastKeys[i] = keys[i];
    }
}

void UsbKeyboard::keyPressed(uint8_t code, uint8_t modifiers)
{
    const bool shift = (modifiers & 0x22) != 0; /* left or right shift */
    const bool ctrl  = (modifiers & 0x11) != 0;
    const bool alt   = (modifiers & 0x44) != 0;

    if (code == 0x39) { /* Caps Lock */
        _capsLock = !_capsLock;
        return;
    }
    if (alt) {
        return; /* no Alt shortcuts in this shell */
    }

    if (ctrl) {
        if (code >= 0x04 && code <= 0x1D) {
            /* Ctrl+A..Z -> 0x01..0x1A, including ctrl+L and ctrl+O. */
            push(static_cast<uint8_t>(code - 0x04 + 1));
        } else if (code == 0x2C) {
            push(0x00); /* Ctrl+Space: CTRL sticky in the C64 */
        } else if (code == 0x23) {
            push(0x1E); /* Ctrl+6: RESTORE in the C64 */
        }
        return;
    }

    switch (code) {
    case 0x28: push('\r'); return;            /* Enter */
    case 0x29: push(0x1B); return;            /* Escape */
    case 0x2A: push(0x7F); return;            /* Backspace */
    case 0x2B: return;                        /* no tab on the C64 */
    case 0x3A: pushSequence("\x1b[11~", 5); return; /* F1 */
    case 0x3B: pushSequence("\x1b[12~", 5); return; /* F2 */
    case 0x3C: pushSequence("\x1b[13~", 5); return; /* F3 */
    case 0x3D: pushSequence("\x1b[14~", 5); return; /* F4 */
    case 0x3E: pushSequence("\x1b[15~", 5); return; /* F5 */
    case 0x3F: pushSequence("\x1b[16~", 5); return; /* F6 */
    case 0x40: pushSequence("\x1b[17~", 5); return; /* F7 */
    case 0x41: pushSequence("\x1b[18~", 5); return; /* F8 */
    case 0x49: pushSequence("\x1b[2~", 4); return;  /* Insert */
    case 0x4A: pushSequence("\x1b[H", 3); return;   /* Home */
    case 0x4B: pushSequence("\x1b[5~", 4); return;  /* Page Up */
    case 0x4C: pushSequence("\x1b[3~", 4); return;  /* Delete */
    case 0x4E: pushSequence("\x1b[6~", 4); return;  /* Page Down */
    case 0x4F: pushSequence("\x1b[C", 3); return;   /* Right */
    case 0x50: pushSequence("\x1b[D", 3); return;   /* Left */
    case 0x51: pushSequence("\x1b[B", 3); return;   /* Down */
    case 0x52: pushSequence("\x1b[A", 3); return;   /* Up */
    case 0x58: push('\r'); return;                  /* keypad Enter */
    default:
        break;
    }

    if (code >= 0x04 && code <= 0x1D) {
        const char lower = static_cast<char>('a' + (code - 0x04));
        const bool upper = shift != _capsLock;
        push(static_cast<uint8_t>(upper ? lower - 'a' + 'A' : lower));
        return;
    }

    for (const CharBinding& binding : CHAR_BINDINGS) {
        if (binding.code == code) {
            push(static_cast<uint8_t>(shift ? binding.shifted
                                            : binding.plain));
            return;
        }
    }
}

void UsbKeyboard::push(uint8_t ch)
{
    const uint8_t next = static_cast<uint8_t>((_tail + 1) & 31);
    if (next == _head) {
        return; /* queue full: drop the newest character */
    }
    _queue[_tail] = ch;
    _tail = next;
}

void UsbKeyboard::pushSequence(const char* seq, int len)
{
    for (int i = 0; i < len; ++i) {
        push(static_cast<uint8_t>(seq[i]));
    }
}

unsigned char UsbKeyboard::read()
{
    if (_head == _tail) {
        return 0;
    }
    const unsigned char ch = _queue[_head];
    _head = static_cast<uint8_t>((_head + 1) & 31);
    return ch;
}
