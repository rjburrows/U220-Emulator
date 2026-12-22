#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>
#include "../plugin/StateCodec.h"
#include "../plugin/StandaloneStateFile.h"
#include "../plugin/Processor.h"
#include "../plugin/PanelLayout.h"
#include "../src/catalog.h"
#include <thread>
#include <chrono>
#include <atomic>
#include <cstdlib>
#if JUCE_MAC
#include <mach/mach.h>
#endif
thread_local bool countAllocations=false;
thread_local unsigned allocations=0;
void* operator new(std::size_t n){if(countAllocations)++allocations;if(auto* p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void operator delete(void* p)noexcept{std::free(p);}
void* operator new[](std::size_t n){return ::operator new(n);}
void operator delete[](void* p)noexcept{::operator delete(p);}
void check(bool b,const char* s){if(!b)throw std::runtime_error(s);}
int runStateCodecTests();
void runFactoryHostTest(const char*,const char*,bool allFirmware=true);
void checkSettings(juce::AudioProcessor&);
void checkFirmwareFiltering(const char*);
void checkStartupPersistence(const char*);
void checkIdleService(const char*);
void measureIdleHandoff(const char*, bool extended = false);
void testDefaultStore();
void testUserDefaults(const char*);
void testAuDirectInput(const char*, const char*);
void runNativeSysexTest(const char*,const char*);
int lcdPixelX(unsigned column,float dotOffset) {
 using namespace u220::panel;
 return juce::roundToInt(lcdTextLeft+float(column)*lcdCellPitch+dotOffset-.5f);
}
constexpr int lcdRow0DotY=u220::panel::faceplateTop+u220::panel::lcdTop+21;
constexpr int lcdRow1DotY=lcdRow0DotY+35;
constexpr int midiLedSampleX=u220::panel::midiLedX+12, midiLedSampleY=u220::panel::midiLedY+2;
void checkPausedPanelTap(const char* romFolder) {
    Processor processor;
    processor.prepareToPlay(48000, 256);
    processor.selectFirmware(juce::String::fromUTF8(romFolder), 2);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (processor.session.busy && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));

    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    processor.processBlock(audio, midi);
    const auto patch = [&] {
        PanelDisplay frame;
        check(processor.session.display(frame), "panel frame available");
        return frame.lcd.row(0).substr(0, 4);
    };
    check(patch() == "P-01", "paused tap starts on P-01");
    const auto originalFrame = processor.session.displayRevision();
    processor.session.publish(processor.gain.load());
    check(originalFrame && originalFrame == processor.session.displayRevision(),
          "unchanged LCD and LED do not publish a duplicate frame");

    std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditorAndMakeActive());
    const auto press = [](juce::Button& key) {
        const auto pos = key.getLocalBounds().getCentre().toFloat();
        const auto now = juce::Time::getCurrentTime();
        juce::MouseEvent event(juce::Desktop::getInstance().getMainMouseSource(), pos,
                               juce::ModifierKeys::leftButtonModifier, 1, 0, 0, 0, 0,
                               &key, &key, now, pos, now, 1, false);
        static_cast<juce::Component&>(key).mouseDown(event);
        check(key.isDown(), "pointer press engages key");
        return event;
    };
    auto& up = dynamic_cast<juce::Button&>(*editor->findChildWithID("panel.key.13"));
    editor->setVisible(true);
    auto interrupted = press(up);
    editor->setVisible(false);
    check(!up.isDown(), "hiding the editor cancels an interrupted press");
    static_cast<juce::Component&>(up).mouseUp(interrupted);
    editor->setVisible(true);
    for (int block = 0; block < 250; ++block) processor.processBlock(audio, midi);
    check(patch() == "P-01", "late release cannot replay a cancelled press");
    const auto tap = [&](unsigned bit, const char* expected) {
        auto* button = dynamic_cast<juce::Button*>(editor->findChildWithID("panel.key." + juce::String(bit)));
        check(button && button->isEnabled(), "Value control is enabled");
        static_cast<juce::Component&>(*button).mouseUp(press(*button));
        check(!button->isDown(), "pointer release resets key");
        // Logic can resume after the entire gesture has finished.
        for (int block = 0; block < 250; ++block) processor.processBlock(audio, midi);
        check(patch() == expected, "a complete between-block Value tap reaches firmware exactly once");
    };
    tap(13, "P-02");
    check(processor.session.displayRevision() != originalFrame, "patch change publishes a new frame");
    tap(12, "P-01");
    processor.editorBeingDeleted(editor.get());
    // No idle worker in this fixture. Exercise malformed messages and mixed
    // traffic against the same single firmware owner as the audio callback.
    const auto capacity = processor.session.midiInputSpace();
    const std::uint8_t truncated[]{0x90, 60};
    const std::uint8_t badData[]{0xb0, 1, 0x90};
    check(midi.addEvent(truncated, sizeof truncated, 0) && midi.addEvent(badData, sizeof badData, 0),
          "queue malformed host events");
    juce::AudioBuffer<float> oneFrame(2, 1);
    processor.processBlock(oneFrame, midi);
    check(processor.session.midiInputSpace() == capacity, "malformed messages never enter firmware");

    const std::uint8_t controller[]{0xb0, 1, 0};
    while (processor.session.midiInputSpace() > 8)
        check(processor.session.midi(controller, sizeof controller), "fill UART with complete controllers");
    const std::uint8_t request[]{0xf0, 0x41, 0x10, 0x2b, 0x11, 0, 0, 0, 0, 0, 0x10, 0x70, 0xf7};
    const auto submitted = processor.sysexPorts.view().submitted;
    check(processor.sysexPorts.hostInput(request, sizeof request), "queue request behind busy MIDI input");
    processor.requestAudition();
    midi.addEvent(juce::MidiMessage::programChange(2, 0), 0);
    processor.processBlock(oneFrame, midi);
    check(processor.sysexDeferrals == 1 && processor.sysexPorts.hasPendingInput() &&
          processor.sysexPorts.view().submitted == submitted,
          "busy UART defers SysEx without dropping the frame");
    for (int i = 0; i < 400; ++i) processor.processBlock(audio, midi);
    const auto view = processor.sysexPorts.view();
    check(view.submitted == submitted + 1 && !view.inputError && !processor.transferBusy() &&
          processor.session.midiInputEmpty() && !processor.session.fault,
          "mixed traffic drains with exactly one SysEx submission");
    std::cout << "PASS: paused panel taps, display publication and mixed MIDI pressure\n";
}

void checkPanelInputPrecedence() {
    PanelInput panel;
    constexpr auto valueUp = std::uint16_t(1 << 13);
    constexpr auto mark = std::uint16_t(1 << 8);
    constexpr auto enter = std::uint16_t(1 << 3);
    panel.set(valueUp, false, 0, valueUp);
    panel.set(mark | enter, true, mark, 0);
    panel.set(0, false, 0, 0);
    const auto event = panel.take();
    check(event.tap == valueUp && event.keys() == (mark | enter) && event.cancelled == mark,
          "a captured chord takes precedence over a released tap");
    check(!panel.pending(), "panel events are consumed exactly once");
}

void checkPanelChords(juce::AudioProcessor& processor) {
 using namespace u220::panel;
 std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditorAndMakeActive());
 const auto key=[&](unsigned bit) -> juce::Button& {
  auto* button=dynamic_cast<juce::Button*>(editor->findChildWithID("panel.key."+juce::String(bit)));
  check(button && button->isEnabled(),"panel chord key is available");
  return *button;
 };
 juce::AudioBuffer<float> audio(2,256);
 juce::MidiBuffer midi;
 const auto render=[&](unsigned blocks){
  for(unsigned i=0;i<blocks;++i) processor.processBlock(audio,midi);
 };
 const auto lcd=[&] {
  // Compare the screen heading. The ROM Play status blinks at the right end.
  return editor->createComponentSnapshot({lcdLeft,faceplateTop+lcdTop,290,48});
 };
 const auto samePixels=[](const juce::Image& first,const juce::Image& second){
  for(int y=0;y<first.getHeight();++y)
   for(int x=0;x<first.getWidth();++x)
    if(first.getPixelAt(x,y)!=second.getPixelAt(x,y)) return false;
  return true;
 };
 const auto click=[&](unsigned bit,bool command){
  auto& button=static_cast<juce::Component&>(key(bit));
  const auto point=button.getLocalBounds().toFloat().getCentre();
  const auto now=juce::Time::getCurrentTime();
  const auto mouse=juce::Desktop::getInstance().getMainMouseSource();
  const int modifier=command?juce::ModifierKeys::commandModifier:0;
  button.mouseDown({mouse,point,juce::ModifierKeys(modifier|juce::ModifierKeys::leftButtonModifier),
                    0.f,0.f,0.f,0.f,0.f,&button,&button,now,point,now,1,false});
  button.mouseUp({mouse,point,juce::ModifierKeys(modifier),
                  0.f,0.f,0.f,0.f,0.f,&button,&button,now,point,now,1,false});
 };
 const auto cap=[&](unsigned bit){
  const auto bounds=key(bit).getBounds();
  const auto image=editor->createComponentSnapshot(bounds);
  return image.getPixelAt(bounds.getWidth()/2,bounds.getHeight()/2);
 };
 const auto referencePress=[&](std::initializer_list<unsigned> held,unsigned trigger){
  for(auto bit:held) key(bit).setState(juce::Button::buttonDown);
  render(10);
  key(trigger).setState(juce::Button::buttonDown);
  render(40);
  key(trigger).setState(juce::Button::buttonNormal);
  for(auto bit:held) key(bit).setState(juce::Button::buttonNormal);
  render(200);
 };

 constexpr unsigned mark=8,jump=9,enter=3,exit=2,valueUp=13;
 const auto normal=lcd();
 const auto jumpIdle=cap(jump),markIdle=cap(mark);
 for(unsigned bit:{0u,1u,2u,3u,4u,5u,10u,11u,12u,13u}){
  const auto idle=cap(bit);
  click(bit,true);
  check(cap(bit)==idle,"Command-click leaves ordinary keys unlatched");
  render(35);
 }
 check(samePixels(normal,lcd()),"Command-click on ordinary keys sends no panel press");

 click(jump,true);
 check(cap(jump)!=jumpIdle,"Command-click highlights JUMP");
 click(jump,true);
 check(cap(jump)==jumpIdle,"a second Command-click releases the modifier");
 render(50);
 check(samePixels(normal,lcd()),"cancelled chord leaves the firmware on its play screen");

 referencePress({jump},valueUp);
 const auto romPlay=lcd();
 check(!samePixels(normal,romPlay),"hardware-style Jump and Value Up opens ROM Play");
 for(unsigned i=0;i<3;++i) referencePress({},exit);
 check(samePixels(normal,lcd()),"Exit returns to the original patch screen");

 click(jump,true);
 click(valueUp,false);
 render(200);
 check(samePixels(romPlay,lcd()),"a rapid two-key chord survives until the audio callback");
 check(cap(jump)==jumpIdle,"two-key chord clears the held key after release");
 referencePress({mark,jump},enter);
 const auto testMode=lcd();
 check(!samePixels(romPlay,testMode),"hardware-style Mark, Jump and Enter opens Test Mode");
 referencePress({mark},enter);
 const auto effectTest=lcd();
 check(!samePixels(testMode,effectTest),"hardware-style Mark and Enter opens Effect Test");
 referencePress({mark,jump},exit);
 referencePress({mark,jump},enter);
 check(samePixels(testMode,lcd()),"hardware-style combination reopens Test Mode");

 click(jump,true);
 render(1); // Let the old modifier enter the firmware's debounce window.
 click(mark,true);
 check(cap(jump)==jumpIdle && cap(mark)!=markIdle,"MARK replaces the held JUMP key");
 click(valueUp,true);
 check(cap(mark)!=markIdle,"a normal panel key cannot replace the held modifier");
 click(enter,false);
 render(200);
 check(samePixels(effectTest,lcd()),"the replacement sends only MARK and ENTER to the firmware");
 check(cap(mark)==markIdle && cap(jump)==jumpIdle,"the normal click releases the modifier");

 processor.editorBeingDeleted(editor.get());
 std::cout<<"PASS: real editor restricts Command-click to one modifier and delivers native two-key chords"<<std::endl;
}

void checkMidiOverload(juce::AudioProcessor& processor, juce::AudioBuffer<float>& buffer) {
 juce::MidiBuffer midi;
 const auto render = [&](unsigned blocks) {
  float peak = 0.f;
  for (unsigned i = 0; i < blocks; ++i) {
   processor.processBlock(buffer, midi);
   peak = std::max(peak, buffer.getMagnitude(0, buffer.getNumSamples()));
  }
  return peak;
 };
 const auto holdC4 = [&] {
  midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);
  midi.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)), 0);
  check(render(16) > .01f, "overload fixture starts an audible held note");
 };
 const auto queueControllers = [&](unsigned count) {
  for (unsigned i = 0; i < count; ++i)
   midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 0), 0);
 };
 const auto checkRecovery = [&] {
  render(1900);
  check(render(8) == 0.f, "overload releases held notes and the effects tail decays");
  midi.addEvent(juce::MidiMessage::noteOn(1, 67, juce::uint8(100)), 0);
  check(render(16) > .01f, "new notes play after overload without Warm Boot");
  midi.addEvent(juce::MidiMessage::noteOff(1, 67), 0);
  render(1900);
  check(render(8) == 0.f, "sustain remains clear after recovery");
 };

 holdC4();
 queueControllers(540);
 render(1);
 checkRecovery();

 holdC4();
 for (unsigned block = 0; block < 2; ++block) {
  queueControllers(450); // Each block fits the host event limit, but the UART falls behind.
  render(1);
 }
 checkRecovery();

 std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditorAndMakeActive());
 auto* tools = dynamic_cast<juce::Button*>(editor->findChildWithID("menu.tools"));
 check(tools, "overload test has the Tools menu");
 tools->onClick();
 auto* overlay = editor->findChildWithID("settings.dialog");
 auto* toolsPage = overlay ? overlay->findChildWithID("settings.page.2") : nullptr;
 auto* diagnostics = toolsPage ? dynamic_cast<juce::Label*>(toolsPage->findChildWithID("tools.diagnostics")) : nullptr;
 check(diagnostics && diagnostics->getText().contains("Audio fault: No | MIDI overload recoveries: 2"),
       "both overload sources recover without latching an audio fault");
 processor.editorBeingDeleted(editor.get());
 std::cout << "PASS: host event budget and UART overload recover held notes and sustain\n";
}

void checkCardSession(Processor& processor, const char* romFolder) {
 const auto folder = juce::File(juce::String(romFolder));
 const auto first = folder.getChildFile("roland_u220_waverom4_(sn-u110-08).bin");
 const auto second = folder.getChildFile("roland_u220_waverom5_(sn-u110-09).bin");
 if (!first.existsAsFile() || !second.existsAsFile()) return;
 const auto wait = [](Processor& unit) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(15);
  while (unit.session.busy && std::chrono::steady_clock::now() < end)
   std::this_thread::sleep_for(std::chrono::milliseconds(2));
  check(!unit.session.busy, "card worker finishes");
 };
 const auto cards = [](Processor& unit) {
  u220::PcmCardSlots slots;
  std::uint64_t revision = UINT64_MAX;
  unit.session.updateCardSlots(revision, slots);
  return slots;
 };
 const auto choose = [&](unsigned slot, const juce::File& file) {
  const auto request = processor.session.requestCard(slot, file == juce::File{} ? std::string{} :
                                                    file.getFullPathName().toStdString());
  check(request != 0, "queue card change");
  wait(processor);
  return request;
 };
 juce::AudioBuffer<float> audio(2, 256);
 juce::MidiBuffer midi;
 auto callback = [&] {
  allocations = 0;
  countAllocations = true;
  processor.processBlock(audio, midi);
  countAllocations = false;
  check(allocations == 0 && !processor.session.fault, "adopt card change without allocating or faulting");
 };
 const auto generation = processor.session.audioGeneration();
 check(generation && !processor.session.requestCard(2, first.getFullPathName().toStdString()),
       "invalid third slot is refused");
 const auto inserted = choose(0, first);
 check(processor.session.cardResult(inserted).outcome == NativeSession::CardOutcome::succeeded,
       "card insertion reports a successful result");
 callback();
 check(cards(processor)[0].number == 8 && cards(processor)[0].mounted, "first card mounts");
 juce::TemporaryFile alias(".rom");
 check(first.copyFileTo(alias.getFile()), "create private alias for duplicate test");
 const auto duplicate = choose(1, alias.getFile());
 check(processor.status().contains("already assigned to slot 1") && cards(processor)[1].path.empty(),
       "duplicate is refused by content while preserving slots");
 processor.session.reportError("Another operation changed the status line");
 const auto duplicateResult = processor.session.cardResult(duplicate);
 check(duplicateResult.outcome == NativeSession::CardOutcome::failed &&
       duplicateResult.detail.find("already assigned to slot 1") != std::string::npos,
       "card failure details survive a status line change");
 check(processor.session.cardResult(inserted).outcome == NativeSession::CardOutcome::cancelled,
       "a superseded request cannot read a later request's failure");
 choose(1, second);
 choose(0, folder.getChildFile("roland_t110_u110_u220_waverom0.bin"));
 check(processor.status().contains("Unrecognized PCM card image") && cards(processor)[0].mounted,
       "illegal replacement keeps the original card");
 juce::MemoryBlock state;
 processor.getStateInformation(state);
 SavedSound saved;
 juce::String error;
 check(decodeSound(state.getData(), int(state.getSize()), saved, error) &&
       saved.cards[0].number == 8 && saved.cards[1].number == 9,
       "a paused host saves both accepted assignments");
 callback();
 check(processor.session.audioGeneration() == generation, "insertion leaves the live firmware running");

 saved.cards[0].path = folder.getChildFile("missing-card.rom").getFullPathName().toStdString();
 auto unresolved = encodeSound(saved);
 Processor restored;
 restored.prepareToPlay(48000, 256);
 restored.setStateInformation(unresolved.getData(), int(unresolved.getSize()));
 wait(restored);
 restored.processBlock(audio, midi);
 const auto restoredSlots = cards(restored);
 check(restored.session.loaded && !restoredSlots[0].mounted && restoredSlots[0].number == 8 &&
       restoredSlots[1].mounted && restored.status().contains("PCM slot 1 unavailable (File missing)"),
       "restore keeps the available card and identifies the missing card");
 const auto digest = restoredSlots[0].sha256;
 check(!restored.session.requestCard(0, first.getFullPathName().toStdString(), "stale"),
       "stale locate dialog rejected");
 const auto relink = [&](const juce::File& file) {
  auto ticket = restored.session.requestCard(0, file.getFullPathName().toStdString(), digest);
  check(ticket != 0, "queue identity-checked relink");
  wait(restored);
  restored.processBlock(audio, midi);
  return restored.session.cardResult(ticket).outcome;
 };
 check(relink(second) == NativeSession::CardOutcome::failed &&
       cards(restored)[0].path == saved.cards[0].path, "wrong media leaves reference untouched");
 check(relink(alias.getFile()) == NativeSession::CardOutcome::succeeded &&
       cards(restored)[0].mounted && cards(restored)[0].sha256 == digest, "renamed card relinks by digest");
 restored.getStateInformation(state);
 check(decodeSound(state.getData(), int(state.getSize()), saved, error) &&
       saved.cards[0].path == alias.getFile().getFullPathName().toStdString(), "relinked path persists");
 restored.warmBoot();
 wait(restored);
 restored.processBlock(audio, midi);
 check(cards(restored)[1].mounted, "warm boot keeps the card mounted");

 choose(1, juce::File{});
 choose(0, second);
 callback();
 check(cards(processor)[0].number == 9 && cards(processor)[1].path.empty(),
       "replace a card and eject the other slot");
 choose(0, juce::File{});
 callback();
 check(!cards(processor)[0].mounted && processor.session.audioGeneration() == generation,
       "eject leaves the live firmware running");
 std::cout << "PASS: two-slot controls, card worker, duplicate and illegal-image handling, state restore and allocation-free media adoption\n";
}

// Optional ROM-backed soak. Use a single processor so leaked generations,
// editors and card images accumulate instead of being hidden by teardown.
void checkSessionSoak(const char* folder) {
    Processor unit;
    const auto path = juce::String::fromUTF8(folder);
    const auto card = juce::File(path).getChildFile("roland_u220_waverom4_(sn-u110-08).bin");
    check(card.existsAsFile(), "soak requires the SN-U110-08 wave image");
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    unit.prepareToPlay(48000, 256);
    const auto finish = [&] {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (unit.session.busy && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        check(!unit.session.busy, "soak worker timeout");
        unit.processBlock(audio, midi);
        check(unit.session.loaded && !unit.session.fault, "soak firmware health");
    };
    unit.selectFirmware(path, 2);
    finish();
    juce::MemoryBlock saved;
    unit.getStateInformation(saved);
    check(saved.getSize() > 0, "soak initial state");
   #if JUCE_MAC
    std::uint64_t baseline = 0;
   #endif
    for (int cycle = 1; cycle <= 32; ++cycle) {
        const auto old = unit.session.audioGeneration();
        if (cycle % 4 == 0) unit.selectFirmware(path, 2);
        else unit.setStateInformation(saved.getData(), int(saved.getSize()));
        finish();
        check(unit.session.audioGeneration() != old, "soak adopts replacement engine");
        // A synthetic read request exercises the firmware without writing a bank.
        const std::uint8_t request[]{0xf0,0x41,0x10,0x2b,0x11,0,0,0,0,0,0x10,0x70,0xf7};
        const auto submitted = unit.sysexPorts.view().submitted;
        check(unit.sysexPorts.hostInput(request, sizeof(request)), "soak SysEx ingress");
        for (int i = 0; i < 500 && unit.transferBusy(); ++i) unit.processBlock(audio, midi);
        check(!unit.transferBusy() && unit.sysexPorts.view().submitted == submitted + 1 &&
              !unit.sysexPorts.interruption(), "soak firmware submission and settling");
        if (cycle % 4 == 0) {
            auto fresh = std::make_unique<Processor>();
            fresh->prepareToPlay(48000, 256);
            fresh->setStateInformation(saved.getData(), int(saved.getSize()));
            const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(20);
            while (fresh->session.busy && std::chrono::steady_clock::now() < until) juce::Thread::sleep(5);
            fresh->processBlock(audio, midi);
            check(fresh->session.loaded && !fresh->session.fault && !fresh->recoveryTicket(),
                  "fresh processor restores independently");
        }
        for (const bool insert : {true, false}) {
            const auto ticket = unit.session.requestCard(cycle % 2, insert ? card.getFullPathName().toStdString()
                                                                         : std::string{});
            finish();
            check(ticket && unit.session.cardResult(ticket).outcome == NativeSession::CardOutcome::succeeded,
                  "soak mount and eject");
            std::unique_ptr<juce::AudioProcessorEditor> editor(unit.createEditorAndMakeActive());
            check(editor != nullptr, "soak creates editor");
            unit.editorBeingDeleted(editor.get());
        }
       #if JUCE_MAC
        if (cycle % 8 == 0) {
            mach_task_basic_info_data_t info{};
            mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
            check(task_info(mach_task_self(), MACH_TASK_BASIC_INFO,
                            reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS, "read resident size");
            if (!baseline) baseline = info.resident_size;
            std::cout << cycle << " cycles, resident bytes " << info.resident_size << std::endl;
            check(info.resident_size <= baseline + 64ull * 1024 * 1024, "soak resident growth exceeds 64 MiB");
        }
       #endif
    }
    std::cout << "PASS: 32 reloads, 32 SysEx requests, 8 new instances, 64 card operations and editor lifetimes\n";
}

#if JUCE_MAC
void checkHostedClick();
#endif
void checkRecoveryControls(const char*);
void testStateCompatibility(const char*);
void runReleaseBenchmark(const char*, const char*);
int main(int argc,char**argv){try{check(runStateCodecTests()==0,"state codec tests");juce::ScopedJuceInitialiser_GUI gui;
 if(argc==4 && std::string_view(argv[1])=="--release-benchmark"){runReleaseBenchmark(argv[2],argv[3]);return 0;}
 if(argc==3 && std::string_view(argv[1])=="--recovery-preview"){checkRecoveryControls(argv[2]);return 0;}
 if(argc==3 && std::string_view(argv[1])=="--compatibility"){testStateCompatibility(argv[2]);return 0;}
#if JUCE_MAC
 if(argc==2 && std::string_view(argv[1])=="--hosted-click"){checkHostedClick();return 0;}
#endif
 if((argc==3 || argc==4) && std::string_view(argv[1])=="--au-direct"){testAuDirectInput(argv[2],argc==4?argv[3]:nullptr);return 0;}
 if(argc==3 && std::string_view(argv[1])=="--user-defaults"){testUserDefaults(argv[2]);return 0;}
 if(argc==3 && std::string_view(argv[1])=="--panel-midi"){
  Processor processor;
  processor.prepareToPlay(48000,256);
  processor.selectFirmware(juce::String::fromUTF8(argv[2]),2);
  const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(20);
  while(processor.session.busy && std::chrono::steady_clock::now()<deadline)
   std::this_thread::sleep_for(std::chrono::milliseconds(5));
  juce::AudioBuffer<float> audio(2,256);
  juce::MidiBuffer midi;
  processor.processBlock(audio,midi);
  check(processor.session.loaded && !processor.session.fault,"firmware ready for panel and MIDI tests");
  checkMidiOverload(processor,audio);
  checkPanelChords(processor);
  return 0;
 }
 if(argc==3 && std::string_view(argv[1])=="--panel-tap"){checkPausedPanelTap(argv[2]);return 0;}
 if(argc==3 && std::string_view(argv[1])=="--idle-service"){checkIdleService(argv[2]);return 0;}
 if(argc==3 && std::string_view(argv[1])=="--cards"){
  auto processor = std::make_unique<Processor>();
  processor->prepareToPlay(48000,256);
  processor->selectFirmware(juce::String::fromUTF8(argv[2]),2);
  for (int i=0; i<4000 && processor->session.busy; ++i) juce::Thread::sleep(5);
  juce::AudioBuffer<float> audio(2,256);
  juce::MidiBuffer midi;
  processor->processBlock(audio,midi);
  checkCardSession(*processor, argv[2]);
  return 0;
 }
 if(argc==3 && std::string_view(argv[1])=="--session-soak"){checkSessionSoak(argv[2]);return 0;}
 if(argc==3 && std::string_view(argv[1])=="--startup"){checkStartupPersistence(argv[2]);return 0;}
 if(argc==3 && std::string_view(argv[1])=="--timing-matrix"){measureIdleHandoff(argv[2],true);return 0;}
 if(argc==3 && std::string_view(argv[1])=="--handoff-timing"){measureIdleHandoff(argv[2]);return 0;}
 if(argc==4 && std::string_view(argv[1])=="--factory-102"){runFactoryHostTest(argv[2],argv[3],false);return 0;}
 checkPanelInputPrecedence();
 testDefaultStore();
 std::unique_ptr<juce::AudioProcessor> p(new Processor);
 check(p->getProgramName(0) == "U-220 Emulator", "host program uses public product name");
 p->prepareToPlay(48000,256);juce::AudioBuffer<float>b(2,256);for(int c=0;c<2;++c)juce::FloatVectorOperations::fill(b.getWritePointer(c),1,256);juce::MidiBuffer midi;midi.addEvent(juce::MidiMessage::noteOn(1,60,juce::uint8(100)),12);p->processBlock(b,midi);check(b.getMagnitude(0,256)==0 && midi.isEmpty(),"unloaded shell clears audio and consumes MIDI");
 {
  const auto stereo=juce::AudioChannelSet::stereo();
  check(p->getBusCount(false)==3 && p->getTotalNumOutputChannels()==2,"stereo default with two optional direct buses");
  auto layout=p->getBusesLayout();layout.outputBuses.set(2,stereo);
  check(p->setBusesLayout(layout)&&p->getTotalNumOutputChannels()==4,"Direct 2 can be enabled independently");
  juce::AudioBuffer<float> multi(4,256);
  for(int c=0;c<4;++c)juce::FloatVectorOperations::fill(multi.getWritePointer(c),1,256);
  p->processBlock(multi,midi);
  for(int c=0;c<4;++c)check(multi.getMagnitude(c,0,256)==0,"unloaded multi-output silence");
  layout.outputBuses.set(2,juce::AudioChannelSet::disabled());
  check(p->setBusesLayout(layout),"restore default stereo layout");
 }
 checkSettings(*p);
 juce::MemoryBlock state;p->getStateInformation(state);p->setStateInformation(state.getData(),int(state.getSize()));
 if(argc>=3){
  checkPausedPanelTap(argv[2]);
  checkStartupPersistence(argv[2]);
  checkFirmwareFiltering(argv[2]);
  juce::XmlElement xml("U220Prototype");xml.setAttribute("folder",argv[2]);xml.setAttribute("revision",2);juce::AudioProcessor::copyXmlToBinary(xml,state);p->setStateInformation(state.getData(),int(state.getSize()));
  double peak=0;const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(60);
  for(unsigned i=0;std::chrono::steady_clock::now()<end && peak<.01;++i){
   if(i%100==0)midi.addEvent(juce::MidiMessage::noteOn(1,60,juce::uint8(100)),73);
   p->processBlock(b,midi);peak=std::max(peak,double(b.getMagnitude(0,256)));std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  check(peak>.01,"worker boots and hands native audio to processor");
  // Balance every queued note, then a fresh isolated sample-offset test.
  for(unsigned i=0;i<128;++i)midi.addEvent(juce::MidiMessage::noteOff(1,60),0);p->processBlock(b,midi);
  for(unsigned i=0;i<1900;++i)p->processBlock(b,midi);
  check(b.getMagnitude(0,256)==0,"release reaches silence");
  checkCardSession(static_cast<Processor&>(*p), argv[2]);
  checkMidiOverload(*p, b);
  midi.addEvent(juce::MidiMessage::noteOn(1,64,juce::uint8(100)),73);p->processBlock(b,midi);check(b.getMagnitude(0,0,73)==0,"no audio before host MIDI offset");
  for (unsigned mask = 0; mask < 4; ++mask) {
   auto layout = p->getBusesLayout();
   for (int bus = 1; bus < 3; ++bus)
    layout.outputBuses.set(bus, mask & (1u << (bus - 1))
        ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled());
   check(p->setBusesLayout(layout), "set active render bus layout");
   juce::AudioBuffer<float> prefilled(p->getTotalNumOutputChannels(), 256);
   for (int channel = 0; channel < prefilled.getNumChannels(); ++channel)
    juce::FloatVectorOperations::fill(prefilled.getWritePointer(channel), 123.f, 256);
   p->processBlock(prefilled, midi);
   for (int channel = 0; channel < prefilled.getNumChannels(); ++channel)
    check(prefilled.getMagnitude(channel, 0, 256) < 4.f, "native render overwrites prefilled outputs");
  }
  auto stereoLayout = p->getBusesLayout();
  stereoLayout.outputBuses.set(1, juce::AudioChannelSet::disabled());
  stereoLayout.outputBuses.set(2, juce::AudioChannelSet::disabled());
  check(p->setBusesLayout(stereoLayout), "restore stereo after active render test");
  allocations=0;countAllocations=true;for(unsigned i=0;i<50;++i)p->processBlock(b,midi);countAllocations=false;check(allocations==0,"steady callback allocates nothing");
  midi.addEvent(juce::MidiMessage::noteOff(1,64),37);p->processBlock(b,midi);for(unsigned i=0;i<1900;++i)p->processBlock(b,midi);check(b.getMagnitude(0,256)==0,"second note releases");
  xml.setAttribute("folder","/__u220_missing_roms__");juce::AudioProcessor::copyXmlToBinary(xml,state);p->setStateInformation(state.getData(),int(state.getSize()));
  std::this_thread::sleep_for(std::chrono::milliseconds(100));midi.addEvent(juce::MidiMessage::noteOn(1,67,juce::uint8(100)),0);peak=0;
  for(unsigned i=0;i<100;++i){p->processBlock(b,midi);peak=std::max(peak,double(b.getMagnitude(0,256)));}check(peak>.01,"failed candidate load retains active native engine");
  midi.addEvent(juce::MidiMessage::noteOff(1,67),0);p->processBlock(b,midi);for(unsigned i=0;i<1900;++i)p->processBlock(b,midi);
  xml.setAttribute("folder",argv[2]);juce::AudioProcessor::copyXmlToBinary(xml,state);p->setStateInformation(state.getData(),int(state.getSize()));
  const auto restoreEnd=std::chrono::steady_clock::now()+std::chrono::seconds(5);while(std::chrono::steady_clock::now()<restoreEnd){p->processBlock(b,midi);std::this_thread::sleep_for(std::chrono::milliseconds(2));}
  // Use the actual editor caps, including a click shorter than firmware debounce.
  {
   std::unique_ptr<juce::AudioProcessorEditor> actualEditor(p->createEditorAndMakeActive());
   const auto panelImage = [&] { return actualEditor->createComponentSnapshot(actualEditor->getLocalBounds()); };
   check(panelImage().getPixelAt(midiLedSampleX,midiLedSampleY) == juce::Colour(0xff101a12), "editor MIDI LED idle color");
   midi.addEvent(juce::MidiMessage::noteOn(1, 64, juce::uint8(100)), 0);
   for (unsigned i = 0; i < 50; ++i) p->processBlock(b, midi);
   const auto activePanel = panelImage();
   check(activePanel.getPixelAt(midiLedSampleX,midiLedSampleY) == juce::Colour(0xff62ea54), "editor MIDI LED follows firmware");
   check(activePanel.getPixelAt(lcdPixelX(5,5.3f),lcdRow1DotY).getBrightness() + .15f < activePanel.getPixelAt(lcdPixelX(5,.8f),lcdRow1DotY).getBrightness(), "editor lights CGRAM activity glyph dot");
   midi.addEvent(juce::MidiMessage::noteOff(1, 64), 0);
   for (unsigned i = 0; i < 700; ++i) p->processBlock(b, midi);
   check(panelImage().getPixelAt(midiLedSampleX,midiLedSampleY) == juce::Colour(0xff101a12), "editor MIDI LED clears after release");
   auto* audition = dynamic_cast<juce::Button*>(actualEditor->findChildWithID("panel.audition"));
   check(audition && audition->isEnabled(), "editor audition button is connected");
   const auto renderBlocks = [&](unsigned blocks) {
    float level = 0.f;
    for (unsigned i = 0; i < blocks; ++i) {
     p->processBlock(b, midi);
     level = std::max(level, b.getMagnitude(0, 256));
    }
    return level;
   };
   audition->onClick();
   check(renderBlocks(20) > .01f, "first audition click plays C4");
   audition->onClick();
   check(renderBlocks(20) > .01f, "second audition click retriggers C4");
   renderBlocks(1850);
   check(renderBlocks(4) == 0.f, "two rapid audition clicks release and the effects tail decays");
   check(panelImage().getPixelAt(midiLedSampleX,midiLedSampleY) == juce::Colour(0xff101a12), "audition leaves MIDI LED off");
   auto tap=[&](unsigned bit){auto* button=dynamic_cast<juce::Button*>(actualEditor->findChildWithID("panel.key."+juce::String(bit)));check(button && button->isEnabled(),"actual editor panel cap connected");button->setState(juce::Button::buttonDown);p->processBlock(b,midi);button->setState(juce::Button::buttonNormal);for(unsigned i=0;i<225;++i)p->processBlock(b,midi);};
   const auto selectPatch = [&](int number) {
    midi.addEvent(juce::MidiMessage::programChange(16,number-1),0);
    renderBlocks(225);
   };
   const auto checkBlankName = [&](unsigned firstColumn,int y) {
    const auto image=panelImage();
    for (unsigned col=firstColumn;col<firstColumn+12;++col) {
     const auto expectedOff=image.getPixelAt(lcdPixelX(col,.8f),y).getBrightness();
     const auto noteDot=image.getPixelAt(lcdPixelX(col,5.3f),y).getBrightness();
     check(noteDot+.085f>=expectedOff,"an empty name cell has no musical-note dot");
    }
   };
   // Walk through the empty slots using the real VALUE keys.
   for(unsigned slot=2;slot<=4;++slot){
    tap(13);
    checkBlankName(6,lcdRow0DotY);
   }
   tap(12);
   checkBlankName(6,lcdRow0DotY);
   selectPatch(14);
   checkBlankName(6,lcdRow0DotY);
   for(unsigned bit:{0u,11u,3u,3u})tap(bit);
   checkBlankName(12,lcdRow1DotY);
   // Restore the firmware's remembered Edit selection before the rename check.
   for(unsigned bit:{2u,2u,10u,2u})tap(bit);
   selectPatch(1);
   check(panelImage().getPixelAt(midiLedSampleX,162)!=juce::Colour(0xff10171b),"rack has no decorative power switch");
   for(unsigned bit:{0u,11u,3u,3u,13u,2u,2u,2u})tap(bit);
   auto* volume=dynamic_cast<juce::Slider*>(actualEditor->findChildWithID("panel.volume"));check(volume,"volume control exists");volume->setValue(.42,juce::sendNotificationSync);p->processBlock(b,midi);p->editorBeingDeleted(actualEditor.get());
  }
  juce::MemoryBlock savedProject;p->getStateInformation(savedProject);SavedSound saved;juce::String error;check(decodeSound(savedProject.getData(),int(savedProject.getSize()),saved,error) && saved.memory,"host saves sound SRAM");check(std::abs(saved.gain-.42f)<.000001f,"host saves master trim");
  {u220::Engine verify(u220::prepareRoms(argv[2]),saved.memory.get());check(verify.bootRetained() && verify.view().lcd.row(0).find("Bcoust Piano")!=std::string::npos,"actual editor rename retained in project RAM");}
  std::unique_ptr<Processor> restored(new Processor);restored->prepareToPlay(48000,256);restored->setStateInformation(savedProject.getData(),int(savedProject.getSize()));
  peak=0;const auto readyEnd=std::chrono::steady_clock::now()+std::chrono::seconds(60);
  for(unsigned i=0;std::chrono::steady_clock::now()<readyEnd && peak<.01;++i){if(i%100==0)midi.addEvent(juce::MidiMessage::noteOn(1,60,juce::uint8(100)),73);restored->processBlock(b,midi);peak=std::max(peak,double(b.getMagnitude(0,256)));std::this_thread::sleep_for(std::chrono::milliseconds(2));}check(peak>.01,"new instance restores and plays native sound");
  for(unsigned i=0;i<128;++i)midi.addEvent(juce::MidiMessage::noteOff(1,60),0);restored->processBlock(b,midi);for(unsigned i=0;i<1900;++i)restored->processBlock(b,midi);
  juce::MemoryBlock restoredProject;restored->getStateInformation(restoredProject);SavedSound after;check(decodeSound(restoredProject.getData(),int(restoredProject.getSize()),after,error) && after.memory,"restored processor exposes sound RAM");check(after.folder==saved.folder && after.revision==saved.revision && after.gain==saved.gain,"restored source/revision/trim match");
  {u220::Engine verify(u220::prepareRoms(argv[2]),after.memory.get());check(verify.bootRetained() && verify.view().lcd.row(0).find("Bcoust Piano")!=std::string::npos,"fresh processor preserves edited patch through firmware");}
  auto corrupt=juce::AudioProcessor::getXmlFromBinary(savedProject.getData(),int(savedProject.getSize()));check(bool(corrupt),"saved project XML still parses");corrupt->setAttribute("ramSha256",juce::String::repeatedString("0",64));juce::MemoryBlock bad;juce::AudioProcessor::copyXmlToBinary(*corrupt,bad);restored->setStateInformation(bad.getData(),int(bad.getSize()));restored->getStateInformation(restoredProject);check(restoredProject==bad && restored->gain==saved.gain,"retain corrupt host bytes without changing live gain");
  SavedSound invalidBoot=saved;invalidBoot.memory=std::make_shared<u220::BatteryImage>();invalidBoot.gain=.01f;auto invalidState=encodeSound(invalidBoot);restored->setStateInformation(invalidState.getData(),int(invalidState.getSize()));
  const auto rejectedEnd=std::chrono::steady_clock::now()+std::chrono::seconds(3);while(std::chrono::steady_clock::now()<rejectedEnd){restored->processBlock(b,midi);std::this_thread::sleep_for(std::chrono::milliseconds(2));}
  restored->getStateInformation(restoredProject);check(restoredProject==invalidState && restored->gain==saved.gain,"failed native restore retains input bytes and playable gain");
  midi.addEvent(juce::MidiMessage::noteOn(1,67,juce::uint8(100)),0);peak=0;for(unsigned i=0;i<100;++i){restored->processBlock(b,midi);peak=std::max(peak,double(b.getMagnitude(0,256)));}check(peak>.01,"failed native restore retains playable engine");midi.addEvent(juce::MidiMessage::noteOff(1,67),0);restored->processBlock(b,midi);for(unsigned i=0;i<1900;++i)restored->processBlock(b,midi);
  allocations=0;countAllocations=true;for(unsigned i=0;i<50;++i)restored->processBlock(b,midi);countAllocations=false;check(allocations==0,"RAM publication remains allocation-free");
  checkPanelChords(*restored);
  restored->releaseResources();std::cout<<"PASS: real-editor short-click rename, complete SRAM project restore into a new processor, trim/identity retention, corrupt/failed-native restore rejection and allocation-free RAM publication\n";
  std::cout<<"PASS: owned-ROM worker handoff, host MIDI offset, native mix/release, zero callback allocations, failed-load retention\n";
 }
 runNativeSysexTest(argc>=3?argv[2]:nullptr,argc>=4?argv[3]:nullptr);
 if(argc>=4)runFactoryHostTest(argv[2],argv[3]);
 std::unique_ptr<juce::AudioProcessorEditor> editor(p->createEditorAndMakeActive());check(editor && editor->getWidth()==u220::panel::rackWidth,"editor closes and reopens with host lifecycle");
 if(argc>=2){auto image=editor->createComponentSnapshot(editor->getLocalBounds());juce::FileOutputStream out{juce::File(argv[1])};check(out.openedOk(),"snapshot output");out.setPosition(0);out.truncate();juce::PNGImageFormat png;check(png.writeImageToStream(image,out),"PNG snapshot");}
 std::cout<<"PASS: unloaded shell, MIDI consumption, state roundtrip, editor and snapshot\n";p->editorBeingDeleted(editor.get());p->releaseResources();
}catch(const std::exception&e){countAllocations=false;std::cerr<<e.what()<<'\n';return 1;}}
