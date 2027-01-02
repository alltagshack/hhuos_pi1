#include "UsbKeyboard.hpp"

#include "OS.hpp"
#include "devices/GpuMbox.hpp"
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

/*
 * The DWC2 DMA master sees the BCM2835 system bus, not the ARM physical
 * address space: RAM is mapped at 0x40000000 on that bus (the device
 * tree's dma-ranges: child 0x40000000 -> parent 0x00000000). QEMU maps
 * the same RAM at both addresses, so the offset works there as well.
 */
constexpr uint32_t USB_DMA_BUS_OFFSET = 0x40000000;
constexpr uint32_t MAX_CONFIG_DESC = 256;

enum Reg : uint32_t {
    GOTGCTL   = 0x000,
    GOTGINT   = 0x004,
    GAHBCFG   = 0x008,
    GUSBCFG   = 0x00C,
    GRSTCTL   = 0x010,
    GINTSTS   = 0x014,
    GINTMSK   = 0x018,
    GRXFSIZ   = 0x024,
    GNPTXFSIZ = 0x028,
    GSNPSID   = 0x040,
    GHWCFG2   = 0x048,
    GHWCFG3   = 0x04C,
    GHWCFG4   = 0x050,
    HPTXFSIZ  = 0x100,
    HCFG      = 0x400,
    HFIR      = 0x404,
    HFNUM     = 0x408,
    HAINTMSK  = 0x418,
    HPRT0     = 0x440,
    HCCHAR0   = 0x500,
    HCSPLT0   = 0x504,
    HCINT0    = 0x508,
    HCINTMSK0 = 0x50C,
    HCTSIZ0   = 0x510,
    HCDMA0    = 0x514,
    PCGCTL    = 0xE00
};

constexpr uint32_t GUSBCFG_FORCE_HOST = 1u << 29;
constexpr uint32_t GUSBCFG_FORCE_DEV  = 1u << 30;
constexpr uint32_t GUSBCFG_TOUTCAL_MASK = 0x7u;
constexpr uint32_t GUSBCFG_PHYSEL     = 1u << 6;
constexpr uint32_t GUSBCFG_ULPI_UTMI_SEL = 1u << 4;
constexpr uint32_t GUSBCFG_PHYIF16    = 1u << 3;
constexpr uint32_t GUSBCFG_DDRSEL     = 1u << 2;
constexpr uint32_t GUSBCFG_HNPCAP     = 1u << 9;
constexpr uint32_t GUSBCFG_SRPCAP     = 1u << 8;
constexpr uint32_t GUSBCFG_ULPI_EXT_VBUS_DRV = 1u << 20;
constexpr uint32_t GUSBCFG_TERM_SEL_DL_PULSE = 1u << 22;

constexpr uint32_t GRSTCTL_CSFTRST = 1u << 0;
constexpr uint32_t GRSTCTL_FRMCNTRRST = 1u << 2;
constexpr uint32_t GRSTCTL_RXFLSH  = 1u << 4;
constexpr uint32_t GRSTCTL_TXFLSH  = 1u << 5;
constexpr uint32_t GRSTCTL_TXFNUM_ALL = 0x10u << 6;
constexpr uint32_t GRSTCTL_AHBIDLE = 1u << 31;

constexpr uint32_t GINTSTS_CURMODE_HOST = 1u << 0;

constexpr uint32_t GAHBCFG_DMA_EN  = 1u << 5;
constexpr uint32_t GAHBCFG_WAIT_AXI_WRITES = 1u << 4; /* BCM2835 */
constexpr uint32_t GAHBCFG_MAX_AXI_BURST_MASK = 3u << 1; /* BCM2835 */

constexpr uint32_t HCFG_CLKSEL_MASK   = 0x3u;
constexpr uint32_t HCFG_CLKSEL_48MHZ  = 0x1u;

constexpr uint32_t HPRT0_SPD_MASK   = 0x3u << 17;
constexpr uint32_t HPRT0_SPD_SHIFT  = 17;
constexpr uint32_t HPRT0_PWR        = 1u << 12;
constexpr uint32_t HPRT0_RST        = 1u << 8;
constexpr uint32_t HPRT0_ENA        = 1u << 2;
constexpr uint32_t HPRT0_CONNSTS    = 1u << 0;
constexpr uint32_t HPRT0_DEFAULT_MASK =
      (1u << 1)  /* CONNDET */
    | (1u << 2)  /* ENA */
    | (1u << 3)  /* ENACHG */
    | (1u << 5); /* OVRCURRCHG */

constexpr uint32_t HCCHAR_CHENA     = 1u << 31;
constexpr uint32_t HCCHAR_CHDIS     = 1u << 30;
constexpr uint32_t HCCHAR_ODDFRM    = 1u << 29;
constexpr uint32_t HCCHAR_DEVADDR_SHIFT = 22;
constexpr uint32_t HCCHAR_MULTICNT_SHIFT = 20;
constexpr uint32_t HCCHAR_EPTYPE_SHIFT  = 18;
constexpr uint32_t HCCHAR_LSPDDEV   = 1u << 17;
constexpr uint32_t HCCHAR_EPDIR     = 1u << 15;
constexpr uint32_t HCCHAR_EPNUM_SHIFT   = 11;
constexpr uint32_t HCCHAR_MPS_MASK  = 0x7FFu;

constexpr uint32_t HCSPLT_SPLTENA   = 1u << 31;
constexpr uint32_t HCSPLT_COMPSPLT  = 1u << 16;
constexpr uint32_t HCSPLT_XACTPOS_ALL = 3u << 14;
constexpr uint32_t HCSPLT_HUBADDR_SHIFT = 7;
constexpr uint32_t HCSPLT_PRTADDR_MASK  = 0x7Fu;

constexpr uint32_t EPTYPE_CONTROL   = 0;
constexpr uint32_t EPTYPE_INTERRUPT = 3;

constexpr uint32_t HCINT_XFERCOMPL  = 1u << 0;
constexpr uint32_t HCINT_CHHLTD     = 1u << 1;
constexpr uint32_t HCINT_ERRORS     =
      (1u << 2)  /* AHBERR */
    | (1u << 3)  /* STALL */
    | (1u << 7)  /* XACTERR */
    | (1u << 8)  /* BBLERR */
    | (1u << 9)  /* FRMOVRUN */
    | (1u << 10) /* DATATGLERR */
    | (1u << 11) /* BNA */
    | (1u << 12) /* XCS_XACT */
    | (1u << 13) /* FRM_LIST_ROLL */;

constexpr uint32_t HCINT_NAK         = 1u << 4;
constexpr uint32_t HCINT_ACK         = 1u << 5;
constexpr uint32_t HCINT_NYET        = 1u << 6;

constexpr uint32_t HCTSIZ_PKTCNT_ONE = 1u << 19;
constexpr uint32_t HCTSIZ_XFER_MASK  = 0x7FFFFu;

/* USB hub class requests and port status bits (USB 2.0 chapter 11). */
constexpr uint8_t HUB_PORT_RESET         = 4;
constexpr uint8_t HUB_PORT_POWER         = 8;
constexpr uint8_t HUB_PORT_C_CONNECTION  = 16;
constexpr uint8_t HUB_PORT_C_ENABLE      = 17;
constexpr uint8_t HUB_PORT_C_RESET       = 20;

constexpr uint16_t HUB_STAT_CONNECTION   = 1u << 0;
constexpr uint16_t HUB_STAT_ENABLE       = 1u << 1;
constexpr uint16_t HUB_STAT_LOW_SPEED    = 1u << 9;
constexpr uint16_t HUB_STAT_HIGH_SPEED   = 1u << 10;

inline uint32_t usbRead(Reg reg)
{
    return Peripherals::read32(USB_BASE + reg);
}

inline void usbWrite(Reg reg, uint32_t value)
{
    Peripherals::write32(USB_BASE + reg, value);
}

/* Mailbox property calls for the BCM2835 USB HCD power domain. */
bool mailboxCall(uint32_t timeoutMs)
{
    using namespace GpuMbox;

    /* Discard stale responses from earlier mailbox users (e.g. UART). */
    for (int i = 0; i < 16
            && (Peripherals::read32(ADDR::STATUS) & FLAG::EMPTY) == 0; ++i) {
        (void)Peripherals::read32(ADDR::READ);
    }

    unsigned int start = PIT::me()->counter();
    while (Peripherals::read32(ADDR::STATUS) & FLAG::FULL) {
        if (PIT::me()->counter() - start >= 1000000) {
            return false;
        }
    }

    const uint32_t reqBuffer =
        (reinterpret_cast<uint32_t>(_callBuffer) & ~0xFu)
        | (CHANNEL::PROP & 0xFu);
    Peripherals::write32(ADDR::WRITE, reqBuffer);

    start = PIT::me()->counter();
    while (PIT::me()->counter() - start < timeoutMs * 1000u) {
        if ((Peripherals::read32(ADDR::STATUS) & FLAG::EMPTY) != 0) {
            continue;
        }
        const uint32_t reply = Peripherals::read32(ADDR::READ);
        if (reply == reqBuffer) {
            return _callBuffer[1] == FLAG::RESPONSE;
        }
    }
    return false;
}

uint32_t queryUsbPowerState(bool& ok)
{
    GpuMbox::_callBuffer[0] = 8 * 4;
    GpuMbox::_callBuffer[1] = GpuMbox::FLAG::REQUEST;
    GpuMbox::_callBuffer[2] = 0x00020001; /* GET_POWER_STATE */
    GpuMbox::_callBuffer[3] = 8;
    GpuMbox::_callBuffer[4] = 8;
    GpuMbox::_callBuffer[5] = 3; /* DEVICE_ID_USB_HCD */
    GpuMbox::_callBuffer[6] = 0xDEADBEEF;
    GpuMbox::_callBuffer[7] = GpuMbox::TAG::LAST;
    ok = mailboxCall(1000);
    return GpuMbox::_callBuffer[6];
}

uint32_t setUsbPowerState(uint32_t state, bool& ok)
{
    GpuMbox::_callBuffer[0] = 8 * 4;
    GpuMbox::_callBuffer[1] = GpuMbox::FLAG::REQUEST;
    GpuMbox::_callBuffer[2] = GpuMbox::TAG::SETPOWER;
    GpuMbox::_callBuffer[3] = 8;
    GpuMbox::_callBuffer[4] = 8;
    GpuMbox::_callBuffer[5] = 3; /* DEVICE_ID_USB_HCD */
    GpuMbox::_callBuffer[6] = state;
    GpuMbox::_callBuffer[7] = GpuMbox::TAG::LAST;
    ok = mailboxCall(1000);
    return GpuMbox::_callBuffer[6];
}

bool powerStateIsOn(uint32_t state)
{
    return (state & 1u) != 0 && (state & 2u) == 0;
}

/* USB HID usage codes that can be translated to a character. */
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
    _info = Info();
    _info.initialized = true;

    /*
     * Power on the USB HCD power domain before touching the PHY.
     * Without this the controller registers are accessible on a Pi1
     * but the PHY does not run and host channels never complete.
     */
    _info.powerBefore = queryUsbPowerState(_info.powerQueryBeforeOk);
    _info.usbPowerOk = _info.powerQueryBeforeOk
        && powerStateIsOn(_info.powerBefore);
    for (int attempt = 0; attempt < 3 && !_info.usbPowerOk; ++attempt) {
        _info.powerSetResult = setUsbPowerState(3, _info.powerCallOk);
        if (_info.powerCallOk && powerStateIsOn(_info.powerSetResult)) {
            _info.usbPowerOk = true;
            break;
        }
        _info.powerAfter = queryUsbPowerState(_info.powerQueryAfterOk);
        if (_info.powerQueryAfterOk
                && powerStateIsOn(_info.powerAfter)) {
            _info.usbPowerOk = true;
            break;
        }
        PIT::me()->delay(50);
    }

    /* Disable global interrupts while the core is configured. */
    uint32_t ahbcfg = usbRead(GAHBCFG);
    usbWrite(GAHBCFG, ahbcfg & ~1u);

    uint32_t gusbcfg = usbRead(GUSBCFG);
    gusbcfg &= ~(GUSBCFG_ULPI_EXT_VBUS_DRV | GUSBCFG_TERM_SEL_DL_PULSE);
    usbWrite(GUSBCFG, gusbcfg);

    /* Core soft reset; wait for AHB idle and let the PHY settle. */
    while (!(usbRead(GRSTCTL) & GRSTCTL_AHBIDLE)) {
    }
    usbWrite(GRSTCTL, GRSTCTL_CSFTRST);
    while (usbRead(GRSTCTL) & GRSTCTL_CSFTRST) {
    }
    PIT::me()->delay(100);
    _info.coreGusbcfg = usbRead(GUSBCFG);
    _info.coreGahbcfg = usbRead(GAHBCFG);
    _info.coreHcfg = usbRead(HCFG);
    _info.coreGintsts = usbRead(GINTSTS);

    /* Select the high-speed UTMI+ PHY, 8 bit wide (BCM2835). */
    const uint32_t hwcfg2 = usbRead(GHWCFG2);
    const uint32_t hsPhyType = (hwcfg2 >> 6) & 0x3u;
    gusbcfg = usbRead(GUSBCFG);
    gusbcfg &= ~(GUSBCFG_HNPCAP | GUSBCFG_SRPCAP);
    if (hsPhyType == 2) {
        gusbcfg |= GUSBCFG_ULPI_UTMI_SEL;
        gusbcfg &= ~(GUSBCFG_PHYIF16 | GUSBCFG_DDRSEL);
    } else {
        gusbcfg &= ~(GUSBCFG_ULPI_UTMI_SEL | GUSBCFG_PHYIF16);
    }
    usbWrite(GUSBCFG, gusbcfg);

    /*
     * BCM2835 quirk: bits 2:1 are the maximum AXI burst length and
     * bit 4 asks the core to wait for AXI writes. Linux and Circle
     * both program 0x10 here; together with DMA enable this is 0x30.
     */
    ahbcfg = usbRead(GAHBCFG);
    ahbcfg &= ~GAHBCFG_MAX_AXI_BURST_MASK;
    ahbcfg |= GAHBCFG_DMA_EN | GAHBCFG_WAIT_AXI_WRITES;
    usbWrite(GAHBCFG, ahbcfg);

    /*
     * On the Pi1 the ID pin already selects host mode. After the soft
     * reset wait for the debounce; only force host mode if it is still
     * needed (for example in QEMU, which reports a B-device ID pin).
     */
    bool hostMode = false;
    unsigned int hostWait = PIT::me()->counter();
    while (true) {
        if (usbRead(GINTSTS) & GINTSTS_CURMODE_HOST) {
            hostMode = true;
            break;
        }
        if (PIT::me()->counter() - hostWait >= 100000) {
            break;
        }
    }
    if (!hostMode) {
        usbWrite(GUSBCFG, (usbRead(GUSBCFG) & ~GUSBCFG_FORCE_DEV)
                          | GUSBCFG_FORCE_HOST | GUSBCFG_TOUTCAL_MASK);
        hostWait = PIT::me()->counter();
        while (!(usbRead(GINTSTS) & GINTSTS_CURMODE_HOST)) {
            if (PIT::me()->counter() - hostWait >= 100000) {
                _info.error = "host mode failed";
                OS::serial->write("usb: host mode failed\n");
                return false;
            }
        }
    }
    /* Calibrate the HS/FS timeout to the maximum value. */
    usbWrite(GUSBCFG, usbRead(GUSBCFG) | GUSBCFG_TOUTCAL_MASK);

    usbWrite(GINTMSK, 0);
    usbWrite(HAINTMSK, 0);
    usbWrite(GINTSTS, 0xFFFFFFFF);
    usbWrite(GOTGINT, 0xFFFFFFFF);

    usbWrite(PCGCTL, 0); /* restart the PHY clock */
    /* Linux picks 48 MHz only for a full-speed PHY, else 30/60 MHz. */
    usbWrite(HCFG, (usbRead(HCFG) & ~HCFG_CLKSEL_MASK));

    /* Host FIFO partition as used by the BCM2835 Linux DWC2 glue. */
    constexpr uint32_t rxFifo = 774;
    constexpr uint32_t nperioFifo = 256;
    constexpr uint32_t perioFifo = 256;
    usbWrite(GRXFSIZ, rxFifo);
    usbWrite(GNPTXFSIZ, (nperioFifo << 16) | rxFifo);
    usbWrite(HPTXFSIZ, (perioFifo << 16) | (rxFifo + nperioFifo));

    /* Flush all TX and the RX FIFO like Circle's host init. */
    while (!(usbRead(GRSTCTL) & GRSTCTL_AHBIDLE)) {
    }
    usbWrite(GRSTCTL, GRSTCTL_TXFLSH | GRSTCTL_TXFNUM_ALL);
    while (usbRead(GRSTCTL) & GRSTCTL_TXFLSH) {
    }
    while (!(usbRead(GRSTCTL) & GRSTCTL_AHBIDLE)) {
    }
    usbWrite(GRSTCTL, GRSTCTL_RXFLSH);
    while (usbRead(GRSTCTL) & GRSTCTL_RXFLSH) {
    }

    /* Turn on VBUS and wait for a device to appear. */
    uint32_t port = usbRead(HPRT0);
    port &= ~HPRT0_DEFAULT_MASK;
    if (!(port & HPRT0_PWR)) {
        port |= HPRT0_PWR;
        usbWrite(HPRT0, port);
    }
    for (int i = 0; i < 51; ++i) {
        port = usbRead(HPRT0);
        if (port & HPRT0_CONNSTS) {
            break;
        }
        PIT::me()->delay(10);
    }
    _info.hprt0 = port;
    if (!(port & HPRT0_CONNSTS)) {
        _info.error = "no device on root port";
        return false;
    }

    /* USB 2.0: let the connection settle, then reset for 50 ms. */
    PIT::me()->delay(100);
    port = usbRead(HPRT0);
    port &= ~HPRT0_DEFAULT_MASK;
    port |= HPRT0_PWR | HPRT0_RST;
    usbWrite(HPRT0, port);
    PIT::me()->delay(50);
    port = usbRead(HPRT0);
    port &= ~HPRT0_DEFAULT_MASK;
    port &= ~HPRT0_RST;
    port |= HPRT0_PWR;
    usbWrite(HPRT0, port);
    PIT::me()->delay(20);

    port = usbRead(HPRT0);
    _info.hprt0 = port;
    if (!(port & HPRT0_ENA)) {
        _info.error = "root port enable failed";
        OS::serial->write("usb: port enable failed\n");
        return false;
    }

    const uint8_t rootSpeed =
        static_cast<uint8_t>((port & HPRT0_SPD_MASK) >> HPRT0_SPD_SHIFT);
    _rootHighSpeed = (rootSpeed == 0);
    _info.rootSpeed = rootSpeed;
    _info.setupGusbcfg = usbRead(GUSBCFG);
    _info.setupGahbcfg = usbRead(GAHBCFG);
    _info.setupHcfg = usbRead(HCFG);
    _info.setupHprt0 = usbRead(HPRT0);
    _info.setupGintsts = usbRead(GINTSTS);

    _target = Target();
    _target.address = 0;
    _target.speed = rootSpeed;
    _target.ep0Mps = (rootSpeed == 0) ? 64 : 8;

    uint8_t descriptor[18];
    if (!readDeviceDescriptor(descriptor)) {
        _info.error = "device descriptor failed";
        OS::serial->write("usb: device descriptor failed\n");
        return false;
    }
    _info.rootClass = descriptor[4];
    _info.rootVendor = static_cast<uint16_t>(descriptor[8]
                       | (static_cast<uint16_t>(descriptor[9]) << 8));
    _info.rootProduct = static_cast<uint16_t>(descriptor[10]
                        | (static_cast<uint16_t>(descriptor[11]) << 8));

    bool found;
    if (descriptor[4] == 9) {
        /* The root device is a hub (built into the Pi1 / QEMU). */
        _info.rootKind = HUB;
        found = enumerateHub();
    } else {
        /* Keyboard directly on the root port (e.g. Pi Zero). */
        _info.rootKind = OTHER;
        if (!setAddress(1)) {
            _info.error = "set address failed";
            OS::serial->write("usb: set address failed\n");
            return false;
        }
        _info.rootAddress = _target.address;
        found = configureKeyboard();
        if (found) {
            _info.rootKind = KEYBOARD;
        } else {
            _info.error = "not a boot HID keyboard";
        }
    }

    if (!found) {
        if (_info.error == nullptr) {
            _info.error = "keyboard enumeration failed";
        }
        OS::serial->write("usb: keyboard enumeration failed\n");
        return false;
    }

    _ready = true;
    _info.ready = true;
    _info.error = nullptr;
    _lastPoll = OS::systime;
    OS::serial->write("usb: keyboard ready\n");
    return true;
}

bool UsbKeyboard::readDeviceDescriptor(uint8_t* desc)
{
    uint8_t first[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    if (!control(0x80, 0x06, 0x0100, 0, 8, first)) {
        return false;
    }
    if (first[1] != 1) {
        return false;
    }
    const uint8_t mps = first[7];
    if (mps == 8 || mps == 16 || mps == 32 || mps == 64) {
        _target.ep0Mps = mps;
    }

    for (int i = 0; i < 18; ++i) {
        desc[i] = 0;
    }
    if (!control(0x80, 0x06, 0x0100, 0, 18, desc)) {
        return false;
    }
    return desc[1] == 1 && desc[0] >= 18;
}

bool UsbKeyboard::readConfigDescriptor(uint8_t* config, uint32_t& total)
{
    uint8_t header[9] = {0, 0, 0, 0, 0, 0, 0, 0, 0};
    if (!control(0x80, 0x06, 0x0200, 0, 9, header)) {
        return false;
    }
    if (header[1] != 2) {
        return false;
    }
    total = static_cast<uint32_t>(header[2])
          | (static_cast<uint32_t>(header[3]) << 8);
    _configTotal = static_cast<uint16_t>(total);
    if (total < 9 || total > MAX_CONFIG_DESC) {
        return false;
    }
    for (uint32_t i = 0; i < total; ++i) {
        config[i] = 0;
    }
    if (!control(0x80, 0x06, 0x0200, 0, static_cast<uint16_t>(total),
                 config)) {
        return false;
    }
    return true;
}

bool UsbKeyboard::setAddress(uint8_t address)
{
    if (!control(0x00, 0x05, address, 0, 0, nullptr)) {
        return false;
    }
    _target.address = address;
    return true;
}

bool UsbKeyboard::configureKeyboard()
{
    _configTotal = 0;
    _configError = nullptr;

    uint8_t config[MAX_CONFIG_DESC];
    uint32_t total = 0;
    if (!readConfigDescriptor(config, total)) {
        _configError = "config descriptor failed";
        return false;
    }

    bool hidKeyboard = false;
    bool keyboardInterface = false;
    bool foundEndpoint = false;
    uint8_t ep = 0;
    uint8_t iface = 0;
    uint16_t mps = 0;
    uint8_t interfaceClass = 0;
    uint32_t offset = 0;
    while (offset + 2 <= total) {
        const uint8_t length = config[offset];
        const uint8_t type = config[offset + 1];
        if (length < 2 || offset + length > total) {
            break;
        }
        if (type == 4 && length >= 9) {
            interfaceClass = config[offset + 5];
            /* bInterfaceClass=3 (HID), subclass=1 (boot), protocol=1 */
            keyboardInterface = (interfaceClass == 3
                    && config[offset + 6] == 1 && config[offset + 7] == 1);
            if (keyboardInterface) {
                hidKeyboard = true;
                iface = config[offset + 2];
            }
        } else if (type == 5 && length >= 7 && keyboardInterface
                && !foundEndpoint) {
            const uint8_t address = config[offset + 2];
            const uint8_t attributes = config[offset + 3];
            if ((address & 0x80) && (attributes & 0x3) == 3) {
                ep = address & 0x0F;
                mps = static_cast<uint16_t>(config[offset + 4]
                      | (static_cast<uint16_t>(config[offset + 5]) << 8));
                mps &= HCCHAR_MPS_MASK;
                foundEndpoint = true;
            }
        }
        offset += length;
    }
    if (!hidKeyboard) {
        _configError = "no boot keyboard interface";
        return false;
    }
    if (!foundEndpoint || mps == 0) {
        _configError = "no keyboard interrupt endpoint";
        return false;
    }

    /* Select configuration 1. */
    if (!control(0x00, 0x09, 1, 0, 0, nullptr)) {
        _configError = "set configuration failed";
        return false;
    }
    /* Use the 8 byte boot keyboard report and send on change only. */
    if (!control(0x21, 0x0B, 0, iface, 0, nullptr)) { /* SET_PROTOCOL */
        _configError = "set protocol failed";
        return false;
    }
    if (!control(0x21, 0x0A, 0, iface, 0, nullptr)) { /* SET_IDLE */
        _configError = "set idle failed";
        return false;
    }

    _epNum = ep;
    _ifaceNum = iface;
    _intrMps = mps;
    _intrPid = 0;
    _info.keyboardAddress = _target.address;
    _info.keyboardInterface = iface;
    _info.keyboardEndpoint = ep;
    _info.keyboardMps = mps;
    _info.keyboardSpeed = _target.speed;
    _info.keyboardSplit = _target.split;
    _info.keyboardHubAddress = _target.split ? _target.hubAddress : 0;
    _info.keyboardHubPort = _target.split ? _target.hubPort : 0;
    return true;
}

bool UsbKeyboard::getPortStatus(uint8_t port, uint16_t& status)
{
    uint8_t data[4] = {0, 0, 0, 0};
    if (!control(0xA3, 0x00, 0, port, 4, data)) {
        return false;
    }
    status = static_cast<uint16_t>(data[0]
             | (static_cast<uint16_t>(data[1]) << 8));
    return true;
}

bool UsbKeyboard::setPortFeature(uint8_t port, uint8_t feature)
{
    return control(0x23, 0x03, feature, port, 0, nullptr);
}

bool UsbKeyboard::clearPortFeature(uint8_t port, uint8_t feature)
{
    return control(0x23, 0x01, feature, port, 0, nullptr);
}

bool UsbKeyboard::enumerateHub()
{
    /* Give the hub an address, then read its configuration. */
    if (!setAddress(1)) {
        _info.error = "hub set address failed";
        return false;
    }
    _info.rootAddress = _target.address;
    const Target hub = _target;

    uint8_t config[MAX_CONFIG_DESC];
    uint32_t total = 0;
    if (!readConfigDescriptor(config, total)) {
        _info.error = "hub configuration descriptor failed";
        return false;
    }
    if (!control(0x00, 0x09, 1, 0, 0, nullptr)) { /* SET_CONFIGURATION */
        _info.error = "hub set configuration failed";
        return false;
    }

    /* Hub descriptor: byte 2 is bNbrPorts. */
    uint8_t hubDesc[16] = {0};
    if (!control(0xA0, 0x06, 0x2900, 0, sizeof(hubDesc), hubDesc)) {
        _info.error = "hub descriptor failed";
        return false;
    }
    uint8_t ports = hubDesc[2];
    if (ports == 0) {
        _info.error = "hub reports no ports";
        return false;
    }
    if (ports > 15) {
        ports = 15;
    }
    _info.hubPorts = ports;
    for (uint8_t i = 0; i < ports; ++i) {
        _info.ports[i] = PortInfo();
    }

    /* Power all ports and wait for the hub's power-good delay. */
    for (uint8_t port = 1; port <= ports; ++port) {
        _target = hub;
        (void)setPortFeature(port, HUB_PORT_POWER);
    }
    unsigned int powerMs = static_cast<unsigned int>(hubDesc[5]) * 2;
    if (powerMs < 10) {
        powerMs = 10;
    }
    PIT::me()->delay(powerMs);

    uint8_t nextAddress = 2;
    for (uint8_t port = 1; port <= ports; ++port) {
        _target = hub;
        uint16_t status = 0;
        if (!getPortStatus(port, status)) {
            continue;
        }
        _info.ports[port - 1].status = status;
        if (!(status & HUB_STAT_CONNECTION)) {
            continue;
        }

        _target = hub;
        (void)clearPortFeature(port, HUB_PORT_C_CONNECTION);

        /* Reset the port; the hub enables it when the reset finishes. */
        _target = hub;
        if (!setPortFeature(port, HUB_PORT_RESET)) {
            continue;
        }

        bool enabled = false;
        uint16_t portStatus = 0;
        for (int tries = 0; tries < 50; ++tries) {
            PIT::me()->delay(10);
            _target = hub;
            if (!getPortStatus(port, portStatus)) {
                break;
            }
            if (portStatus & HUB_STAT_ENABLE) {
                enabled = true;
                break;
            }
        }
        _info.ports[port - 1].status = portStatus;
        if (!enabled) {
            _info.ports[port - 1].kind = UNKNOWN;
            continue;
        }

        _target = hub;
        (void)clearPortFeature(port, HUB_PORT_C_RESET);
        (void)clearPortFeature(port, HUB_PORT_C_ENABLE);
        (void)clearPortFeature(port, HUB_PORT_C_CONNECTION);

        uint8_t portSpeed = 1; /* full speed if neither bit is set */
        if (portStatus & HUB_STAT_LOW_SPEED) {
            portSpeed = 2;
        } else if (portStatus & HUB_STAT_HIGH_SPEED) {
            portSpeed = 0;
        }
        _info.ports[port - 1].speed = portSpeed;
        _info.ports[port - 1].kind = UNKNOWN;

        Target child;
        child.address = 0;
        child.ep0Mps = (portSpeed == 0) ? 64 : 8;
        child.speed = portSpeed;
        child.hubAddress = hub.address;
        child.hubPort = port;
        /*
         * A full/low-speed device behind a high-speed hub needs USB 2.0
         * split transactions. A full-speed hub (like QEMU's default one)
         * simply repeats the packets for its downstream devices.
         */
        child.split = _rootHighSpeed && (portSpeed != 0);
        _target = child;

        uint8_t childDesc[18];
        if (!readDeviceDescriptor(childDesc)) {
            continue;
        }
        PortInfo& portInfo = _info.ports[port - 1];
        portInfo.deviceClass = childDesc[4];
        portInfo.vendor = static_cast<uint16_t>(childDesc[8]
                           | (static_cast<uint16_t>(childDesc[9]) << 8));
        portInfo.product = static_cast<uint16_t>(childDesc[10]
                            | (static_cast<uint16_t>(childDesc[11]) << 8));
        portInfo.kind = (childDesc[4] == 9) ? HUB : OTHER;

        if (nextAddress > 127) {
            break;
        }
        const uint8_t assigned = nextAddress++;
        if (!setAddress(assigned)) {
            portInfo.kind = UNKNOWN;
            continue;
        }
        portInfo.address = assigned;

        /* USB hubs behind hubs are not needed for the built-in Pi1 hub. */
        if (childDesc[4] == 9) {
            continue;
        }
        if (configureKeyboard()) {
            portInfo.kind = KEYBOARD;
            return true;
        }
        portInfo.error = _configError;
        portInfo.configTotal = _configTotal;
        /* Some other device on this port: keep scanning the next port. */
    }
    if (_info.error == nullptr) {
        _info.error = "no boot HID keyboard behind hub";
    }
    return false;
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
    uint8_t pid = 3; /* SETUP */
    if (!transfer(0, EPTYPE_CONTROL, false, pid, 8, _target.ep0Mps, 100000,
                  hcint, actual)) {
        return false;
    }
    if ((hcint & HCINT_ERRORS) || !(hcint & HCINT_XFERCOMPL)) {
        return false;
    }

    const bool deviceToHost = (requestType & 0x80) != 0;

    if (length > 0) {
        uint16_t done = 0;
        uint8_t dataPid = 2; /* DATA1 starts the control data stage */
        while (done < length) {
            uint16_t chunk = static_cast<uint16_t>(length - done);
            if (chunk > _target.ep0Mps) {
                chunk = _target.ep0Mps;
            }

            if (!deviceToHost) {
                for (uint16_t i = 0; i < chunk; ++i) {
                    _dma[i] = data[done + i];
                }
            }

            if (!transfer(0, EPTYPE_CONTROL, deviceToHost, dataPid, chunk,
                          _target.ep0Mps, 100000, hcint, actual)) {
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

    /* Status stage: opposite direction, zero length, DATA1. */
    uint8_t statusPid = 2;
    if (!transfer(0, EPTYPE_CONTROL, !deviceToHost, statusPid, 0,
                  _target.ep0Mps, 100000, hcint, actual)) {
        return false;
    }
    if ((hcint & HCINT_ERRORS) || !(hcint & HCINT_XFERCOMPL)) {
        return false;
    }
    return true;
}

bool UsbKeyboard::channelAttempt(uint8_t ep, uint8_t type, bool in,
                                 uint8_t& pid, uint32_t length, uint16_t mps,
                                 bool completeSplit, uint32_t timeoutUs,
                                 uint32_t& hcint, int& actual)
{
    hcint = 0;
    actual = 0;

    /* Make sure a channel left over from a timeout is halted first. */
    uint32_t old = usbRead(HCCHAR0);
    if (old & HCCHAR_CHENA) {
        usbWrite(HCCHAR0, old | HCCHAR_CHDIS);
    }

    uint32_t hcsplt = 0;
    if (_target.split) {
        hcsplt = HCSPLT_SPLTENA | HCSPLT_XACTPOS_ALL;
        if (completeSplit) {
            hcsplt |= HCSPLT_COMPSPLT;
        }
        hcsplt |= static_cast<uint32_t>(_target.hubAddress)
                  << HCSPLT_HUBADDR_SHIFT;
        hcsplt |= static_cast<uint32_t>(_target.hubPort)
                  & HCSPLT_PRTADDR_MASK;
    }

    uint32_t mult = 1;
    if (_target.split && type == EPTYPE_INTERRUPT) {
        mult = 3; /* Linux uses 3 extra transactions for split interrupt */
    }

    uint32_t hcchar = HCCHAR_CHENA
        | (static_cast<uint32_t>(_target.address) << HCCHAR_DEVADDR_SHIFT)
        | (static_cast<uint32_t>(type) << HCCHAR_EPTYPE_SHIFT)
        | (in ? HCCHAR_EPDIR : 0)
        | (static_cast<uint32_t>(ep) << HCCHAR_EPNUM_SHIFT)
        | (static_cast<uint32_t>(mps) & HCCHAR_MPS_MASK)
        | ((mult & 3u) << HCCHAR_MULTICNT_SHIFT);
    if (_target.speed == 2) { /* low speed */
        hcchar |= HCCHAR_LSPDDEV;
    }
    if (_target.split && type == EPTYPE_INTERRUPT) {
        if (!(usbRead(HFNUM) & 1u)) {
            hcchar |= HCCHAR_ODDFRM;
        }
    }

    const uint32_t dmaBus = static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(_dma)) + USB_DMA_BUS_OFFSET;
    const uint32_t hctsiz = (static_cast<uint32_t>(pid & 3u) << 29)
                          | HCTSIZ_PKTCNT_ONE
                          | (length & HCTSIZ_XFER_MASK);

    usbWrite(HCINT0, 0xFFFFFFFF);
    usbWrite(HCINTMSK0, 0);
    usbWrite(HCSPLT0, hcsplt);
    usbWrite(HCDMA0, dmaBus);
    usbWrite(HCTSIZ0, hctsiz);
    usbWrite(HCCHAR0, hcchar);

    _info.lastHcint = 0;
    _info.lastHctsiz = hctsiz;
    _info.lastHcchar = hcchar;
    _info.lastHcsplt = hcsplt;
    _info.lastHcdma = dmaBus;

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
            _info.lastHcint = hcint;
            _info.lastHctsiz = usbRead(HCTSIZ0);
            _info.lastHcchar = usbRead(HCCHAR0);
            _info.lastHcsplt = usbRead(HCSPLT0);
            _info.lastHcdma = usbRead(HCDMA0);
            usbWrite(HCINT0, 0xFFFFFFFF);
            return false;
        }
    }

    const uint32_t finalHctsiz = usbRead(HCTSIZ0);
    const uint32_t remaining = finalHctsiz & HCTSIZ_XFER_MASK;
    if (remaining <= length) {
        actual = static_cast<int>(length - remaining);
    }
    pid = static_cast<uint8_t>((finalHctsiz >> 29) & 3u);
    _info.lastHcint = hcint;
    _info.lastHctsiz = finalHctsiz;
    usbWrite(HCINT0, 0xFFFFFFFF);
    return true;
}

bool UsbKeyboard::transfer(uint8_t ep, uint8_t type, bool in, uint8_t& pid,
                           uint32_t length, uint16_t mps, uint32_t timeoutUs,
                           uint32_t& hcint, int& actual)
{
    hcint = 0;
    actual = 0;

    if (!_target.split) {
        return channelAttempt(ep, type, in, pid, length, mps, false,
                              timeoutUs, hcint, actual);
    }

    /*
     * Split transaction state machine: an SSPLIT hands the request to
     * the hub's transaction translator; a CSPLIT fetches the result.
     * CSPLIT is repeated while the hub answers NYET. One channel
     * transaction carries one packet (at most mps).
     */
    const unsigned int start = PIT::me()->counter();
    uint32_t done = 0;
    bool complete = false;

    for (;;) {
        const unsigned int elapsed = PIT::me()->counter() - start;
        if (elapsed >= timeoutUs) {
            hcint = 0;
            return false;
        }

        uint32_t remaining = length - done;
        uint32_t chunkLen = remaining;
        if (chunkLen > mps) {
            chunkLen = mps;
        }

        /*
         * The core expects split IN transfers to be programmed with the
         * endpoint's max packet size (Linux does the same); the device
         * still returns only the bytes belonging to the control request.
         */
        uint32_t channelLen;
        if (in) {
            channelLen = mps;
        } else if (complete) {
            channelLen = 0;
        } else {
            channelLen = chunkLen;
        }

        uint32_t chHcint = 0;
        int chActual = 0;
        const uint32_t remainingTimeout = timeoutUs - elapsed;
        if (!channelAttempt(ep, type, in, pid, channelLen, mps, complete,
                            remainingTimeout, chHcint, chActual)) {
            hcint = chHcint;
            return false;
        }
        hcint = chHcint;

        if (chHcint & HCINT_ERRORS) {
            return false;
        }

        if (!complete) {
            if ((chHcint & HCINT_NAK)
                    || ((chHcint & HCINT_NYET)
                        && !(chHcint & (HCINT_ACK | HCINT_XFERCOMPL)))) {
                if (type == EPTYPE_INTERRUPT) {
                    return false; /* no key event pending */
                }
                continue; /* retry the start split */
            }
            if (chHcint & (HCINT_ACK | HCINT_XFERCOMPL)) {
                complete = true;
                if (!in) {
                    /* SSPLIT OUT accepted the data; CSPLIT is zero-length. */
                    done = length;
                }
            } else {
                return false;
            }
        } else {
            if (!(chHcint & HCINT_XFERCOMPL)) {
                if (chHcint & HCINT_NYET) {
                    continue; /* transaction translator is not ready yet */
                }
                if (chHcint & HCINT_NAK) {
                    if (type == EPTYPE_INTERRUPT) {
                        return false;
                    }
                    complete = false;
                    done = 0;
                    continue;
                }
                return false;
            }
            complete = false;
            if (in) {
                uint32_t got = (chActual > 0)
                    ? static_cast<uint32_t>(chActual) : 0;
                if (got > remaining) {
                    got = remaining;
                }
                done += got;
                actual = static_cast<int>(done);
                if (got < chunkLen || done >= length) {
                    return true;
                }
            } else {
                actual = static_cast<int>(length);
                return true;
            }
        }
    }
}

bool UsbKeyboard::interruptIn()
{
    uint32_t hcint = 0;
    int actual = 0;
    if (!transfer(_epNum, EPTYPE_INTERRUPT, true, _intrPid, 8, _intrMps,
                  10000, hcint, actual)) {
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

void UsbKeyboard::sample()
{
    _info.hfir = usbRead(HFIR);
    _info.hfnum = usbRead(HFNUM);
    _info.gsnpsid = usbRead(GSNPSID);
    _info.ghwcfg2 = usbRead(GHWCFG2);
    _info.ghwcfg3 = usbRead(GHWCFG3);
    _info.ghwcfg4 = usbRead(GHWCFG4);
    _info.gusbcfg = usbRead(GUSBCFG);
    _info.gahbcfg = usbRead(GAHBCFG);
    _info.grstctl = usbRead(GRSTCTL);
    _info.gotgctl = usbRead(GOTGCTL);
    _info.gintsts = usbRead(GINTSTS);
    _info.hcfg = usbRead(HCFG);
    _info.pcgctl = usbRead(PCGCTL);
    _info.grxfsiz = usbRead(GRXFSIZ);
    _info.gnptxfsiz = usbRead(GNPTXFSIZ);
    _info.hptxfsiz = usbRead(HPTXFSIZ);
    _info.hprt0Now = usbRead(HPRT0);
    _info.hcintNow = usbRead(HCINT0);
    _info.hccharNow = usbRead(HCCHAR0);
    _info.hctsizNow = usbRead(HCTSIZ0);
    _info.hcspltNow = usbRead(HCSPLT0);
    _info.hcdmaNow = usbRead(HCDMA0);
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
