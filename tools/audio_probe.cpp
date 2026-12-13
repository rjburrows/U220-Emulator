#include "engine.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <vector>
void word(std::ostream&o,unsigned n,unsigned bytes){for(unsigned i=0;i<bytes;++i)o.put(char(n>>(8*i)));}
int main(int argc,char**argv){try{if(argc!=3)throw std::runtime_error("Usage: u220_audio_probe ROM_FOLDER NEW_WAV_FILE");if(std::filesystem::exists(argv[2]))throw std::runtime_error("Refusing to overwrite existing WAV");
 u220::Engine e(u220::prepareRoms(argv[1]));if(!e.initializeBlank())throw std::runtime_error("Boot failed: "+e.view().fault);
 constexpr unsigned rate=32000;std::vector<float> left,right;
 auto run=[&](unsigned n){auto start=left.size();left.resize(start+n);right.resize(start+n);if(!e.render(left.data()+start,right.data()+start,n,rate))throw std::runtime_error(e.view().fault);};
 for(unsigned key:{60u,64u,67u,72u}){std::uint8_t on[]{0x90,std::uint8_t(key),100},off[]{0x80,std::uint8_t(key),0};e.midi(on,3);run(16000);e.midi(off,3);run(8000);}run(64000);
 double peak=0;for(auto sample:left)peak=std::max(peak,std::abs(double(sample)));if(peak<.001)throw std::runtime_error("No native mix audio");
 std::ofstream out(argv[2],std::ios::binary);if(!out)throw std::runtime_error("Cannot create WAV");unsigned size=unsigned(left.size()*4);out.write("RIFF",4);word(out,36+size,4);out.write("WAVEfmt ",8);word(out,16,4);word(out,1,2);word(out,2,2);word(out,rate,4);word(out,rate*4,4);word(out,4,2);word(out,16,2);out.write("data",4);word(out,size,4);
 for(unsigned i=0;i<left.size();++i)for(float sample:{left[i],right[i]})word(out,unsigned(std::int16_t(std::clamp(sample*.65f,-1.f,1.f)*32767)),2);
 if(!out)throw std::runtime_error("WAV write failed");std::cout<<"Native initialized piano, dry stereo mix; peak="<<peak<<", final active voices="<<e.view().activeVoices<<", frames="<<left.size()<<"\n";
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
