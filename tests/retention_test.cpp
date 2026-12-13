#include "engine.h"
#include <iostream>
#include <stdexcept>
#include <algorithm>
#include <cmath>
void check(bool b,const char* why){if(!b)throw std::runtime_error(why);}
int main(int argc,char**argv){if(argc<2)return 77;try{
 const bool only102 = argc == 3 && std::string_view(argv[2]) == "--firmware-102";
 for(unsigned revision=only102?2:0;revision<3;++revision){auto roms=u220::prepareRoms(argv[1],revision);u220::Engine e(roms);check(e.initializeBlank(),"initialize");
  auto tap=[&](unsigned bit){e.panel(1u<<bit);check(e.runMilliseconds(5),"short press");e.panel(0);check(e.runMilliseconds(1200),"panel response");};
  for(unsigned bit:{0u,11u,3u,3u,13u,2u,2u,2u})tap(bit);
  check(e.view().lcd.row(0).find("Bcoust Piano")!=std::string::npos,"firmware renames temporary patch");
  auto saved=e.ram();u220::Engine restored(roms,&saved);check(restored.bootRetained(),"retained boot");if(restored.view().lcd.row(0).find("Bcoust Piano")==std::string::npos)throw std::runtime_error("retained rev "+std::to_string(revision)+": ["+restored.view().lcd.row(0)+"] ["+restored.view().lcd.row(1)+"]");
  unsigned char on[]{0x90,60,100},off[]{0x80,60,0};restored.midi(on,3);float l[256],r[256];float peak=0;for(unsigned i=0;i<63;++i){check(restored.render(l,r,256,32000),"restored playback");for(float v:l)peak=std::max(peak,std::abs(v));}check(peak>.01,"restored sound audible");restored.midi(off,3);check(restored.runMilliseconds(3000) && restored.view().activeVoices==0,"restored native release");
  // Write the edited patch using original Data menus, then select away and back.
  for(unsigned bit:{1u,3u,3u,3u,13u,2u,2u,2u}){restored.panel(1u<<bit);check(restored.runMilliseconds(5),"write press");restored.panel(0);check(restored.runMilliseconds(1200),"write response");}
  auto stored=restored.ram();u220::Engine browse(roms,&stored);check(browse.bootRetained(),"stored patch boot");
  auto key=[&](unsigned bit){browse.panel(1u<<bit);check(browse.runMilliseconds(5),"browse press");browse.panel(0);check(browse.runMilliseconds(1200),"browse release");};
  key(13);check(browse.view().lcd.row(0).rfind("P-02",0)==0,"VALUE up selects P02");key(12);if(browse.view().lcd.row(0).find("Bcoust Piano")==std::string::npos)throw std::runtime_error("write/browse rev "+std::to_string(revision)+": ["+browse.view().lcd.row(0)+"]");
  const std::uint8_t selectTwo[]{0xcf,1},selectOne[]{0xcf,0};check(browse.midi(selectTwo,2) && browse.runMilliseconds(1200),"program change two");check(browse.view().lcd.row(0).rfind("P-02",0)==0,"control-channel MIDI selects P02");check(browse.midi(selectOne,2) && browse.runMilliseconds(1200),"program change one");check(browse.view().lcd.row(0).find("Bcoust Piano")!=std::string::npos,"control-channel MIDI restores edited P01");
  key(13);auto selected=browse.ram();u220::Engine selectedRestore(roms,&selected);check(selectedRestore.bootRetained() && selectedRestore.view().lcd.row(0).rfind("P-02",0)==0,"selected patch number retained");
  std::cout<<"PASS 1.0"<<revision<<": 5ms cap pulses, firmware rename/write, SRAM reboot, native audio/release, panel/MIDI patch selection and selected-patch restore\n";
 }
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
