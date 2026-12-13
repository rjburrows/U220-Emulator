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
thread_local bool countAllocations=false;
thread_local unsigned allocations=0;
void* operator new(std::size_t n){if(countAllocations)++allocations;if(auto* p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void operator delete(void* p)noexcept{std::free(p);}
void* operator new[](std::size_t n){return ::operator new(n);}
void operator delete[](void* p)noexcept{::operator delete(p);}
void check(bool b,const char* s){if(!b)throw std::runtime_error(s);}
int runStateCodecTests();
void runFactoryHostTest(const char*,const char*,bool allFirmware=true);
void runNativeSysexTest(const char*,const char*);
int lcdPixelX(unsigned column,float dotOffset) {
 using namespace u220::panel;
 return juce::roundToInt(lcdTextLeft+float(column)*lcdCellPitch+dotOffset-.5f);
}
constexpr int lcdRow0DotY=u220::panel::faceplateTop+u220::panel::lcdTop+21;
constexpr int lcdRow1DotY=lcdRow0DotY+35;
constexpr int midiLedSampleX=u220::panel::midiLedX+12, midiLedSampleY=u220::panel::midiLedY+2;
void checkSettings(juce::AudioProcessor& processor) {
 std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditorAndMakeActive());
 const auto button = [](juce::Component& parent, const char* id) {
  auto* result = dynamic_cast<juce::Button*>(parent.findChildWithID(id));
  check(result, id);
  return result;
 };
 auto* overlay = editor->findChildWithID("settings.dialog");
 check(overlay && !overlay->isVisible(), "settings start closed");
 const auto rackWidth=editor->getWidth();
 check(rackWidth==u220::panel::rackWidth && editor->getHeight()==u220::panel::closedHeight,
       "rack dimensions match the U-110 editor");
 const auto* edit=button(*editor,"panel.key.0");
 const auto* data=button(*editor,"panel.key.1");
 const auto* exit=button(*editor,"panel.key.2");
 const auto* mark=button(*editor,"panel.key.8");
 check(exit->getX()-data->getRight() > data->getX()-edit->getRight() && mark->getX()==edit->getX(),
       "Edit/Data and Mark/Jump form the separate left key group");
 button(*editor, "menu.config")->onClick();
 auto* config = overlay->findChildWithID("settings.page.0");
 auto* sysex = overlay->findChildWithID("settings.page.1");
 auto* tools = overlay->findChildWithID("settings.page.2");
 check(config && sysex && tools && config->isVisible() && editor->getHeight()==590, "Config opens the settings overlay");
 check(button(*config, "rom.choose")->isEnabled() && !button(*config, "power.warm")->isEnabled(),
       "ROM folder is selectable before the first boot");
 for (unsigned slot = 1; slot <= 2; ++slot) {
  const auto index = juce::String(slot);
  check(editor->findChildWithID("panel.card." + index) && config->findChildWithID("config.card." + index),
        "both card slots are available from the panel and Config");
 }
 check(!editor->findChildWithID("panel.card.3") && !config->findChildWithID("config.card.3"),
       "U-220 exposes exactly two slots");
 auto* firmware = dynamic_cast<juce::ComboBox*>(config->findChildWithID("rom.firmware"));
 check(firmware && firmware->getNumItems()==0 && !firmware->isEnabled(), "no firmware choices before selecting a folder");
 auto* zoom = dynamic_cast<juce::ComboBox*>(config->findChildWithID("view.zoom"));
 check(zoom && zoom->getNumItems()==8, "Config exposes all zoom presets");
 zoom->setSelectedId(125, juce::sendNotificationSync);
 check(editor->getWidth()==juce::roundToInt(rackWidth*1.25) && editor->getHeight()==738, "zoom scales the open settings overlay");
 zoom->setSelectedId(100, juce::sendNotificationSync);

 button(*overlay, "settings.tab.sysex")->onClick();
 check(sysex->isVisible() && !config->isVisible(), "SysEx tab switches within the overlay");
 for (auto id : {"sysex.input","sysex.output","sysex.safePacing","sysex.resetInput","sysex.refresh",
                 "sysex.loadFile","sysex.saveCapture","sysex.clearCapture","sysex.status"})
  check(sysex->findChildWithID(id), id);
 check(!sysex->findChildWithID("sysex.factory"), "regular SysEx file loader is the only import command");
 button(*sysex, "sysex.refresh")->onClick();
 button(*sysex, "sysex.clearCapture")->onClick();
 check(!button(*sysex, "sysex.saveCapture")->isEnabled(), "empty capture disables save");
 button(*overlay,"settings.close")->onClick();
 check(!overlay->isVisible() && editor->getHeight()==u220::panel::closedHeight, "Close restores the rack size");

 button(*editor, "menu.tools")->onClick();
 check(tools->isVisible() && !sysex->isVisible(), "Tools header opens diagnostics directly");
 const auto* diagnostics = dynamic_cast<juce::Label*>(tools->findChildWithID("tools.diagnostics"));
 check(diagnostics && diagnostics->getText().contains("Direct 1 disabled, Direct 2 disabled") &&
       diagnostics->getText().contains("Audio fault: No") &&
       diagnostics->getText().contains("SysEx packets received (host, direct and file): 0") &&
       diagnostics->getText().contains("Firmware SysEx packets submitted: 0") &&
       diagnostics->getText().contains("File packets queued: 0") &&
       diagnostics->getText().contains("Firmware capture: 0 bytes") &&
       button(*tools, "tools.copyDiagnostics")->isEnabled(), "Tools shows diagnostic details and Copy diagnostics");
 check(processor.getBus(false,2)->enable(true), "enable Direct 2 for diagnostics");
 button(*overlay, "settings.close")->onClick();
 button(*editor, "menu.tools")->onClick();
 check(diagnostics->getText().contains("Direct 1 disabled, Direct 2 enabled"), "Tools reflects the host bus state");
 check(processor.getBus(false,2)->enable(false), "restore default bus configuration");
 check(overlay->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)) && !overlay->isVisible(),
       "Escape closes the settings overlay");
 processor.editorBeingDeleted(editor.get());
}
void checkFirmwareFiltering(const char* romDirectory) {
 struct Fixture {
  juce::File directory = juce::File::getSpecialLocation(juce::File::tempDirectory)
     .getNonexistentChildFile("u220-firmware-test", "");
  ~Fixture(){directory.deleteRecursively();}
 } fixture;
 check(fixture.directory.createDirectory().wasOk(), "create firmware test folder");
 const juce::File source(juce::String::fromUTF8(romDirectory));
 const auto copy = [&](unsigned rev,const juce::String& name) {
  const auto file=source.getChildFile(u220::firmwareCatalog()[rev].filename);
  check(file.copyFileTo(fixture.directory.getChildFile(name)), "stage test firmware");
 };
 copy(0,"renamed.ROM");
 // A recognized filename alone must not make an invalid image selectable.
 check(fixture.directory.getChildFile(u220::firmwareCatalog()[1].filename).replaceWithText("invalid"),
       "stage invalid firmware");
 std::unique_ptr<juce::AudioProcessor> processor(new Processor);
 const auto state=encodeSound({fixture.directory.getFullPathName(),2,.75f,{}});
 processor->setStateInformation(state.getData(),int(state.getSize()));
 std::unique_ptr<juce::AudioProcessorEditor> editor(processor->createEditorAndMakeActive());
 auto* overlay=editor->findChildWithID("settings.dialog");
 auto* config=dynamic_cast<juce::Button*>(editor->findChildWithID("menu.config"));
 auto* close=dynamic_cast<juce::Button*>(overlay->findChildWithID("settings.close"));
 auto* firmware=dynamic_cast<juce::ComboBox*>(overlay->findChildWithID("settings.page.0")->findChildWithID("rom.firmware"));
 check(config && close && firmware,"Config controls for firmware discovery");
 const auto openAndScan = [&] {
  config->onClick();
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  while (firmware->getTextWhenNothingSelected()=="Scanning firmware..." && std::chrono::steady_clock::now()<deadline) {
   std::this_thread::sleep_for(std::chrono::milliseconds(10));
   juce::Timer::callPendingTimersSynchronously();
  }
 };
 openAndScan();
 check(firmware->getNumItems()==1 && firmware->getItemText(0)=="Firmware 1.00",
       "sole installed revision is listed even under a different filename");
 check(firmware->getSelectedId()==0,"saved missing revision does not silently switch firmware");
 close->onClick();

 const auto currentName=juce::String(u220::firmwareCatalog()[2].filename);
 copy(2,currentName);
 openAndScan();
 check(firmware->getNumItems()==2 && firmware->getItemId(0)==1 && firmware->getSelectedId()==3,
       "reopening Config shows both installed revisions and keeps the configured revision");
 for(const auto& spec:u220::catalog()) {
  if(spec.size!=0x80000) continue;
  check(source.getChildFile(spec.filename).createSymbolicLink(fixture.directory.getChildFile(spec.filename),false),
        "link wave ROM for the firmware switch test");
 }
 const auto ready=std::chrono::steady_clock::now()+std::chrono::seconds(5);
 while(!firmware->isEnabled() && std::chrono::steady_clock::now()<ready){
  std::this_thread::sleep_for(std::chrono::milliseconds(10));
  juce::Timer::callPendingTimersSynchronously();
 }
 check(firmware->isEnabled(),"firmware selection becomes available after the restore attempt");
 firmware->setSelectedId(1,juce::sendNotificationSync);
 juce::AudioBuffer<float> audio(2,256);
 juce::MidiBuffer midi;
 processor->prepareToPlay(48000,256);
 const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(20);
 bool booted=false;
 while(!booted && std::chrono::steady_clock::now()<deadline){
  processor->processBlock(audio,midi);
  juce::MemoryBlock savedState;
  processor->getStateInformation(savedState);
  SavedSound saved;
  juce::String error;
  booted=decodeSound(savedState.getData(),int(savedState.getSize()),saved,error) && saved.memory &&
         saved.revision==0 && saved.folder==fixture.directory.getFullPathName();
  if(!booted) std::this_thread::sleep_for(std::chrono::milliseconds(20));
 }
 check(booted,"selecting 1.00 in Config boots the renamed firmware in the chosen folder");
 // A newer project restore must win over a previously queued Config scan.
 auto& u220Processor = static_cast<Processor&>(*processor);
 auto configSelection = u220Processor.scanFirmware(fixture.directory.getFullPathName(), true);
 const auto restore = encodeSound({source.getFullPathName(), 2, .31f, {}});
 processor->setStateInformation(restore.getData(), int(restore.getSize()));
 check(configSelection.wait_for(std::chrono::seconds(10)) == std::future_status::ready &&
       configSelection.get().matches[0], "Config discovery completes during host restore");
 const auto restoreDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
 bool restoredHost = false;
 while (std::chrono::steady_clock::now() < restoreDeadline && !restoredHost) {
  processor->processBlock(audio, midi);
  juce::MemoryBlock project;
  processor->getStateInformation(project);
  SavedSound saved;
  juce::String error;
  restoredHost = decodeSound(project.getData(), int(project.getSize()), saved, error) &&
    saved.memory && saved.folder == source.getFullPathName() && saved.revision == 2 && saved.gain == .31f;
  if (!restoredHost) std::this_thread::sleep_for(std::chrono::milliseconds(10));
 }
 check(restoredHost && u220Processor.configuredRoms().first == source.getFullPathName(),
       "newer host restore wins over Config scan for both configured and active engine");
 // Return to the fixture for the removed-ROM warm-boot check below.
 firmware->setSelectedId(0, juce::dontSendNotification);
 u220Processor.selectFirmware(fixture.directory.getFullPathName(), 0);
 const auto fixtureDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
 SoundSource restoredSource;
 do {
  processor->processBlock(audio, midi);
  if (u220Processor.session.soundSource(restoredSource) && restoredSource.revision == 0) break;
  std::this_thread::sleep_for(std::chrono::milliseconds(10));
 } while (std::chrono::steady_clock::now() < fixtureDeadline);
 check(restoredSource.revision == 0, "restore the fixture before removing its firmware");
 close->onClick();

 check(fixture.directory.getChildFile("renamed.ROM").deleteFile() &&
       fixture.directory.getChildFile(currentName).deleteFile(),"remove valid firmware from the fixture");
 openAndScan();
 check(firmware->getNumItems()==0 && !firmware->isEnabled(),"no choices when no supported firmware remains");
 auto* page=overlay->findChildWithID("settings.page.0");
 auto* warm=dynamic_cast<juce::Button*>(page->findChildWithID("power.warm"));
 auto* status=dynamic_cast<juce::Label*>(editor->findChildWithID("status"));
 warm->onClick();
 const auto warmDeadline=std::chrono::steady_clock::now()+std::chrono::seconds(10);
 bool restoring=false, restored=false;
 while(std::chrono::steady_clock::now()<warmDeadline){
  processor->processBlock(audio,midi);
  juce::Timer::callPendingTimersSynchronously();
  if(status && status->getText().contains("Restoring saved session")) restoring=true;
  if(restoring && status->getText().contains("U220 Ready")){restored=true;break;}
  std::this_thread::sleep_for(std::chrono::milliseconds(10));
 }
 check(restored,"warm boot reuses verified firmware after the source file is removed");
 close->onClick();
 processor->editorBeingDeleted(editor.get());
 std::cout<<"PASS: firmware list filters zero, one, and multiple installed revisions"<<std::endl;
}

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

    std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditorAndMakeActive());
    const auto tap = [&](unsigned bit, const char* expected) {
        auto* button = dynamic_cast<juce::Button*>(editor->findChildWithID("panel.key." + juce::String(bit)));
        check(button && button->isEnabled(), "Value control is enabled");
        button->setState(juce::Button::buttonDown);
        button->setState(juce::Button::buttonNormal);
        // Logic can resume after the entire gesture has finished.
        for (int block = 0; block < 250; ++block) processor.processBlock(audio, midi);
        check(patch() == expected, "a complete between-block Value tap reaches firmware exactly once");
    };
    tap(13, "P-02");
    tap(12, "P-01");
    processor.editorBeingDeleted(editor.get());
    std::cout << "PASS: Value Up and Down survive a paused audio callback\n";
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

void checkIdleService(const char* romFolder) {
    Processor processor;
    processor.prepareToPlay(48000, 256);
    processor.enableIdleService();
    processor.selectFirmware(juce::String::fromUTF8(romFolder), 2);
    const auto wait = [](auto ready, const char* description) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (!ready()) {
            check(std::chrono::steady_clock::now() < deadline, description);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    };
    const auto patch = [&] {
        PanelDisplay frame;
        return processor.session.display(frame) ? frame.lcd.row(0).substr(0, 4) : std::string{};
    };
    wait([&]{ return patch() == "P-01"; }, "idle worker adopts the firmware without host callbacks");
    constexpr auto valueUp = std::uint16_t(1 << 13);
    processor.session.setPanelButtons(valueUp, false, 0, valueUp);
    processor.session.setPanelButtons(0);
    wait([&]{ return patch() == "P-02"; }, "idle worker delivers Value Up without host callbacks");

    juce::TemporaryFile file(".syx");
    const std::uint8_t request[]{0xf0, 0x41, 0x10, 0x2b, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x70, 0xf7};
    check(file.getFile().replaceWithData(request, sizeof request), "write an idle replay fixture");
    processor.sysexPorts.importFile(file.getFile());
    wait([&]{ const auto view = processor.sysexPorts.view(); return view.fileDelivered == 1 && !view.fileActive; },
         "idle worker completes file delivery without host callbacks");

    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::programChange(16, 0), 0);
    for (int block = 0; block < 250; ++block) processor.processBlock(audio, midi);
    check(patch() == "P-01" && !processor.session.fault, "host resumes the same firmware engine");
    std::cout << "PASS: idle firmware boot, panel and SysEx delivery, and host resumption\n";
}

void measureIdleHandoff(const char* romFolder, bool extended = false) {
    using Clock = std::chrono::steady_clock;
    using namespace std::chrono_literals;
    const auto micros = [](auto duration) {
        return std::chrono::duration<double, std::micro>(duration).count();
    };
    const auto p99 = [](std::vector<double> times) {
        std::sort(times.begin(), times.end());
        return times[(times.size() - 1) * 99 / 100];
    };

    const std::vector<int> instances = extended ? std::vector<int>{1,4,8,16} : std::vector<int>{1,8};
    const std::vector<int> buffers = extended ? std::vector<int>{32,64,128,256} : std::vector<int>{32,64};
    for (const auto instanceCount : instances) {
        std::vector<std::unique_ptr<Processor>> processors;
        for (int i = 0; i < instanceCount; ++i) {
            auto processor = std::make_unique<Processor>();
            processor->enableIdleService();
            processor->selectFirmware(romFolder, 2);
            processors.push_back(std::move(processor));
        }
        const auto deadline = Clock::now() + 25s;
        for (auto& processor : processors) {
            while (!processor->session.loaded && Clock::now() < deadline)
                std::this_thread::sleep_for(5ms);
            check(processor->session.loaded, "timing run boots firmware");
        }

        for (const auto blockSize : buffers) {
            juce::AudioBuffer<float> audio(2, blockSize);
            juce::MidiBuffer midi;
            std::vector<double> wait, restart, playing;
            for (auto& processor : processors) processor->prepareToPlay(48000, blockSize);
            for (int trial = 0; trial < 40; ++trial) {
                for (auto& processor : processors) processor->requestAudition();
                // One full idle timeout, then sample different phases of the 10 ms worker cadence.
                std::this_thread::sleep_for(270ms + std::chrono::microseconds((trial * 733) % 10000));
                const auto started = Clock::now();
                for (auto& processor : processors) {
                    std::int64_t lockWait = 0;
                    processor->processTimedBlock(audio, midi, lockWait);
                    wait.push_back(double(lockWait) / 1000);
                }
                restart.push_back(micros(Clock::now() - started));
            }
            for (int block = 0; block < 1000; ++block) {
                const auto started = Clock::now();
                for (auto& processor : processors) {
                    if (block == 0 || block == 600)
                        for (int note = 52; note < 60; ++note)
                            midi.addEvent(block == 0 ? juce::MidiMessage::noteOn(1, note, juce::uint8(100))
                                                     : juce::MidiMessage::noteOff(1, note), 0);
                    processor->processBlock(audio, midi);
                }
                playing.push_back(micros(Clock::now() - started));
            }
            std::cout << instanceCount << " instance(s), " << blockSize << " samples, budget "
                      << blockSize * 1000000. / 48000 << " us: mutex p99 " << p99(wait)
                      << ", max " << *std::max_element(wait.begin(), wait.end()) << " us; restart p99 "
                      << p99(restart) << ", max " << *std::max_element(restart.begin(), restart.end())
                      << " us; playing p99 " << p99(playing) << ", max "
                      << *std::max_element(playing.begin(), playing.end()) << " us" << std::endl;
        }
    }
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

struct RestoreTestAccess {
    static bool buffered(Processor& processor) {
        const std::lock_guard<std::mutex> lock(processor.mutex);
        return processor.pendingRestore.has_value();
    }
};

void checkStartupPersistence(const char* romFolder) {
    juce::TemporaryFile settings(".xml");
    const auto settingsFile = settings.getFile();
    const auto awaitIdle = [](Processor& processor) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(25);
        while (processor.session.busy && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        check(!processor.session.busy, "native startup worker completes");
    };
    const auto awaitBoot = [&](Processor& processor) {
        awaitIdle(processor);
        check(processor.status().contains("U220 Ready"), "native startup boot succeeds");
        juce::AudioBuffer<float> audio(2, 128);
        juce::MidiBuffer midi;
        processor.prepareToPlay(48000, 128);
        processor.processBlock(audio, midi);
    };
    const auto decode = [](const juce::MemoryBlock& state) {
        SavedSound saved;
        juce::String error;
        check(decodeSound(state.getData(), int(state.getSize()), saved, error), "decode startup state");
        return saved;
    };

    {
        Processor configured(settingsFile);
        check(!configured.scanFirmware(romFolder, true).get().matches.empty(), "scan selected ROM folder");
        awaitBoot(configured);
        check(settingsFile.existsAsFile(), "successful Config selection saves ROM location");
        const auto missing = configured.scanFirmware(settingsFile.getNonexistentSibling().getFullPathName(), true).get();
        check(missing.matches.empty() && missing.error.find("ROM directory does not exist") != std::string::npos,
              "missing directory reports its specific discovery failure");
        check(configured.status().contains("ROM directory does not exist"), "report unusable Config selection");
    }

    juce::MemoryBlock savedStandalone;
    {
        juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
        Processor standalone(settingsFile);
        juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
        awaitBoot(standalone);
        // An unassigned patch name contains blank LCD glyphs, including NUL.
        juce::AudioBuffer<float> audio(2, 128);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::programChange(16, 4), 0);
        for (int block = 0; block < 700; ++block) standalone.processBlock(audio, midi);
        standalone.gain.store(.31f);
        standalone.getStateInformation(savedStandalone);
        const auto state = decode(savedStandalone);
        check(state.savedAtMs > 0 && state.memory && state.gain == .31f, "standalone stamps saved sound");
    }
    const juce::String ready = "U220 Ready | Firmware and sound ROMs Running";
    for (const auto wrapper : {juce::AudioProcessor::wrapperType_AudioUnit, juce::AudioProcessor::wrapperType_VST3}) {
        juce::AudioProcessor::setTypeOfNextNewPlugin(wrapper);
        Processor fresh(settingsFile);
        juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
        awaitBoot(fresh);
        juce::MemoryBlock state;
        fresh.getStateInformation(state);
        const auto defaults = decode(state);
        check(defaults.folder == juce::File(juce::String(romFolder)).getFullPathName() &&
              defaults.revision == 2 && defaults.gain == .75f && defaults.savedAtMs == 0,
              "new DAW instance starts with configured ROMs and fresh sound defaults");
        std::unique_ptr<juce::AudioProcessorEditor> editor(fresh.createEditorAndMakeActive());
        auto* status = dynamic_cast<juce::Label*>(editor->findChildWithID("status"));
        check(status && status->getText() == ready, "fresh DAW editor shows the ready footer");

        auto folderOnly = defaults;
        folderOnly.memory.reset();
        const auto folderState = encodeSound(folderOnly);
        fresh.setStateInformation(folderState.getData(), int(folderState.getSize()));
        awaitBoot(fresh);
        juce::Timer::callPendingTimersSynchronously();
        check(status->getText() == ready, "folder-only settings do not announce a sound restore");

        auto project = decode(savedStandalone);
        project.savedAtMs = 0;
        const auto projectState = encodeSound(project);
        fresh.setStateInformation(projectState.getData(), int(projectState.getSize()));
        const auto pausedDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(25);
        while (fresh.session.busy && std::chrono::steady_clock::now() < pausedDeadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        check(!fresh.session.busy && fresh.gain == .75f, "restore prepared while audio callback is paused");
        fresh.getStateInformation(state);
        const auto pausedSave = decode(state);
        check(pausedSave.gain == project.gain && pausedSave.memory,
              "paused DAW save uses the newer prepared gain and SRAM");
        {
            juce::AudioProcessor::setTypeOfNextNewPlugin(wrapper);
            Processor reopened;
            juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
            reopened.enableIdleService();
            reopened.setStateInformation(state.getData(), int(state.getSize()));
            awaitBoot(reopened);
            check(reopened.gain == project.gain, "reopen project saved with audio paused");
            const auto cleanupDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
            while (RestoreTestAccess::buffered(reopened) && std::chrono::steady_clock::now() < cleanupDeadline)
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            check(!RestoreTestAccess::buffered(reopened), "release the adopted restore before another host save");
            juce::MemoryBlock resaved;
            reopened.getStateInformation(resaved);
            check(decode(resaved).gain == project.gain, "live snapshot remains usable after cleanup");
        }
        awaitBoot(fresh);
        juce::Timer::callPendingTimersSynchronously();
        check(fresh.gain == .31f && status->getText() == ready + " | Loaded Previous state",
              "DAW project restore updates the open editor without file or date metadata");
        fresh.editorBeingDeleted(editor.get());
        editor.reset();

        editor.reset(fresh.createEditorAndMakeActive());
        status = dynamic_cast<juce::Label*>(editor->findChildWithID("status"));
        check(status && status->getText() == ready + " | Loaded Previous state",
              "editor opened after DAW restore displays the same notice");
        fresh.editorBeingDeleted(editor.get());

        juce::AudioBuffer<float> faultAudio(2, 128);
        juce::MidiBuffer faultMidi;
        fresh.prepareToPlay(5000, 128);
        fresh.processBlock(faultAudio, faultMidi);
        check(!fresh.session.fault && fresh.status().contains("Host sample rate unsupported") &&
              faultAudio.getMagnitude(0, 128) == 0.f, "unsupported rate is silent with a specific status");
        fresh.prepareToPlay(48000, 128);
        const auto recoveredGeneration = fresh.session.audioGeneration();
        faultMidi.addEvent(juce::MidiMessage::programChange(16, 0), 0);
        for (int i = 0; i < 450; ++i) fresh.processBlock(faultAudio, faultMidi);
        faultMidi.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)), 0);
        float peak = 0;
        for (int i = 0; i < 100; ++i) {
            fresh.processBlock(faultAudio, faultMidi);
            peak = std::max(peak, faultAudio.getMagnitude(0, 128));
        }
        check(peak > .001f && recoveredGeneration && fresh.session.audioGeneration() == recoveredGeneration &&
              !fresh.session.fault && !fresh.status().contains("Host sample rate unsupported"),
              "supported rate resumes the existing instrument without reboot");
    }
    for (const auto wrapper : {juce::AudioProcessor::wrapperType_AudioUnit, juce::AudioProcessor::wrapperType_VST3}) {
        juce::AudioProcessor::setTypeOfNextNewPlugin(wrapper);
        Processor fallback(settingsFile);
        juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
        auto missing = decode(savedStandalone);
        missing.folder = settingsFile.getNonexistentSibling().getFullPathName();
        const auto badState = encodeSound(missing);
        fallback.setStateInformation(badState.getData(), int(badState.getSize()));
        juce::MemoryBlock savedWhileRestoring;
        fallback.getStateInformation(savedWhileRestoring);
        check(savedWhileRestoring == badState, "host save during restore preserves the incoming state exactly");
        awaitBoot(fallback);
        SoundSource source;
        check(fallback.session.soundSource(source) && juce::String::fromUTF8(source.directory.data()) == juce::String(romFolder) &&
              fallback.gain == .75f && fallback.status().contains("Load failed:"),
              "failed project restore recovers previously configured startup defaults");
        juce::MemoryBlock afterFailure;
        fallback.getStateInformation(afterFailure);
        check(afterFailure == badState, "fallback piano cannot replace a DAW project's unrestored SRAM");
        fallback.selectFirmware(juce::String(romFolder), 1);
        juce::MemoryBlock afterWrongRevision;
        fallback.getStateInformation(afterWrongRevision);
        check(fallback.status().contains("Saved sound requires firmware 1.02") && !fallback.session.busy &&
              afterWrongRevision == badState, "wrong revision relink preserves the original project bytes");
        check(fallback.scanFirmware(romFolder, true).get().matches[missing.revision], "matching firmware found for relink");
        awaitBoot(fallback);
        juce::MemoryBlock afterRelink;
        fallback.getStateInformation(afterRelink);
        const auto relinked = decode(afterRelink);
        PanelDisplay relinkedPanel;
        check(fallback.session.display(relinkedPanel) && relinkedPanel.lcd.row(0).rfind("P-05", 0) == 0 &&
              fallback.status().contains("Loaded Previous state") && fallback.gain == missing.gain &&
              relinked.folder == juce::String(romFolder) && relinked.memory &&
              relinked.revision == missing.revision, "Config relinks the pending native sound and restores its trim");

        fallback.setStateInformation(badState.getData(), int(badState.getSize()));
        awaitIdle(fallback);
        check(fallback.status().contains("Load failed:"), "second missing-ROM restore fails on the running instance");
        fallback.initializeBlank();
        awaitBoot(fallback);
        juce::MemoryBlock afterColdBoot;
        fallback.getStateInformation(afterColdBoot);
        const auto cold = decode(afterColdBoot);
        check(afterColdBoot != badState && cold.folder == juce::String(romFolder) && cold.memory &&
              fallback.session.display(relinkedPanel) && relinkedPanel.lcd.row(0).rfind("P-01: Acoust Piano", 0) == 0,
              "successful cold boot replaces the pending restore with booted blank SRAM");
    }
    {
        Processor noDefault;
        auto missing = decode(savedStandalone);
        missing.folder = settingsFile.getNonexistentSibling().getFullPathName();
        const auto state = encodeSound(missing);
        const auto waitForFailure = [&] {
            awaitIdle(noDefault);
            check(noDefault.status().contains("Load failed:"),
                  "missing ROM causes a boot failure");
        };
        noDefault.setStateInformation(state.getData(), int(state.getSize()));
        waitForFailure();
        noDefault.initializeBlank();
        waitForFailure();
        juce::MemoryBlock afterFailedColdBoot;
        noDefault.getStateInformation(afterFailedColdBoot);
        check(afterFailedColdBoot == state, "failed cold boot retains the pending restore bytes");
    }
    {
        juce::TemporaryFile missingDefaults(".xml");
        juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
        Processor restored(missingDefaults.getFile());
        juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
        restored.setStateInformation(savedStandalone.getData(), int(savedStandalone.getSize()));
        awaitBoot(restored);
        check(missingDefaults.getFile().existsAsFile(), "standalone startup seeds missing ROM defaults");
        const auto saved = decode(savedStandalone);
        std::unique_ptr<juce::AudioProcessorEditor> editor(restored.createEditorAndMakeActive());
        auto* status = dynamic_cast<juce::Label*>(editor->findChildWithID("status"));
        const auto date = juce::Time(saved.savedAtMs).formatted("%d %b %Y %H:%M:%S");
        check(restored.gain == saved.gain && status && status->getText() ==
              "U220 Ready | Firmware and sound ROMs Running | Loaded Previous state from " + date,
              "standalone warm restore displays the original save time beside ready");

        juce::TemporaryFile fixture("Live Set & Sounds.u220state");
        const auto stateFile = fixture.getFile();
        check(stateFile.replaceWithData(savedStandalone.getData(), savedStandalone.getSize()), "write state file");
        check(u220::loadStandaloneStateFile(restored, stateFile), "read state file");
        awaitBoot(restored);
        juce::Timer::callPendingTimersSynchronously();
        check(status->getText() ==
              "U220 Ready | Firmware and sound ROMs Running | Loaded Previous state from " + stateFile.getFileName(),
              "manual standalone restore displays filename instead of embedded save time");
        juce::TemporaryFile oversized(".u220state");
        juce::MemoryBlock tooBig(maxSavedStateBytes + 1, true);
        check(oversized.getFile().replaceWithData(tooBig.getData(), tooBig.getSize()), "write oversized state");
        check(u220::loadStandaloneStateFile(restored, oversized.getFile()) &&
              restored.status().contains("State size is invalid"), "reject oversized standalone file");
        restored.editorBeingDeleted(editor.get());
    }
    std::cout << "PASS: AU/VST3 fresh and restored editor footers, dated standalone resume and named state-file restore" << std::endl;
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
 check(processor.status().contains("Unrecognized SN-U110 card image") && cards(processor)[0].mounted,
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
       restoredSlots[1].mounted && restored.status().contains("PCM slot 1 unavailable"),
       "restore keeps the available card and identifies the missing card");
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

int main(int argc,char**argv){try{check(runStateCodecTests()==0,"state codec tests");juce::ScopedJuceInitialiser_GUI gui;
 if(argc==3 && std::string_view(argv[1])=="--panel-tap"){checkPausedPanelTap(argv[2]);return 0;}
 if(argc==3 && std::string_view(argv[1])=="--idle-service"){checkIdleService(argv[2]);return 0;}
 if(argc==3 && std::string_view(argv[1])=="--startup"){checkStartupPersistence(argv[2]);return 0;}
 if(argc==3 && std::string_view(argv[1])=="--timing-matrix"){measureIdleHandoff(argv[2],true);return 0;}
 if(argc==3 && std::string_view(argv[1])=="--handoff-timing"){measureIdleHandoff(argv[2]);return 0;}
 if(argc==4 && std::string_view(argv[1])=="--factory-102"){runFactoryHostTest(argv[2],argv[3],false);return 0;}
 checkPanelInputPrecedence();
 std::unique_ptr<juce::AudioProcessor> p(new Processor);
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
  std::unique_ptr<juce::AudioProcessor> restored(new Processor);restored->prepareToPlay(48000,256);restored->setStateInformation(savedProject.getData(),int(savedProject.getSize()));
  peak=0;const auto readyEnd=std::chrono::steady_clock::now()+std::chrono::seconds(60);
  for(unsigned i=0;std::chrono::steady_clock::now()<readyEnd && peak<.01;++i){if(i%100==0)midi.addEvent(juce::MidiMessage::noteOn(1,60,juce::uint8(100)),73);restored->processBlock(b,midi);peak=std::max(peak,double(b.getMagnitude(0,256)));std::this_thread::sleep_for(std::chrono::milliseconds(2));}check(peak>.01,"new instance restores and plays native sound");
  for(unsigned i=0;i<128;++i)midi.addEvent(juce::MidiMessage::noteOff(1,60),0);restored->processBlock(b,midi);for(unsigned i=0;i<1900;++i)restored->processBlock(b,midi);
  juce::MemoryBlock restoredProject;restored->getStateInformation(restoredProject);SavedSound after;check(decodeSound(restoredProject.getData(),int(restoredProject.getSize()),after,error) && after.memory,"restored processor exposes sound RAM");check(after.folder==saved.folder && after.revision==saved.revision && after.gain==saved.gain,"restored source/revision/trim match");
  {u220::Engine verify(u220::prepareRoms(argv[2]),after.memory.get());check(verify.bootRetained() && verify.view().lcd.row(0).find("Bcoust Piano")!=std::string::npos,"fresh processor preserves edited patch through firmware");}
  auto corrupt=juce::AudioProcessor::getXmlFromBinary(savedProject.getData(),int(savedProject.getSize()));check(bool(corrupt),"saved project XML still parses");corrupt->setAttribute("ramSha256",juce::String::repeatedString("0",64));juce::MemoryBlock bad;juce::AudioProcessor::copyXmlToBinary(*corrupt,bad);restored->setStateInformation(bad.getData(),int(bad.getSize()));restored->getStateInformation(restoredProject);check(decodeSound(restoredProject.getData(),int(restoredProject.getSize()),after,error) && after.memory && after.gain==saved.gain,"corrupt restore keeps working sound state");
  SavedSound invalidBoot=saved;invalidBoot.memory=std::make_shared<u220::BatteryImage>();invalidBoot.gain=.01f;auto invalidState=encodeSound(invalidBoot);restored->setStateInformation(invalidState.getData(),int(invalidState.getSize()));
  const auto rejectedEnd=std::chrono::steady_clock::now()+std::chrono::seconds(3);while(std::chrono::steady_clock::now()<rejectedEnd){restored->processBlock(b,midi);std::this_thread::sleep_for(std::chrono::milliseconds(2));}
  restored->getStateInformation(restoredProject);check(decodeSound(restoredProject.getData(),int(restoredProject.getSize()),after,error) && after.memory && after.gain==saved.gain,"failed native restore retains source memory and gain");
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
