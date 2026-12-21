#include "mcs96_cpu.h"
#include <array>
#include <iostream>
#include <stdexcept>
#include <vector>
namespace {
bool checkClearFlags(bool byte) {
    Mcs96Cpu cpu;
    cpu.reset();
    // SETC, CLR[B] R30, PUSHF. Stale carry sends Write down the error branch.
    // JNC must skip the sentinel at 2085 and reach PUSHF at 2086.
    const std::array<std::uint8_t, 8> code{0xf9, std::uint8_t(byte ? 0x11 : 0x01), 0x30,
                                          0xd3, 0x01, 0xfd, 0xf2, 0xfd};
    cpu.regFile[0x18] = 0x70;
    cpu.regFile[0x30] = cpu.regFile[0x31] = 0xff;
    cpu.busRead8 = [&](std::uint16_t address) { return code.at(address - 0x2080); };
    cpu.onFetch = [](std::uint16_t pc) {
        if (pc == 0x2085) throw std::runtime_error("JNC fell through after CLR/CLRB");
        if (pc == 0x2087) throw 0;
    };
    try { cpu.run(1000); } catch (int) {}
    const auto flags = cpu.regFile[0x6f];
    return cpu.regFile[0x30] == 0 && cpu.regFile[0x31] == (byte ? 0xff : 0) &&
           (flags & 0xe8) == 0x80; // Z set, N/V/C clear.
}

bool checkWordDivision(bool signedDivide, unsigned mode, bool overflow = false) {
    Mcs96Cpu cpu;
    cpu.reset();
    std::vector<std::uint8_t> code;
    if (signedDivide) code.push_back(0xfe);
    code.push_back(std::uint8_t(0x8c + mode));
    const std::uint16_t divisor = overflow ? 0xffff : signedDivide ? 29 : 3;
    switch (mode) {
        case 0: code.push_back(0x34); break; // Direct.
        case 1: // Immediate.
            code.push_back(std::uint8_t(divisor));
            code.push_back(std::uint8_t(divisor >> 8));
            break;
        case 2: code.push_back(0x34); break; // Indirect through R34.
        case 3: // Indexed through R34, with a one-byte displacement.
            code.push_back(0x34);
            code.push_back(2);
            break;
    }
    code.push_back(0x38);
    code.push_back(0xf2); // PUSHF captures overflow in the register-file stack.
    code.push_back(0xfd);
    cpu.regFile[0x18] = 0x70;
    const unsigned operandAddress = mode == 3 ? 0x302 : 0x300;
    cpu.regFile[0x34] = mode >= 2 ? 0 : std::uint8_t(divisor);
    cpu.regFile[0x35] = mode >= 2 ? 3 : std::uint8_t(divisor >> 8);
    const std::uint32_t dividend = overflow ? 0x80000000 : signedDivide ? 0xffffef8c : 0x00010000;
    for (unsigned i = 0; i < 4; ++i) cpu.regFile[0x38 + i] = std::uint8_t(dividend >> (8 * i));
    cpu.busRead8 = [&](std::uint16_t address) {
        if (address == operandAddress) return std::uint8_t(divisor);
        if (address == operandAddress + 1) return std::uint8_t(divisor >> 8);
        return code.at(address - 0x2080);
    };
    unsigned instructions = 0;
    bool decodedDivide = false;
    cpu.onFetch = [&](std::uint16_t) {
        if (++instructions == 1)
            decodedDivide = cpu.decodedOpcode() == ((signedDivide ? 0x18cu : 0x8cu) + mode);
        if (instructions == 3) throw 0;
    };
    try { cpu.run(1000); } catch (int) {}
    const auto word = [&](unsigned address) {
        return std::uint16_t(cpu.regFile[address] | (unsigned(cpu.regFile[address + 1]) << 8));
    };
    return decodedDivide && word(0x38) == (overflow ? 0 : signedDivide ? std::uint16_t(-145) : 21845) &&
           word(0x3a) == (overflow ? 0 : signedDivide ? std::uint16_t(-7) : 1) &&
           bool(word(0x6e) & 0x2000) == overflow;
}
}

int main(){
 if (!checkClearFlags(true) || !checkClearFlags(false)) {
  std::cerr << "CLR/CLRB result or flags incorrect\n";
  return 1;
 }
 for (unsigned mode = 0; mode < 4; ++mode) {
 if (!checkWordDivision(true, mode) || !checkWordDivision(false, mode) || !checkWordDivision(true, mode, true)) {
  std::cerr << "incorrect word division quotient or remainder\n";
  return 1;
 }
 }
 for(bool unaligned:{false,true}){Mcs96Cpu c;std::array<std::uint8_t,65536> mem{};c.reset();c.unalignedExternalWords=unaligned;
 const std::uint8_t code[]{0xa1,0x01,0x01,0x30,0xa2,0x30,0x32,0xc2,0x30,0x34,0xfd};for(unsigned i=0;i<sizeof(code);++i)mem[0x2080+i]=code[i];mem[0x100]=0xaa;mem[0x101]=0xbb;mem[0x102]=0xcc;c.regFile[0x34]=0x12;c.regFile[0x35]=0x34;
 c.busRead8=[&](std::uint16_t a){return mem[a];};c.busWrite8=[&](std::uint16_t a,std::uint8_t v){mem[a]=v;};
 unsigned count=0;c.onFetch=[&](std::uint16_t){if(++count>3)throw 1;};try{c.run(1000);}catch(int){}
 if(c.regFile[0x32]!=(unaligned?0xbb:0xaa) || c.regFile[0x33]!=(unaligned?0xcc:0xbb) || mem[unaligned?0x101:0x100]!=0x12 || mem[unaligned?0x102:0x101]!=0x34)return 1;}
 std::cout<<"PASS: opt-in odd external word reads/writes, historical alignment retained\n";}
