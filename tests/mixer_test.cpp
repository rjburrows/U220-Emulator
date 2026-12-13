#include <array>
#include <initializer_list>
#include "roland_u220_ic25.h"
#include <iostream>
int main(){std::array<std::uint8_t,0x20000> rom{};for(unsigned v=0;v<32;++v){auto a=roland_u220::IC25_VOICE_TABLE+v*6;rom[a]=std::uint8_t(v*4);rom[a+1]=std::uint8_t(v*4+1);rom[a+3]=std::uint8_t(v*4+2);rom[a+5]=std::uint8_t(v*4+3);}
 roland_u220::ic25_mixer m;m.reset(rom.data());auto put=[&](unsigned a,unsigned word){m.write(0,word>>16);m.write(1,word>>8);m.write(2,word);m.write(6,a);};
 put(80,0x1a);put(81,0x34);put(82,0x1e<<9);put(83,0x18<<9);float gains[roland_u220::NUM_BUSES];m.voice_gains(20,gains);
 if(gains[roland_u220::BUS_DRY_L]!=1 || gains[roland_u220::BUS_DIR1_R]!=2 || gains[roland_u220::BUS_DRY_R]!=0)return 1;
 m.write(10,83);if(m.read(0)!=0 || m.read(1)!=0x30 || m.read(2)!=0)return 2;
 std::cout<<"PASS: IC25 gain/destination words remain separate; stereo routing and program readback\n";}
