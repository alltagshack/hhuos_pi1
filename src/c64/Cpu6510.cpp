#include "c64/Cpu6510.hpp"

#include "c64/Memory.hpp"
#include "c64/Opcodes.hpp"

Cpu6510::Cpu6510(Memory& mem)
    : _mem(mem), _a(0), _x(0), _y(0), _sp(0xfd),
      _p(static_cast<uint8_t>(U | I)), _pc(0),
      _irq(false), _nmiLevel(false), _nmiPending(false),
      _cycles(0), _crossed(false)
{
}

void Cpu6510::reset()
{
    _a = 0;
    _x = 0;
    _y = 0;
    _sp = 0xfd;
    _p = static_cast<uint8_t>(U | I);
    _irq = false;
    _nmiLevel = false;
    _nmiPending = false;
    _cycles = 0;
    _crossed = false;
    _pc = read16(0xfffc);
}

void Cpu6510::setNmi(bool on)
{
    if (on && !_nmiLevel) {
        _nmiPending = true;
    }
    _nmiLevel = on;
}

uint8_t Cpu6510::fetch()
{
    const uint8_t value = rd(_pc);
    ++_pc;
    return value;
}

uint16_t Cpu6510::fetch16()
{
    const uint8_t lo = fetch();
    const uint8_t hi = fetch();
    return static_cast<uint16_t>(lo | (hi << 8));
}

uint16_t Cpu6510::read16(uint16_t addr)
{
    const uint8_t lo = rd(addr);
    const uint8_t hi = rd(static_cast<uint16_t>(addr + 1));
    return static_cast<uint16_t>(lo | (hi << 8));
}

uint16_t Cpu6510::read16z(uint8_t zp)
{
    const uint8_t lo = rd(zp);
    const uint8_t hi = rd(static_cast<uint8_t>(zp + 1));
    return static_cast<uint16_t>(lo | (hi << 8));
}

void Cpu6510::push(uint8_t value)
{
    wr(static_cast<uint16_t>(0x0100 + _sp), value);
    --_sp;
}

uint8_t Cpu6510::pop()
{
    ++_sp;
    return rd(static_cast<uint16_t>(0x0100 + _sp));
}

uint16_t Cpu6510::index(uint16_t base, uint8_t idx)
{
    const uint16_t addr = static_cast<uint16_t>(base + idx);
    _crossed = ((base ^ addr) & 0xff00) != 0;
    return addr;
}

uint16_t Cpu6510::ea(uint8_t mode)
{
    switch (mode) {
    case M_IMM: {
        /* The operand of an immediate instruction is a value, not an
         * address: return the address of the operand byte itself, so
         * the instruction reads the value with rd(). Returning the
         * fetched value here made every immediate operand read RAM at
         * that value instead (LDX #$FF loaded RAM[$FF]). */
        const uint16_t a = _pc;
        ++_pc;
        return a;
    }
    case M_ZP:
        return fetch();
    case M_ZPX:
        return static_cast<uint8_t>(fetch() + _x);
    case M_ZPY:
        return static_cast<uint8_t>(fetch() + _y);
    case M_ABS:
        return fetch16();
    case M_ABX:
        return index(fetch16(), _x);
    case M_ABY:
        return index(fetch16(), _y);
    case M_IZX:
        return read16z(static_cast<uint8_t>(fetch() + _x));
    case M_IZY:
        return index(read16z(fetch()), _y);
    case M_IND: {
        /* JMP (indirect) has the famous page wrap bug in the high byte. */
        const uint16_t ptr = fetch16();
        const uint8_t lo = rd(ptr);
        const uint8_t hi = rd(static_cast<uint16_t>(
            (ptr & 0xff00) | ((ptr + 1) & 0x00ff)));
        return static_cast<uint16_t>(lo | (hi << 8));
    }
    default:
        return 0;
    }
}

bool Cpu6510::branchTaken(uint8_t op) const
{
    switch (op) {
    case 0x10: return (_p & N) == 0; /* BPL */
    case 0x30: return (_p & N) != 0; /* BMI */
    case 0x50: return (_p & V) == 0; /* BVC */
    case 0x70: return (_p & V) != 0; /* BVS */
    case 0x90: return (_p & C) == 0; /* BCC */
    case 0xb0: return (_p & C) != 0; /* BCS */
    case 0xd0: return (_p & Z) == 0; /* BNE */
    default:   return (_p & Z) != 0; /* BEQ */
    }
}

void Cpu6510::interrupt(uint16_t vector, bool brk)
{
    push(static_cast<uint8_t>(_pc >> 8));
    push(static_cast<uint8_t>(_pc & 0xff));
    push(static_cast<uint8_t>(_p | U | (brk ? B : 0)));
    setFlag(I, true);
    _pc = read16(vector);
}

void Cpu6510::setFlag(uint8_t flag, bool on)
{
    if (on) {
        _p = static_cast<uint8_t>(_p | flag);
    } else {
        _p = static_cast<uint8_t>(_p & ~flag);
    }
}

void Cpu6510::nz(uint8_t value)
{
    setFlag(Z, value == 0);
    setFlag(N, (value & 0x80) != 0);
}

void Cpu6510::adc(uint8_t value)
{
    const uint8_t carry = (_p & C) ? 1 : 0;
    const uint8_t a = _a;
    const uint16_t sum = static_cast<uint16_t>(a + value + carry);
    const uint8_t bin = static_cast<uint8_t>(sum);

    setFlag(V, ((~(a ^ value) & (a ^ bin)) & 0x80) != 0);
    setFlag(C, sum > 0xff);

    if (_p & D) {
        int lo = (a & 0x0f) + (value & 0x0f) + carry;
        int hi = (a >> 4) + (value >> 4);
        if (lo > 9) {
            lo -= 10;
            hi += 1;
        }
        setFlag(C, hi > 9);
        if (hi > 9) {
            hi -= 10;
        }
        _a = static_cast<uint8_t>((hi << 4) | lo);
    } else {
        _a = bin;
    }
    nz(_a);
}

void Cpu6510::sbc(uint8_t value)
{
    const uint8_t carry = (_p & C) ? 1 : 0;
    const uint8_t a = _a;
    const uint16_t diff = static_cast<uint16_t>(a - value - (1 - carry));
    const uint8_t bin = static_cast<uint8_t>(diff);

    setFlag(V, (((a ^ value) & (a ^ bin)) & 0x80) != 0);
    setFlag(C, diff < 0x100);

    if (_p & D) {
        int lo = (a & 0x0f) - (value & 0x0f) - (1 - carry);
        int hi = (a >> 4) - (value >> 4);
        if (lo < 0) {
            lo += 10;
            hi -= 1;
        }
        if (hi < 0) {
            hi += 10;
        }
        _a = static_cast<uint8_t>(((hi & 0x0f) << 4) | (lo & 0x0f));
    } else {
        _a = bin;
    }
    nz(_a);
}

void Cpu6510::cmp(uint8_t reg, uint8_t value)
{
    const uint16_t diff = static_cast<uint16_t>(reg - value);
    setFlag(C, reg >= value);
    setFlag(Z, reg == value);
    setFlag(N, (diff & 0x80) != 0);
}

void Cpu6510::asl(uint8_t& v)
{
    setFlag(C, (v & 0x80) != 0);
    v = static_cast<uint8_t>(v << 1);
    nz(v);
}

void Cpu6510::lsr(uint8_t& v)
{
    setFlag(C, (v & 0x01) != 0);
    v = static_cast<uint8_t>(v >> 1);
    nz(v);
}

void Cpu6510::rol(uint8_t& v)
{
    const uint8_t carry = (_p & C) ? 1 : 0;
    setFlag(C, (v & 0x80) != 0);
    v = static_cast<uint8_t>((v << 1) | carry);
    nz(v);
}

void Cpu6510::ror(uint8_t& v)
{
    const uint8_t carry = (_p & C) ? 0x80 : 0;
    setFlag(C, (v & 0x01) != 0);
    v = static_cast<uint8_t>((v >> 1) | carry);
    nz(v);
}

unsigned Cpu6510::step()
{
    if (_nmiPending) {
        _nmiPending = false;
        interrupt(0xfffa, false);
        return 7;
    }
    if (_irq && (_p & I) == 0) {
        interrupt(0xfffe, false);
        return 7;
    }

    const uint8_t op = fetch();
    const uint8_t mode = OPS[op].mode;
    _cycles = OPS[op].cycles;
    _crossed = false;

    /* Branches are taken here:2 cycles, one more if taken, one more
     * if the destination is on another page. */
    if (mode == M_REL) {
        const int8_t off = static_cast<int8_t>(fetch());
        if (branchTaken(op)) {
            const uint16_t target = static_cast<uint16_t>(_pc + off);
            _cycles += ((_pc ^ target) & 0xff00) ? 2 : 1;
            _pc = target;
        }
        return _cycles;
    }

    uint16_t addr = 0;
    if (mode != M_IMP && mode != M_ACC) {
        addr = ea(mode);
    }

    switch (op) {

    /* --- reads: logic, loads and compare ------------------------- */
    case 0x01: case 0x05: case 0x09: case 0x0d:
    case 0x11: case 0x15: case 0x19: case 0x1d: /* ORA */
        _a = static_cast<uint8_t>(_a | rd(addr));
        nz(_a);
        pagePenalty();
        break;
    case 0x21: case 0x25: case 0x29: case 0x2d:
    case 0x31: case 0x35: case 0x39: case 0x3d: /* AND */
        _a = static_cast<uint8_t>(_a & rd(addr));
        nz(_a);
        pagePenalty();
        break;
    case 0x41: case 0x45: case 0x49: case 0x4d:
    case 0x51: case 0x55: case 0x59: case 0x5d: /* EOR */
        _a = static_cast<uint8_t>(_a ^ rd(addr));
        nz(_a);
        pagePenalty();
        break;
    case 0x61: case 0x65: case 0x69: case 0x6d:
    case 0x71: case 0x75: case 0x79: case 0x7d: /* ADC */
        adc(rd(addr));
        pagePenalty();
        break;
    case 0xa1: case 0xa5: case 0xa9: case 0xad:
    case 0xb1: case 0xb5: case 0xb9: case 0xbd: /* LDA */
        _a = rd(addr);
        nz(_a);
        pagePenalty();
        break;
    case 0xc1: case 0xc5: case 0xc9: case 0xcd:
    case 0xd1: case 0xd5: case 0xd9: case 0xdd: /* CMP */
        cmp(_a, rd(addr));
        pagePenalty();
        break;
    case 0xe1: case 0xe5: case 0xe9: case 0xed:
    case 0xf1: case 0xf5: case 0xf9: case 0xfd: /* SBC */
        sbc(rd(addr));
        pagePenalty();
        break;
    case 0xc0: case 0xc4: case 0xcc: /* CPY */
        cmp(_y, rd(addr));
        pagePenalty();
        break;
    case 0xe0: case 0xe4: case 0xec: /* CPX */
        cmp(_x, rd(addr));
        pagePenalty();
        break;
    case 0xa2: case 0xa6: case 0xae: case 0xb6: case 0xbe: /* LDX */
        _x = rd(addr);
        nz(_x);
        pagePenalty();
        break;
    case 0xa0: case 0xa4: case 0xac: case 0xb4: case 0xbc: /* LDY */
        _y = rd(addr);
        nz(_y);
        pagePenalty();
        break;
    case 0x24: case 0x2c: { /* BIT */
        const uint8_t v = rd(addr);
        setFlag(Z, (_a & v) == 0);
        setFlag(N, (v & 0x80) != 0);
        setFlag(V, (v & 0x40) != 0);
        break;
    }

    /* --- writes -------------------------------------------------- */
    case 0x81: case 0x85: case 0x8d: case 0x91:
    case 0x95: case 0x99: case 0x9d: /* STA */
        wr(addr, _a);
        break;
    case 0x86: case 0x8e: case 0x96: /* STX */
        wr(addr, _x);
        break;
    case 0x84: case 0x8c: case 0x94: /* STY */
        wr(addr, _y);
        break;

    /* --- read modify write --------------------------------------- */
    /*
     * A real 6502 writes the value it just read back to memory
     * before storing the modified one (the famous "dummy write").
     * Plain RAM does not care, but write sensitive I/O does: the
     * games ack their raster interrupt with DEC $D019, whose first
     * write carries the flag bit and clears it.  Only storing the
     * result leaves the flag set, the IRQ re-fires after RTI and
     * the machine storms with a frozen main thread.
     */
    case 0x06: case 0x0e: case 0x16: case 0x1e: { /* ASL */
        uint8_t v = rd(addr);
        wr(addr, v);
        asl(v);
        wr(addr, v);
        break;
    }
    case 0x0a: /* ASL A */
        asl(_a);
        break;
    case 0x26: case 0x2e: case 0x36: case 0x3e: { /* ROL */
        uint8_t v = rd(addr);
        wr(addr, v);
        rol(v);
        wr(addr, v);
        break;
    }
    case 0x2a: /* ROL A */
        rol(_a);
        break;
    case 0x46: case 0x4e: case 0x56: case 0x5e: { /* LSR */
        uint8_t v = rd(addr);
        wr(addr, v);
        lsr(v);
        wr(addr, v);
        break;
    }
    case 0x4a: /* LSR A */
        lsr(_a);
        break;
    case 0x66: case 0x6e: case 0x76: case 0x7e: { /* ROR */
        uint8_t v = rd(addr);
        wr(addr, v);
        ror(v);
        wr(addr, v);
        break;
    }
    case 0x6a: /* ROR A */
        ror(_a);
        break;
    case 0xe6: case 0xee: case 0xf6: case 0xfe: { /* INC */
        const uint8_t o = rd(addr);
        wr(addr, o);
        const uint8_t v = static_cast<uint8_t>(o + 1);
        nz(v);
        wr(addr, v);
        break;
    }
    case 0xc6: case 0xce: case 0xd6: case 0xde: { /* DEC */
        const uint8_t o = rd(addr);
        wr(addr, o);
        const uint8_t v = static_cast<uint8_t>(o - 1);
        nz(v);
        wr(addr, v);
        break;
    }

    /* --- registers ------------------------------------------------ */
    case 0xe8: _x = static_cast<uint8_t>(_x + 1); nz(_x); break; /* INX */
    case 0xca: _x = static_cast<uint8_t>(_x - 1); nz(_x); break; /* DEX */
    case 0xc8: _y = static_cast<uint8_t>(_y + 1); nz(_y); break; /* INY */
    case 0x88: _y = static_cast<uint8_t>(_y - 1); nz(_y); break; /* DEY */
    case 0xaa: _x = _a; nz(_x); break;                            /* TAX */
    case 0x8a: _a = _x; nz(_a); break;                            /* TXA */
    case 0xa8: _y = _a; nz(_y); break;                            /* TAY */
    case 0x98: _a = _y; nz(_a); break;                            /* TYA */
    case 0xba: _x = _sp; nz(_x); break;                           /* TSX */
    case 0x9a: _sp = _x; break;                                   /* TXS */

    /* --- flags ---------------------------------------------------- */
    case 0x18: setFlag(C, false); break; /* CLC */
    case 0x38: setFlag(C, true);  break; /* SEC */
    case 0x58: setFlag(I, false); break; /* CLI */
    case 0x78: setFlag(I, true);  break; /* SEI */
    case 0xb8: setFlag(V, false); break; /* CLV */
    case 0xd8: setFlag(D, false); break; /* CLD */
    case 0xf8: setFlag(D, true);  break; /* SED */
    case 0xea: break;                    /* NOP */

    /* --- stack ---------------------------------------------------- */
    case 0x08: push(static_cast<uint8_t>(_p | U | B)); break; /* PHP */
    case 0x28: _p = static_cast<uint8_t>((pop() | U) & ~B); break; /* PLP */
    case 0x48: push(_a); break;                               /* PHA */
    case 0x68: _a = pop(); nz(_a); break;                     /* PLA */

    /* --- control -------------------------------------------------- */
    case 0x00: /* BRK: the byte behind it is skipped */
        ++_pc;
        interrupt(0xfffe, true);
        _cycles = 7;
        break;
    case 0x20: { /* JSR: ea() already consumed the operand */
        const uint16_t ret = static_cast<uint16_t>(_pc - 1);
        push(static_cast<uint8_t>(ret >> 8));
        push(static_cast<uint8_t>(ret & 0xff));
        _pc = addr;
        break;
    }
    case 0x4c: /* JMP absolute */
        _pc = addr;
        break;
    case 0x6c: /* JMP indirect */
        _pc = addr;
        break;
    case 0x60: { /* RTS */
        const uint8_t lo = pop();
        const uint8_t hi = pop();
        _pc = static_cast<uint16_t>(lo | (hi << 8));
        ++_pc;
        break;
    }
    case 0x40: { /* RTI */
        _p = static_cast<uint8_t>((pop() | U) & ~B);
        const uint8_t lo = pop();
        const uint8_t hi = pop();
        _pc = static_cast<uint16_t>(lo | (hi << 8));
        break;
    }

    /* --- undocumented opcodes that real programs use ------------- *
     * Loaders and cracktros depend on these; executing them as
     * NOPs leaves the operand bytes in the instruction stream and
     * desynchronises the decoder, which stalls such loaders.       */
    case 0x03: case 0x07: case 0x0f: case 0x13:
    case 0x17: case 0x1b: case 0x1f: { /* SLO: ASL then ORA */
        uint8_t v = rd(addr);
        wr(addr, v);
        asl(v);
        wr(addr, v);
        _a = static_cast<uint8_t>(_a | v);
        nz(_a);
        break;
    }
    case 0x23: case 0x27: case 0x2f: case 0x33:
    case 0x37: case 0x3b: case 0x3f: { /* RLA: ROL then AND */
        uint8_t v = rd(addr);
        wr(addr, v);
        rol(v);
        wr(addr, v);
        _a = static_cast<uint8_t>(_a & v);
        nz(_a);
        break;
    }
    case 0x43: case 0x47: case 0x4f: case 0x53:
    case 0x57: case 0x5b: case 0x5f: { /* SRE: LSR then EOR */
        uint8_t v = rd(addr);
        wr(addr, v);
        lsr(v);
        wr(addr, v);
        _a = static_cast<uint8_t>(_a ^ v);
        nz(_a);
        break;
    }
    case 0x63: case 0x67: case 0x6f: case 0x73:
    case 0x77: case 0x7b: case 0x7f: { /* RRA: ROR then ADC */
        uint8_t v = rd(addr);
        wr(addr, v);
        ror(v);
        wr(addr, v);
        adc(v); /* the rotated bit 0 is the carry in */
        break;
    }
    case 0xc3: case 0xc7: case 0xcf: case 0xd3:
    case 0xd7: case 0xdb: case 0xdf: { /* DCP: DEC then CMP */
        const uint8_t o = rd(addr);
        wr(addr, o);
        const uint8_t v = static_cast<uint8_t>(o - 1);
        wr(addr, v);
        cmp(_a, v); /* the compare sets the flags last */
        break;
    }
    case 0xe3: case 0xe7: case 0xef: case 0xf3:
    case 0xf7: case 0xfb: case 0xff: { /* ISC: INC then SBC */
        const uint8_t o = rd(addr);
        wr(addr, o);
        const uint8_t v = static_cast<uint8_t>(o + 1);
        wr(addr, v);
        sbc(v);
        break;
    }
    case 0xa3: case 0xa7: case 0xaf:
    case 0xb3: case 0xb7: case 0xbf: /* LAX: LDA and LDX */
        _a = rd(addr);
        _x = _a;
        nz(_a);
        pagePenalty();
        break;
    case 0x83: case 0x87: case 0x8f: case 0x97: /* SAX: STA of A & X */
        wr(addr, static_cast<uint8_t>(_a & _x));
        break;
    case 0x0b: case 0x2b: /* ANC */
        _a = static_cast<uint8_t>(_a & rd(addr));
        nz(_a);
        setFlag(C, (_a & 0x80) != 0);
        break;
    case 0x4b: /* ALR: AND then LSR */
        _a = static_cast<uint8_t>(_a & rd(addr));
        lsr(_a);
        break;
    case 0x6b: { /* ARR: AND then ROR through C, with the 6502 quirks */
        const uint8_t v = static_cast<uint8_t>(_a & rd(addr));
        const uint8_t r = static_cast<uint8_t>(
            (v >> 1) | ((_p & C) ? 0x80 : 0));
        _a = r;
        nz(_a);
        setFlag(C, (r & 0x40) != 0);
        setFlag(V, (((r >> 6) ^ (r >> 5)) & 1) != 0);
        break;
    }
    case 0xcb: { /* SBX: X = (A & X) - # */
        const int t = static_cast<int>(_a & _x) - rd(addr);
        _x = static_cast<uint8_t>(t);
        nz(_x);
        setFlag(C, t >= 0);
        break;
    }
    case 0xeb: /* SBC #, the unofficial twin of $E9 */
        sbc(rd(addr));
        break;

    default:
        /* Unused opcode: behave like a two cycle NOP. The operand
         * bytes of the multi byte NOPs are already consumed by
         * ea(), which works from the mode in OPS. */
        break;
    }

    return _cycles;
}
