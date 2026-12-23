#include "../plugin/Processor.h"
#include "../plugin/EditorSettings.h"
#include "../plugin/StandaloneStateFile.h"
#include "../plugin/PanelLayout.h"
#include "../src/catalog.h"
#include "../src/lcd.h"
#include <iostream>
#include <thread>
void check(bool, const char*);

static void checkNameCursor() {
 u220::Lcd lcd;
 lcd.displayKnown = lcd.displayEnabled = lcd.cursor = true;
 lcd.ddramKnown.fill(true);
 lcd.ddram.fill(' ');
 lcd.address = 0x4c;
 check(lcd.visibleCursorCell() == 36, "Underline first name character even on a space");
 auto previous = lcd;
 ++lcd.address;
 check(lcd.visibleCursorCell() == 37 && !lcd.samePanelContent(previous),
       "Cursor movement alone refreshes the display");
 lcd.shift = 1;
 check(lcd.visibleCursorCell() == 36, "Cursor follows shifted display memory");
 lcd.characterRam = true;
 check(lcd.visibleCursorCell() == -1, "Custom glyph writes hide the cursor");
 lcd.characterRam = false;
 lcd.address = 0x59;
 check(lcd.visibleCursorCell() == -1, "Offscreen cursor stays hidden");
 lcd.address = 0x4d;
 lcd.cursor = false;
 check(!lcd.samePanelContent(previous), "Leaving name edit clears the underline");
 previous = lcd;
 ++lcd.address;
 check(lcd.samePanelContent(previous), "Hidden cursor movement needs no repaint");
}

void checkSettings(juce::AudioProcessor& processor) {
 checkNameCursor();
 for (auto line : {"Timbr=T-002:", "Timbr=T-   :", " Patch Name=", "Timbre Name="})
  check(u220::panel::editNameStart(line) == 12, "Blank name padding starts after the label");
 check(u220::panel::editNameStart("RX  01|02|03") == std::string_view::npos,
       "Keep the MIDI note glyph outside name fields");
 for (auto heading : {"P-02: ", "P-02  ", "T-002:", "T-002 "}) {
  for (int col = 0; col < 24; ++col) {
   check(u220::panel::playNameCell(heading, 0, col) == (col >= 6 && col < 18),
         "Blank names stay blank while the play separator blinks");
   check(!u220::panel::playNameCell(heading, 1, col), "RX activity stays visible");
  }
 }
 check(!u220::panel::playNameCell("Data/Write/Patch", 0, 6), "Preserve other LCD pages");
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
 auto* firstOpen = dynamic_cast<EditorSettings*>(overlay);
 check(firstOpen, "first Config overlay");
 firstOpen->updateSettings(false, true, false, "Loading");
 for (unsigned slot = 1; slot <= 2; ++slot) {
  const auto index = juce::String(slot);
  check(editor->findChildWithID("panel.card." + index) && config->findChildWithID("config.card." + index),
        "both card slots are available from the panel and Config");
  auto* row = button(*config, ("config.card." + index).toRawUTF8());
  check(row->isVisible() && row->isEnabled() && row->getButtonText().startsWith("Slot " + index),
        "slot navigation remains available during first boot");
  check(row->getButtonText().contains("Loading"), "first boot explains pending card state");
 }
 firstOpen->updateSettings(false, false, false, "Choose ROMs");
 for (unsigned slot = 1; slot <= 2; ++slot) {
  auto id = "config.card." + juce::String(slot);
  check(button(*config, id.toRawUTF8())->getButtonText().contains("Empty"),
        "loading clears without a card revision change");
 }
 for (int attempt = 0; attempt < 16; ++attempt) {
  button(*overlay, "settings.close")->onClick();
  button(*editor, "menu.config")->onClick();
  for (bool busy : {true, false}) {
   firstOpen->updateSettings(false, busy, false, busy ? "Loading" : "Choose ROMs");
   for (const char* id : {"config.card.1", "config.card.2"}) {
    auto* row = button(*config, id);
    check(row->isVisible() && row->isEnabled() && !row->getBounds().isEmpty() &&
          row->getButtonText().contains(busy ? "Loading" : "Empty"),
          "both card rows survive repeated opening and boot transitions");
   }
  }
 }
 check(!editor->findChildWithID("panel.card.3") && !config->findChildWithID("config.card.3"),
       "U-220 exposes exactly two slots");
 auto* firmware = dynamic_cast<juce::ComboBox*>(config->findChildWithID("rom.firmware"));
 check(config->getWidth()==1046 && config->findChildWithID("default.mode")->getX()==712 &&
       config->findChildWithID("config.card.1")->getX()==358, "Config uses three aligned columns");
 check(firmware && firmware->getNumItems()==0 && !firmware->isEnabled(), "no firmware choices before selecting a folder");
 auto* zoom = dynamic_cast<juce::ComboBox*>(config->findChildWithID("view.zoom"));
 check(zoom && zoom->getNumItems()==8, "Config exposes all zoom presets");
 zoom->setSelectedId(125, juce::sendNotificationSync);
 check(editor->getWidth()==juce::roundToInt(rackWidth*1.25) && editor->getHeight()==738, "zoom scales the open settings overlay");
 zoom->setSelectedId(100, juce::sendNotificationSync);

 button(*overlay, "settings.tab.sysex")->onClick();
 check(sysex->isVisible() && sysex->getWidth()==692 && !config->isVisible(), "SysEx tab switches within the overlay");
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
       diagnostics->getText().contains(" | Build ") &&
       diagnostics->getText().contains("Host: ") &&
       diagnostics->getText().contains("Sample rate: 48000 Hz | Maximum block: 256 samples") &&
       diagnostics->getText().contains("Audio fault: No") &&
       diagnostics->getText().contains("SysEx packets received (host, direct and file): 0") &&
       diagnostics->getText().contains("Submitted to firmware: 0 | Sent to MIDI Out: 0") &&
       diagnostics->getText().contains("File packets queued: 0") &&
       diagnostics->getText().contains("Firmware capture: 0 bytes") &&
       button(*tools, "tools.copyDiagnostics")->isEnabled(), "Tools shows diagnostic details and Copy diagnostics");
 auto& unit = static_cast<Processor&>(processor);
 unit.session.reportError("Private Session /synthetic/private-folder/secret.rom");
 auto* settings = dynamic_cast<EditorSettings*>(overlay);
 check(settings != nullptr, "settings overlay type");
 const auto report = settings->supportReport();
 check(report.contains("six internal wave images") && report.contains("Safe pacing:") && report.contains("State recovery:") &&
       report.contains("Host buses:") && !report.contains("Private Session") &&
       !report.contains("private-folder") && !report.contains("secret.rom"),
       "support report excludes session and file details");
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
 check(firmware->getNumItems()==1 && firmware->getItemText(0)=="1.00" && firmware->isVisible(),
       "sole installed revision is listed even under a different filename");
 check(firmware->getSelectedId()==0,"saved missing revision does not silently switch firmware");
 close->onClick();

 const auto currentName=juce::String(u220::firmwareCatalog()[2].filename);
 copy(2,currentName);
 openAndScan();
 check(firmware->isVisible() && firmware->getNumItems()==2 && firmware->getItemId(0)==1 && firmware->getSelectedId()==3,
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

 check(fixture.directory.getChildFile(currentName).deleteFile(),"leave just the active firmware");
 openAndScan();
 auto* label=dynamic_cast<juce::Label*>(firmware->getParentComponent()->findChildWithID("rom.firmwareLabel"));
 check(label && label->isVisible() && label->getText()=="Firmware 1.00" && !firmware->isVisible(),
       "one matching firmware is a label without a redundant selector");
 close->onClick();
 check(fixture.directory.getChildFile("renamed.ROM").deleteFile(),"remove the last firmware");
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
