#include "engine.h"
#include <algorithm>
#include <iostream>
#include <vector>
#include <cmath>
#include <stdexcept>
void check(bool b,const char* s){if(!b)throw std::runtime_error(s);}
void checkServicePanelAndMidiLoopback(u220::Engine& engine) {
 const auto press = [&](unsigned held, unsigned key) {
  engine.panel(static_cast<std::uint16_t>(held));
  check(engine.runMilliseconds(35), "service modifier");
  engine.panel(static_cast<std::uint16_t>(held | (1u << key)));
  check(engine.runMilliseconds(200), "service key");
  engine.panel(0);
  check(engine.runMilliseconds(750), "service screen settles");
 };
 constexpr unsigned mark = 1u << 8, jump = 1u << 9;
 press(jump, 13);               // ROM Play
 press(mark | jump, 3);         // Test Mode
 check(engine.view().lcd.row(0).find("TEST MODE") != std::string::npos, "service mode entry");
 press(jump, 0);                // LCD Contrast and MIDI LED
 check(engine.runMilliseconds(2000), "LCD diagnostic pattern settles");
 const auto panel = engine.view().lcd;
 for (unsigned row = 0; row < 2; ++row) {
  for (unsigned col = 0; col < 24; ++col)
   check(panel.visibleCell(row, col) == 0xff, "service LCD fills every cell");
 }
 for (unsigned row = 0; row < 8; ++row)
  check(panel.glyphRow(0xff, row) == 0x1f, "service character lights every dot");
 press(jump, 5);                // MIDI Test
 check(engine.view().lcd.row(1).find("Connect") != std::string::npos, "initial unplugged prompt");

 std::uint8_t byte;
 while (engine.takeMidiOut(byte)) {}
 const auto receivedBefore = engine.view().midiBytes;
 unsigned transmitted = 0;
 float left{}, right{};
 for (unsigned sample = 0; sample < 32000 * 10; ++sample) {
  check(engine.render(&left, &right, 1, 32000), "sustained MIDI loopback does not fault");
  while (engine.takeMidiOut(byte)) {
   check(engine.midi(&byte, 1), "software cable does not overflow input queue");
   ++transmitted;
  }
 }
 const auto connected = engine.view().lcd.row(1);
 check(connected.find(char(2)) != std::string::npos &&
       connected.find(char(5)) == std::string::npos, "firmware still displays the connected animation");
 check(transmitted > 10000, "sustained service MIDI traffic");
 for (unsigned sample = 0; sample < 32000 * 2; ++sample) {
  check(engine.render(&left, &right, 1, 32000), "disconnect does not fault");
  while (engine.takeMidiOut(byte)) {}
 }
 check(engine.view().midiBytes - receivedBefore == transmitted, "all looped bytes reach the UART");
 const auto disconnected = engine.view().lcd.row(1);
 check(disconnected.find(char(5)) != std::string::npos &&
       disconnected.find(char(6)) != std::string::npos, "firmware displays disconnected arrows");
}
void checkNativeEffects(std::shared_ptr<const u220::NativeRoms> roms, const u220::BatteryImage& memory) {
 constexpr unsigned edit=0, exit=2, enter=3, right=11, down=12, up=13;
 const auto config = [&](u220::Engine& engine, bool chorus, bool enabled) {
  const auto press = [&](unsigned key) {
   engine.panel(1u << key);
   check(engine.runMilliseconds(5), "effects key press");
   engine.panel(0);
   check(engine.runMilliseconds(500), "effects key settles");
  };
  for (auto key : {edit, enter, right, enter}) press(key);
  check(engine.view().lcd.row(0).rfind("Edit/Setup/Effect", 0) == 0, "open global effects page");
  if (!chorus || !enabled) press(down);
  press(right);
  if (chorus || !enabled) press(down);
  const auto switches = engine.view().lcd.row(1);
  check(switches.find(chorus && enabled ? "Chorus=On" : "Chorus=Off") != std::string::npos &&
        switches.find(!chorus && enabled ? "Reverb=On" : "Reverb=Off") != std::string::npos,
        "native effects switches have the requested settings");

  for (auto key : {exit, exit, exit, edit, right, enter, right, right, right, enter, right, right, right, enter})
   press(key);
  check(engine.view().lcd.row(1).find("Asgn=Rev") != std::string::npos, "starter part uses reverb route");
  if (chorus) press(up);
  check(engine.view().lcd.row(1).find(chorus ? "Asgn=Cho" : "Asgn=Rev") != std::string::npos,
        "native output assign selects one effect");
  for (unsigned i=0; i<4; ++i) press(exit);
 };
 constexpr unsigned rate=32000, length=rate*2;
 const auto play = [&](u220::Engine& engine) {
  constexpr unsigned block=32;
  const std::uint8_t on[]{0x90,60,100}, off[]{0x80,60,0};
  check(engine.midi(on,3), "effects note starts");
  std::vector<float> mix;
  mix.reserve(length*2);
  for (unsigned i=0; i<length; i+=block) {
   if (i==rate/10) check(engine.midi(off,3), "effects note releases");
   float out[6][block]{};
   check(engine.render(out[0],out[1],block,rate,{out[2],out[3],out[4],out[5]}), "effects audio renders");
   for (unsigned j=0; j<block; ++j) {
    for (unsigned c=0; c<2; ++c) {
     check(std::isfinite(out[c][j]) && std::abs(out[c][j])<=1.f, "DSP stereo DAC words stay in range");
     if (i+j<rate/160)
      check(std::abs(out[c][j])<.25f, "note-on routing does not produce a one-sample pop");
     mix.push_back(out[c][j]);
    }
    for (unsigned c=2; c<6; ++c) check(out[c][j]==0.f, "effects stay off the Direct jacks");
   }
  }
  check(engine.view().activeVoices == 0, "the PCM note released before the end of the capture");
  return mix;
 };
 for (bool chorus : {false, true}) {
  u220::Engine dry(roms, &memory), wet(roms, &memory);
  check(dry.bootRetained() && wet.bootRetained(), "dry and wet fixtures boot");
  config(dry, chorus, false);
  config(wet, chorus, true);
  const auto disabled = play(dry), enabled = play(wet);
  double difference=0;
  float tail=0;
  for (unsigned i=0; i<enabled.size(); ++i) {
   const double sampleDelta = double(enabled[i])-disabled[i];
   difference += sampleDelta*sampleDelta;
   if (i>=rate*2) {
    check(disabled[i]==0.f, "disabled effect leaves no tail");
    tail=std::max(tail,std::abs(enabled[i]));
   }
  }
  check(std::sqrt(difference/enabled.size())>.001, "the firmware effect switch changes the audio");
  if (!chorus) check(tail>.0005f, "the reverb tail persists after the PCM voice ends");
 }
}

void checkPcmCards(const std::shared_ptr<const u220::NativeRoms>& roms, const u220::BatteryImage& memory) {
 const auto folder = std::filesystem::path(roms->directory);
 const auto card08 = folder / "roland_u220_waverom4_(sn-u110-08).bin";
 const auto card09 = folder / "roland_u220_waverom5_(sn-u110-09).bin";
 if (!std::filesystem::is_regular_file(card08) || !std::filesystem::is_regular_file(card09)) return;
 u220::CardImages previousBanks;
 for (bool reversed : {false, true}) {
  u220::Engine engine(roms, &memory);
  check(engine.bootRetained(), "boot before inserting PCM cards");
  u220::PcmCardSlots slots;
  slots[0].path = (reversed ? card09 : card08).string();
  slots[1].path = (reversed ? card08 : card09).string();
  const auto images = u220::prepareCards(slots);
  auto duplicateSlots = slots;
  const auto duplicateImages = u220::prepareCards(duplicateSlots);
  check(duplicateImages == images, "identical validated cards share decoded storage");
  check(slots[0].mounted && slots[1].mounted && slots[reversed].number == 8 &&
        slots[!reversed].number == 9, "both raw PCM card identities are recognized");
  const auto beforeInsert = engine.view();
  auto media = u220::prepareCardMedia(*roms, slots, images);
  auto sameLayout = u220::prepareCardMedia(*roms, slots, images, 2);
  check(sameLayout->banks == media->banks && sameLayout->revision != media->revision,
        "identical card layouts share decoded banks and retain individual media revisions");
  if (reversed) check(media->banks[0] == previousBanks[1] && media->banks[1] == previousBanks[0],
                      "reversed slots reuse each decoded card");
  previousBanks = media->banks;
  engine.swapCards(media);
  check(engine.runMilliseconds(2000) && engine.view().romReads > beforeInsert.romReads &&
        engine.view().lcd.row(0) == beforeInsert.lcd.row(0), "firmware detects cards and returns to the current patch");
  const auto tap = [&](unsigned bit) {
   engine.panel(1u << bit);
   check(engine.runMilliseconds(5), "press card tone editor key");
   engine.panel(0);
   check(engine.runMilliseconds(500), "settle card tone editor key");
  };
  for (unsigned bit : {0u, 11u, 11u, 3u, 11u, 3u}) tap(bit);
  check(engine.view().lcd.row(0).find("Edit/Timbre[1]/Tone") == 0, "open firmware Tone editor");
  for (unsigned n = 0; n < 8; ++n) tap(13);
  const std::uint8_t on[]{0x90, 60, 100}, off[]{0x80, 60, 0};
  for (const auto* title : {"08-002 BELL PAD", "09-002 BRIGHT EP2"}) {
   check(engine.view().lcd.row(1).find(title) != std::string::npos, "firmware reads the card tone name");
   check(engine.midi(on, 3), "send note to card tone");
   float peak = 0;
   for (unsigned block = 0; block < 180; ++block) {
    float left[128]{}, right[128]{};
    check(engine.render(left, right, 128, 32000), "render card tone");
    for (auto sample : left) peak = std::max(peak, std::abs(sample));
   }
   check(peak > .01f, "card tone is audible");
   check(engine.midi(off, 3), "send card note off");
   for (unsigned seconds = 0; seconds < 15 && engine.view().activeVoices; ++seconds)
    check(engine.runMilliseconds(1000), "render card release");
   if (engine.view().activeVoices != 0) throw std::runtime_error(std::string(title) + " card note did not release");
   if (title[1] == '8') tap(13);
  }
  check(engine.midi(on, 3) && engine.runMilliseconds(100) &&
        engine.view().activeVoices > 0, "card tone is active before removal");
  auto empty = u220::prepareCardMedia(*roms, {}, {});
  engine.swapCards(empty);
  check(engine.midi(off, 3) && engine.runMilliseconds(3500) && engine.healthy(),
        "removing an active card preserves engine health");
 }
 std::cout << "PASS: firmware detects and plays SN-U110-08 and -09 in both U-220 sockets, including removal during a note\n";
}

// Exercise real front-panel edits and verify the entire saved record, including
// parameters beyond the twelve display characters. Part zero denotes a patch.
void checkWriteAndExchange(const std::shared_ptr<const u220::NativeRoms>& roms,
                           const u220::BatteryImage& initial, unsigned part, bool exchange,
                           bool cancel = false) {
 const bool patch = part == 0;
 const unsigned size = patch ? 80 : 32;
 const unsigned stored = patch ? 0x3000 : 0x4400;
 const unsigned temporary = patch ? 0x7430 : 0x7480 + (part - 1) * size;
 auto memory = initial;
 // Seed slot two with a valid, distinct destination for overwrite and exchange.
 std::copy_n(memory.begin() + stored, size, memory.begin() + stored + size);
 memory[stored + size] = 'Z';
 u220::Engine engine(roms, &memory);
 check(engine.bootRetained(), "Boot Write test");
 const auto key = [&](unsigned bit) {
  engine.panel(1u << bit);
  check(engine.runMilliseconds(5), "Press edit key");
  engine.panel(0);
  check(engine.runMilliseconds(350), "Settle edit key");
 };
 const auto keys = [&](std::initializer_list<unsigned> sequence) {
  for (auto bit : sequence) key(bit);
 };
 keys({0, 11});
 if (!patch) key(11);
 keys({3, 3});
 for (unsigned i = 1; i < part; ++i) key(5);
 key(13); // Increment the first character.
 if (patch) keys({2, 11, 3, 3, 13, 2, 2, 2, 2}); // Chorus 1 -> Chorus 2.
 else keys({2, 11, 11, 3, 12, 2, 2, 2}); // Level 127 -> 126.
 const auto before = engine.ram();
 const auto edited = before.begin() + temporary;
 const std::string name = patch ? "Bcoust Piano" : "B.Piano 2   ";
 check(std::equal(name.begin(), name.end(), edited), "Edit the selected name");
 check(!std::equal(edited + 12, edited + size, before.begin() + stored + 12), "Edit a sound parameter");
 keys({1, 3});
 if (!patch) key(11);
 key(3);
 if (exchange) {
  key(13);
  if (!patch) key(13); // Skip Write+Ren.
 }
 keys({11, 13, 3});
 check(engine.lcd().row(1).find("Sure?") == 0, "Confirm slot two");
 if (cancel) {
  key(12); // VALUE - declines the firmware prompt.
  const auto& after = engine.ram();
  check(std::equal(before.begin() + stored + size, before.begin() + stored + 2 * size,
                   after.begin() + stored + size), "Cancelled write preserves slot two");
  check(engine.panelLcd().row(0) == engine.lcd().row(0) &&
        engine.lcd().row(1).find("Function Completed") == std::string::npos,
        "Cancellation cannot show a saved name");
  return;
 }
 key(13);
 check(engine.runMilliseconds(550), "Allow exchange to finish");
 check(engine.lcd().row(1) == "   Function Completed.  ", "Firmware reports completion");
 check(engine.panelLcd().row(0).substr(12) == name, "Confirmation names the saved sound");
 const auto& result = engine.ram();
 check(std::equal(edited, edited + size, result.begin() + stored + size), "Destination holds edited record");
 check(std::equal(before.begin() + stored, before.begin() + stored + size, result.begin() + stored),
       "Source storage is unchanged");
 const auto expected = exchange ? before.begin() + stored + size : edited;
 check(std::equal(expected, expected + size, result.begin() + temporary), "Correct temporary record after operation");
 check(engine.runMilliseconds(2000) && engine.panelLcd().row(0) == engine.lcd().row(0),
       "Confirmation clears");
}

int main(int argc,char**argv){if(argc<2){std::cout<<"SKIP: needs owned ROM folder\n";return 77;}try{
 const auto sharedRoms = u220::prepareRoms(argv[1], 2);
 const bool only102 = argc == 3 && std::string_view(argv[2]) == "--firmware-102";
 for(unsigned rev=only102?2:0;rev<3;++rev){auto roms=u220::prepareRoms(argv[1],rev);
  check(roms->decodedWaves==sharedRoms->decodedWaves, "verified ROM revisions share the decoded PCM image");
  u220::Engine a(roms),b(roms);
  if(!a.initializeBlank() || !b.initializeBlank())throw std::runtime_error("rev "+std::to_string(rev)+" boot: "+a.view().fault+" ["+a.view().lcd.row(0)+"] ["+a.view().lcd.row(1)+"]");
  check(a.view().lcd.row(0).find("Acoust Piano")!=std::string::npos,"native piano patch display");
  if (rev == 2) {
   for (unsigned part = 0; part <= 6; ++part)
    for (bool exchange : {false, true}) checkWriteAndExchange(roms, a.ram(), part, exchange);
   checkWriteAndExchange(roms, a.ram(), 0, false, true);
   checkWriteAndExchange(roms, a.ram(), 6, true, true);
  }
  for (unsigned key : {13u, 12u}) {
   for (auto* engine : {&a, &b}) {
    engine->panel(1u << key);
    check(engine->runMilliseconds(5), "press patch selection key");
    engine->panel(0);
    check(engine->runMilliseconds(1200), "wait for patch selection");
   }
   const auto patch = a.view().lcd.row(0);
   if (key == 13u) {
    check(patch.rfind("P-02: ", 0) == 0 && patch.substr(6, 12) == std::string(12, '\0'),
          "P-02 remains blank");
   } else {
    check(patch.rfind("P-01: Acoust Piano", 0) == 0, "starter piano survives patch selection");
   }
  }
  check(!a.midiLed(), "MIDI lamp is off at idle");
  const std::uint8_t on[]{0x90,60,100},off[]{0x80,60,0};check(a.midi(on,3)&&b.midi(on,3),"MIDI queue");
  float l[256],r[256],ls[256],rs[256];double peak=0,stereoDifference=0;
  for(unsigned i=0;i<188;++i){check(a.render(l,r,256,48000),"48k rendering");check(b.render(ls,rs,73,48000)&&b.render(ls+73,rs+73,183,48000),"split block rendering");
   for(unsigned j=0;j<256;++j){check(std::isfinite(l[j]) && std::isfinite(r[j]),"finite audio");check(l[j]==ls[j] && r[j]==rs[j],"partition invariance");peak=std::max(peak,std::abs(double(l[j])));stereoDifference=std::max(stereoDifference,std::abs(double(l[j]-r[j])));}
  }
  // The idle equivalent must keep CPU, MIDI, PCM and IC25 time identical,
  // including fractional clocks at a non-native host rate.
  check(a.advanceWithoutOutput(4093, 44100), "advance the paused host without buffers");
  for (unsigned left = 4093; left;) {
   const auto count = std::min(left, 256u);
   check(b.render(ls, rs, count, 44100), "advance the reference with buffers");
   left -= count;
  }
  std::array<std::array<float, 256>, 4> aDirect{}, bDirect{};
  u220::DirectOutputs aOutputs{}, bOutputs{};
  for (unsigned channel = 0; channel < aOutputs.size(); ++channel) {
   aOutputs[channel] = aDirect[channel].data();
   bOutputs[channel] = bDirect[channel].data();
  }
  check(a.render(l, r, 256, 48000, aOutputs) && b.render(ls, rs, 256, 48000, bOutputs) &&
        std::equal(l, l + 256, ls) && std::equal(r, r + 256, rs) && aDirect == bDirect &&
        a.ram() == b.ram() && a.view().ticks == b.view().ticks &&
        a.lcd().samePanelContent(b.lcd()), "first resumed block and firmware state match on all six outputs");
  const auto activity = a.view().lcd;
  check(activity.visibleCell(1, 5) == 0, "firmware writes the channel activity glyph");
  constexpr std::uint8_t midiNoteGlyph[] {0x06, 0x05, 0x04, 0x04, 0x0c, 0x1c, 0x08, 0x00};
  for (unsigned row = 0; row < 8; ++row)
   check(activity.glyphRow(0, row) == midiNoteGlyph[row], "channel activity glyph matches CGRAM");
  check(a.midiLed(), "MIDI lamp lights during the held note");
  check(peak>.01 && peak<2,"native note has bounded audible output");check(a.midi(off,3),"note off queued");check(a.runMilliseconds(3000),"native release executes");check(a.view().activeVoices==0,"all voices released");
  check(!a.midiLed(), "MIDI lamp turns off after release");
  check(a.view().lcd.visibleCell(1, 5) == '1', "receive channel digits return after release");
  check(a.runMilliseconds(7000), "allow the effects tail to decay");
  check(a.render(l,r,256,48000),"render after release");for(auto v:l)check(v==0,"exact silence after the effects tail");
  std::uint8_t flood[2049]{};check(!a.midi(flood,sizeof(flood)),"oversized MIDI queue refuses");
  if (rev==2) {
   checkNativeEffects(roms, b.ram());
   checkPcmCards(roms, b.ram());
  }
  checkServicePanelAndMidiLoopback(a);
  std::cout<<"PASS revision 1.0"<<rev<<": boot, initialized piano, MIDI note/release, stereo mixer, partition and output-free invariance, LCD glyphs, MIDI LED, service MIDI connect/loop/disconnect; peak="<<peak<<" difference="<<stereoDifference<<"\n";
 }
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
