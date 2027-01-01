#pragma once

#include <stdint.h>

class Cia;
class Vic;

/*
 * The 64 KiB C64 address space.
 *
 * The RAM is flat and holds the whole machine; the three ROM images are
 * linked in by the Makefile (objcopy -I binary). What the CPU sees at
 * $A000, $D000 and $E000 is decided by the PLA, which is driven by the
 * 6510 port at $00/$01 with LORAM (bit 0), HIRAM (bit 1) and CHAREN
 * (bit 2).
 *
 *   LORAM HIRAM CHAREN | $A000-$BFFF | $D000-$DFFF | $E000-$FFFF
 *     0     0     x    |     RAM     |     RAM     |     RAM
 *     0     1     0    |     RAM     |  char ROM   |   KERNAL
 *     0     1     1    |     RAM     |     I/O     |   KERNAL
 *     1     0     0    |    BASIC    |  char ROM   |     RAM
 *     1     0     1    |    BASIC    |     RAM     |     RAM
 *     1     1     0    |    BASIC    |  char ROM   |   KERNAL
 *     1     1     1    |    BASIC    |     I/O     |   KERNAL
 *
 * Writes always go to the RAM underneath a ROM.
 */
class Memory {
public:
    Memory();

    uint8_t read(uint16_t addr);
    void write(uint16_t addr, uint8_t value);

    /// What the VIC sees: RAM, with the character ROM at $1000-$1FFF.
    uint8_t vicRead(uint16_t addr);

    /// Screen and color RAM, read directly by the screen renderer.
    uint8_t ram(uint16_t addr) const { return _ram[addr]; }
    uint8_t color(uint16_t addr) const { return _color[addr & 0x03ff]; }

    void setDevices(Cia* cia1, Cia* cia2, Vic* vic);

    /// Read the I/O area, the VIC registers live at $D000-$D03FF.
    uint8_t ioRead(uint16_t addr);

    /// Advance the SID oscillators by phi2 cycles (voice 3 carries the
    /// noise many games read as their random source).
    void sidTick(unsigned cycles);

private:
    /// The port pins the board pulls up when the 6510 lets them float.
    /*
     * Pull-ups on the 6510 port: VICE (c64mem.c mem_pla_config_changed)
     * passes pullup = 0x17 - LORAM, HIRAM, CHAREN and the cassette sense
     * line are pulled high; the other input pins have none.
     */
    static const uint8_t PULLUPS = 0x17;

    uint8_t portValue() const;
    bool ioVisible() const;
    void ioWrite(uint16_t addr, uint8_t value);

    uint8_t _ram[65536];
    /// Color RAM at $D800-$DBFF, only the low nibble is significant.
    uint8_t _color[1024];
    uint8_t _ddr;  ///< 6510 data direction register ($00).
    uint8_t _port; ///< 6510 port data ($01).
    uint8_t _dataOut; ///< Levels last driven on the port pins (VICE
                      ///< pport.data_out: an input keeps the level its
                      ///< output driver left behind).
    Cia* _cia1;
    Cia* _cia2;
    Vic* _vic;
    uint8_t _sid[0x20];   ///< SID register file, $D400-$D41F.
    uint32_t _sidPhase;   ///< 16 bit phase of voice 3, wraps at 0x10000.
    uint16_t _sidLfsr;    ///< noise of voice 3, never zero.
};
