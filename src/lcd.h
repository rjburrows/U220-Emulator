#pragma once
#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace u220 {
// Compatible 8-bit character-LCD profile, not an identified DM033Z controller.
// Times are HD44780U-compatible values at 270 kHz, converted to 12 MHz CPU ticks.
struct Lcd {
    enum class Write { Accepted, Busy, Unsupported, Unconfigured };
    static constexpr std::uint64_t instructionTicks=444,clearTicks=18240;
    std::array<std::uint8_t,80> ddram{};
    std::array<std::uint8_t,64> cgram{};
    std::array<bool,80> ddramKnown{};
    std::array<bool,64> cgramKnown{};
    bool configured=false,twoLines=true,characterRam=false;
    bool entryKnown=false,increment=true,entryShift=false;
    bool displayKnown=false,displayEnabled=false,cursor=false,blink=false;
    std::uint8_t address=0,shift=0;
    std::uint64_t busyUntil=0,commands=0,dataWrites=0,statusReads=0;
    bool operationPending=false;
    std::uint64_t completedOperations=0,pendingEdges=0,interrupts=0,lastCompletion=0;
    void advanceTime(std::uint64_t tick) {
        if (operationPending && tick>=busyUntil) {
            operationPending=false;++completedOperations;++pendingEdges;lastCompletion=busyUntil;
        }
    }
    bool takeReadyEdge(std::uint64_t tick) {
        advanceTime(tick);
        if (!pendingEdges) return false;
        --pendingEdges;++interrupts;return true;
    }
    bool busy(std::uint64_t tick) const {return tick<busyUntil;}
    bool validAddress(std::uint8_t a) const {
        return twoLines?(a<0x28 || (a>=0x40 && a<0x68)):a<80;
    }
    unsigned index(std::uint8_t a) const {return twoLines && a>=0x40?40+a-0x40:a;}
    std::uint8_t advance(std::uint8_t a,bool forward) const {
        if (!twoLines) return std::uint8_t((a+(forward?1:79))%80);
        if (forward) return a==0x27?0x40:a==0x67?0:std::uint8_t(a+1);
        return a==0?0x67:a==0x40?0x27:std::uint8_t(a-1);
    }
    Write command(std::uint8_t v,std::uint64_t tick) {
        advanceTime(tick);
        if (busy(tick)) return Write::Busy;
        if ((v&0xe0)==0x20) {
            if (!(v&0x10) || ((v&4) && !(v&8))) return Write::Unsupported; // no four-bit bus or 5x10 font
            configured=true;twoLines=v&8;
            shift%=twoLines?40:80;
        } else {
            if (!configured) return Write::Unconfigured;
            if (v&0x80) {
                if (!validAddress(v&0x7f)) return Write::Unsupported;
                address=v&0x7f;characterRam=false;
            } else if (v&0x40) {address=v&0x3f;characterRam=true;}
            else if (v&0x10) {
                if (v&8) {const auto width=twoLines?40:80;shift=std::uint8_t((shift+(v&4?width-1:1))%width);}
                else {
                    if (characterRam || !validAddress(address)) return Write::Unsupported;
                    address=advance(address,v&4);
                }
            } else if (v&8) {displayKnown=true;displayEnabled=v&4;cursor=v&2;blink=v&1;}
            else if (v&4) {entryKnown=true;increment=v&2;entryShift=v&1;}
            else if (v&2) {address=0;characterRam=false;shift=0;}
            else if (v==1) {
                ddram.fill(' ');ddramKnown.fill(true);address=0;characterRam=false;shift=0;
                // Clear selects increment direction; the entry-shift bit is unchanged.
                increment=true;
            } else return Write::Unsupported;
        }
        ++commands;busyUntil=tick+((v==1 || (v&0xfe)==2)?clearTicks:instructionTicks);
        operationPending=true;
        return Write::Accepted;
    }
    Write data(std::uint8_t v,std::uint64_t tick) {
        advanceTime(tick);
        if (busy(tick)) return Write::Busy;
        if (!configured || !entryKnown) return Write::Unconfigured;
        if (characterRam) {
            cgram[address]=v&0x1f;cgramKnown[address]=true;
            address=std::uint8_t((address+(increment?1:63))&63);
        } else {
            if (!validAddress(address)) return Write::Unsupported;
            ddram[index(address)]=v;ddramKnown[index(address)]=true;
            address=advance(address,increment);
            if (entryShift) {const auto width=twoLines?40:80;shift=std::uint8_t((shift+(increment?1:width-1))%width);}
        }
        ++dataWrites;busyUntil=tick+instructionTicks;operationPending=true;return Write::Accepted;
    }
    // The M60012 gate exposes the LCD D7 busy signal on CPU D0, not a full AC byte.
    std::uint8_t gateStatus(std::uint64_t tick) {++statusReads;return busy(tick)?1:0;}
    std::string row(unsigned r) const {
        if (r>1) throw std::out_of_range("LCD row");
        if (!displayKnown) return std::string(24,'?');
        if (!displayEnabled || (r && !twoLines)) return std::string(24,' ');
        std::string out;
        for (unsigned x=0;x<24;++x) {
            const auto i=(twoLines?r*40:0)+(x+shift)%(twoLines?40:80);
            out.push_back(ddramKnown[i]?char(ddram[i]):'?');
        }
        return out;
    }
    std::uint8_t visibleCell(unsigned row, unsigned col) const noexcept {
        if (!displayEnabled || (row && !twoLines)) return ' ';
        const auto i = (twoLines ? row * 40 : 0) + (col + shift) % (twoLines ? 40 : 80);
        return ddramKnown[i] ? ddram[i] : ' ';
    }
    // Return a visible 24-column panel position, independent of the cell's glyph.
    int visibleCursorCell() const noexcept {
        if (!displayKnown || !displayEnabled || !cursor || characterRam || !validAddress(address))
            return -1;
        const unsigned row = twoLines && address >= 0x40 ? 1 : 0;
        const unsigned width = twoLines ? 40 : 80;
        const unsigned col = (address - row * 0x40 + width - shift) % width;
        return col < 24 ? int(row * 24 + col) : -1;
    }
    bool samePanelContent(const Lcd& other) const noexcept {
        if (displayKnown != other.displayKnown || displayEnabled != other.displayEnabled ||
            visibleCursorCell() != other.visibleCursorCell() ||
            cgram != other.cgram || cgramKnown != other.cgramKnown)
            return false;
        if (!displayEnabled || (twoLines == other.twoLines && shift == other.shift &&
            ddram == other.ddram && ddramKnown == other.ddramKnown))
            return true;
        for (unsigned row = 0; row < 2; ++row)
            for (unsigned col = 0; col < 24; ++col)
                if (visibleCell(row, col) != other.visibleCell(row, col)) return false;
        return true;
    }
    std::uint8_t glyphRow(std::uint8_t code, unsigned row) const noexcept {
        if (code == 0xff) return 0x1f;
        if (code >= 0x10) return 0;
        const auto i = (code & 7) * 8 + row;
        return cgramKnown[i] ? cgram[i] : 0;
    }
    unsigned knownGlyphRows() const {unsigned n=0;for (auto b:cgramKnown) n+=b;return n;}
    std::vector<std::uint8_t> stateBytes() const {
        std::vector<std::uint8_t> out(ddram.begin(),ddram.end());out.insert(out.end(),cgram.begin(),cgram.end());
        for (auto b:ddramKnown) out.push_back(b?1:0);
        for (auto b:cgramKnown) out.push_back(b?1:0);
        for (bool b:{configured,twoLines,characterRam,entryKnown,increment,entryShift,displayKnown,displayEnabled,cursor,blink}) out.push_back(b?1:0);
        out.push_back(address);out.push_back(shift);return out;
    }
};
}
