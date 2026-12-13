#include "catalog.h"
#include "prototype.h"
#include <iostream>
int main(int argc,char**argv){try{
    if(argc<2 || argc>3)throw std::runtime_error("Usage: u220_probe ROM_FOLDER [0|1|2] (default firmware 1.02)");
    unsigned revision=2;if(argc==3){std::string a=argv[2];if(a!="0" && a!="1" && a!="2")throw std::runtime_error("Revision must be 0, 1 or 2");revision=unsigned(a[0]-'0');}
    auto images=u110::loadRoms(argv[1],u220::catalog(revision));
    std::vector<u110::Bytes> waves;for(unsigned i=1;i<images.size();++i)waves.push_back(std::move(images[i].bytes));
    auto storage=u220::concatenateWaves(waves);
    std::cout<<"Validated firmware 1.0"<<revision<<" and six wave banks ("<<storage.size()<<" bytes).\n"
             <<u220::describe(u220::resetProbe(images[0].bytes))<<"\nReset lower-bank hypothesis only. Boot, panel, MIDI and audio are not established.\n";
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
