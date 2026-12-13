#include "prototype.h"
#include "mcs96_cpu.h"
#include "cpu_opcodes.h"
#include <algorithm>
#include <iomanip>
#include <sstream>
#include <stdexcept>
namespace u220 {
namespace {struct Stop {};}
Checkpoint resetProbe(const u110::Bytes& firmware,std::uint64_t tickLimit,std::uint64_t instructionLimit) {
    if(firmware.size()!=131072)throw std::runtime_error("U220 firmware must be 128 KiB");
    if(!tickLimit || tickLimit>12000000 || !instructionLimit || instructionLimit>1000000)
        throw std::runtime_error("Reset diagnostic budget out of range");
    Mcs96Cpu cpu;Checkpoint r;
    cpu.reset(); // Internal reset latches only; attach board hooks afterwards.
    const auto stop=[&](const char* why,const char* op,unsigned a,unsigned v=0){
        r.reason=why;r.operation=op;r.address=a;r.value=v;throw Stop{};
    };
    cpu.busRead8=[&](std::uint16_t a)->std::uint8_t {
        if(a<0x2000)stop("unmodeled external read","read",a);
        return firmware[a];
    };
    cpu.busWrite8=[&](std::uint16_t a,std::uint8_t v){stop("unmodeled external write","write",a,v);};
    cpu.inP0Cb=[&]()->std::uint8_t{stop("unmodeled port input","port0",0);return 0;};
    cpu.inP1Cb=[&]()->std::uint8_t{stop("unmodeled port input","port1",1);return 0;};
    cpu.inP2Cb=[&]()->std::uint8_t{stop("unmodeled port input","port2",2);return 0;};
    cpu.outP1Cb=[&](std::uint8_t v){stop("unmodeled port output","port1",1,v);};
    cpu.outP2Cb=[&](std::uint8_t v){stop("unmodeled port output","port2",2,v);};
    cpu.analogInputCb=[&](unsigned ch)->std::uint16_t{stop("unmodeled ADC","adc",ch);return 0;};
    cpu.serialTxCb=[&](std::uint8_t v){stop("unmodeled serial output","uart",7,v);};
    cpu.onFetch=[&](std::uint16_t pc){
        r.pc=pc;
        if(r.instructions>=instructionLimit)stop("instruction budget","fetch",pc);
        ++r.instructions;
        if(pc<0x2000)stop("unmodeled instruction window","fetch",pc);
        unsigned opcode=firmware[pc];
        if(opcode==0xfe){if(pc==0xffff)stop("unmodeled opcode boundary","fetch",pc);opcode=0x100|firmware[pc+1];}
        if(!u110::supportedOpcodes[opcode])stop("unsupported opcode","fetch",pc,opcode);
    };
    try {
        while(cpu.totalCycles()<tickLimit){
            auto before=cpu.totalCycles();cpu.run(1);
            if(cpu.totalCycles()==before)stop("CPU made no progress","dispatch",cpu.pc());
        }
        r.reason="tick budget";r.operation="run";
    }catch(const Stop&){}
    r.ticks=cpu.totalCycles();return r;
}
std::string describe(const Checkpoint& r){
    std::ostringstream s;s<<r.reason<<" | PC 0x"<<std::hex<<std::setw(4)<<std::setfill('0')<<r.pc
      <<" | "<<r.operation<<" 0x"<<std::setw(4)<<r.address<<" = 0x"<<std::setw(2)<<r.value
      <<std::dec<<" | "<<r.instructions<<" instructions, "<<r.ticks<<" ticks";return s.str();
}
u110::Bytes concatenateWaves(const std::vector<u110::Bytes>& waves){
    if(waves.size()!=6)throw std::runtime_error("Six U220 wave banks required");
    u110::Bytes result;result.reserve(0x300000);
    for(const auto& bank:waves){if(bank.size()!=0x80000)throw std::runtime_error("Each wave bank must be 512 KiB");result.insert(result.end(),bank.begin(),bank.end());}
    return result;
}
}
