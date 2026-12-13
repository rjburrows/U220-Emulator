#include "FrontPanel.h"
#include <cmath>
namespace {
constexpr int controlsX=722,columnPitch=66,topRow=36,bottomRow=88;
const juce::Colour legends(0xffbac6c9),cyan(0xff94c8d3);
void gradient(juce::Graphics& g,juce::Rectangle<float> r,juce::Colour a,juce::Colour b,float radius) {
    g.setGradientFill(juce::ColourGradient(a,r.getX(),r.getY(),b,r.getX(),r.getBottom(),false));
    g.fillRoundedRectangle(r,radius);
}
void label(juce::Graphics& g,const juce::String& text,int x,int y,int width,int height,float size,bool centre=false) {
    g.setColour(legends);g.setFont(juce::FontOptions(size));
    g.drawText(text,x,y,width,height,centre?juce::Justification::centred:juce::Justification::centredLeft);
}
void screw(juce::Graphics& g,float x,float y) {
    g.setColour(juce::Colour(0xff10171b));g.fillEllipse(x-5,y-5,10,10);
    g.setColour(juce::Colour(0xff667176));g.drawEllipse(x-4,y-4,8,8,0.8f);
    g.setColour(juce::Colour(0xff070c10));g.drawLine(x-2,y,x+2,y,1.2f);
}
}
U110FrontPanel::Volume::Volume() {
    setComponentID("panel.volume");setName("Master volume");
    setSliderStyle(juce::Slider::RotaryVerticalDrag);setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);
    setRange(0,1);setValue(0.75,juce::dontSendNotification);
    setTooltip("Master output volume");
}
void U110FrontPanel::Volume::paint(juce::Graphics& g) {
    const auto centre=getLocalBounds().toFloat().getCentre();
    g.setColour(juce::Colour(0xff080d10));g.fillEllipse(centre.x-23,centre.y-22,46,46);
    gradient(g,{centre.x-20,centre.y-21,40,40},juce::Colour(0xff454f54),juce::Colour(0xff121c22),20);
    g.setColour(juce::Colour(0xff66757c));g.drawEllipse(centre.x-20,centre.y-21,40,40,0.8f);
    const auto angle=float((getValue()*270.0-135.0)*juce::MathConstants<double>::pi/180.0);
    g.setColour(legends);g.drawLine(centre.x+std::sin(angle)*11,centre.y-std::cos(angle)*11,
                                  centre.x+std::sin(angle)*18,centre.y-std::cos(angle)*18,2);
}
void U110FrontPanel::Cap::paintButton(juce::Graphics& g,bool over,bool down) {
    // Same 50x24 cap format and centred top lens as the read-only D20 reference.
    const auto slot=getLocalBounds().toFloat().reduced(0.4f);
    g.setColour(juce::Colours::black.withAlpha(.70f));g.fillRoundedRectangle(slot.translated(0,1),3);
    g.setColour(juce::Colour(0xff080c0f));g.fillRoundedRectangle(slot,3);
    const auto face=slot.reduced(2.2f,2.1f).translated(0,down?1.1f:0.f);
    gradient(g,face,juce::Colour(over && isEnabled()?0xff505a5e:0xff41484c),juce::Colour(0xff1e2428),2);
    g.setColour(juce::Colours::white.withAlpha(down?.09f:.22f));g.drawHorizontalLine(int(face.getY()+1),face.getX()+2,face.getRight()-2);
    g.setColour(juce::Colours::black.withAlpha(.8f));g.drawHorizontalLine(int(face.getBottom()-1),face.getX()+1,face.getRight()-1);
    g.setColour(juce::Colour(0xff87918f).withAlpha(.23f));g.drawRoundedRectangle(face,2,.6f);
    if(getComponentID()=="panel.part" || getComponentID()=="panel.edit"){
        const juce::Rectangle<float> lens(face.getCentreX()-3,face.getY()+2,6,3);
        g.setColour(juce::Colour(0xff030708));g.fillRoundedRectangle(lens.expanded(.6f),1.5f);
        if(lit){g.setColour(juce::Colour(0xffff493c).withAlpha(.18f));g.fillRoundedRectangle(lens.expanded(3),3);}
        g.setColour(juce::Colour(lit?0xffff493c:0xff151b1d));g.fillRoundedRectangle(lens,1);
    }
}
void U110FrontPanel::CardSlot::paint(juce::Graphics& g) {
    const auto r=getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(juce::Colour(0xff0b1318));g.fillRoundedRectangle(r,2);
    g.setColour(juce::Colour(0xff59676e));g.drawRoundedRectangle(r,2,0.8f);
    g.setColour(juce::Colour(0xff060c10));g.fillRect(r.reduced(6,7));
    g.setColour(juce::Colour(0xff34434c));g.drawHorizontalLine(getHeight()-5,6,float(getWidth()-6));
}
U110FrontPanel::U110FrontPanel() {
    setComponentID("frontPanel");setName("U-110 front panel");
    addAndMakeVisible(volume);volume.setBounds(191,67,58,58);
    constexpr const char* ids[]{"part","cursorLeft","cursorRight","edit","dec","inc"};
    constexpr const char* names[]{"Part","Cursor left","Cursor right","Edit / Exit","Dec / Cancel","Inc / Enter"};
    static constexpr unsigned inputBits[]{0,2,3,1,4,5};
    for (unsigned i=0;i<buttons.size();++i) {
        auto& b=buttons[i];b=std::make_unique<Cap>(names[i]);b->setComponentID(juce::String("panel.")+ids[i]);
        b->setName(names[i]);b->setTooltip("Not connected: panel input emulation is pending");b->setEnabled(false);
        b->setBounds(controlsX+int(i%3)*columnPitch,i<3?topRow:bottomRow,50,24);addAndMakeVisible(*b);
        b->onStateChange=[this,i]{const bool down=buttons[i]->isDown();if(down!=physicalDown[i]){physicalDown[i]=down;if(buttonCallback)buttonCallback(inputBits[i],down);}};
    }
    constexpr const char* locations[]{"upperLeft","upperRight","lowerLeft","lowerRight"};
    for (unsigned i=0;i<cards.size();++i) {
        auto& slot=cards[i];slot.setComponentID(juce::String("panel.card.")+locations[i]);
        slot.setName(juce::String("PCM card slot ")+locations[i]+" (not connected)");slot.setEnabled(false);
        slot.setBounds(964+int(i%2)*177,(i<2?topRow:bottomRow)-1,157,22);addAndMakeVisible(slot);
    }
}
void U110FrontPanel::bindVolume(std::atomic<float>& gain) {
    volume.setValue(gain.load(),juce::dontSendNotification);
    volume.onValueChange=[this,&gain]{gain.store(float(volume.getValue()));};
}
void U110FrontPanel::syncVolume(float gain) {if(!volume.isMouseButtonDown()) volume.setValue(gain,juce::dontSendNotification);}
void U110FrontPanel::update(std::shared_ptr<const u110::ProbeResult> next) {
    if (boot!=next) {boot=std::move(next);hasLive=false;updateLamps(boot?boot->leds:u110::PanelLeds{});repaint();}
}
void U110FrontPanel::bindButtons(std::function<void(unsigned,bool)> callback){buttonCallback=std::move(callback);}
void U110FrontPanel::setPanelEnabled(bool enabled){for(auto& button:buttons){button->setEnabled(enabled);button->setTooltip(enabled?"Original firmware panel control":"Load validated U-110 ROMs to use panel controls");}}
void U110FrontPanel::updateLamps(const u110::PanelLeds& leds){buttons[0]->setLamp(leds.partOn());buttons[3]->setLamp(leds.editOn());}
void U110FrontPanel::updateLive(const u110::PanelFrame& frame){live=frame;hasLive=true;updateLamps(frame.leds);repaint();}
void U110FrontPanel::setMidiActivity(const MidiActivityDisplay::Lights& next){if(midiLights.all!=next.all || midiLights.channels!=next.channels){midiLights=next;repaint();}}
void U110FrontPanel::paint(juce::Graphics& g) {
    gradient(g,getLocalBounds().toFloat().reduced(1),juce::Colour(0xff363e43),juce::Colour(0xff182229),5);
    g.setColour(juce::Colour(0xff6f7d85).withAlpha(0.35f));g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1),5,1);
    for (int x:{28,getWidth()-29}) {g.setColour(juce::Colour(0xff11191e));g.drawVerticalLine(x,4,float(getHeight()-4));}
    for (float x:{14.0f,float(getWidth()-15)}) screw(g,x,float(getHeight())*0.5f);
    g.setColour(legends);g.setFont(juce::FontOptions(26,juce::Font::bold));g.drawText("Roland",48,10,106,33,juce::Justification::centredLeft);
    g.setColour(cyan);g.setFont(juce::FontOptions(28,juce::Font::bold));g.drawText("U-110",157,10,96,33,juce::Justification::centredLeft);
    g.setFont(juce::FontOptions(9,juce::Font::bold));g.drawText("PCM",258,14,84,13,juce::Justification::centredLeft);
    g.drawText("SOUND MODULE",258,25,84,13,juce::Justification::centredLeft);
    label(g,"PHONES",68,49,64,15,9,true);label(g,"VOLUME",188,49,64,15,9,true);
    g.setColour(juce::Colour(0xffb0b8b2));g.fillEllipse(86,82,28,28);
    g.setColour(juce::Colour(0xff465157));g.fillEllipse(89,85,22,22);
    g.setColour(juce::Colour(0xff080e12));g.fillEllipse(93,89,14,14);
    for (unsigned i=0;i<11;++i) {
        const auto angle=float((-135+int(i)*27)*juce::MathConstants<double>::pi/180.0);
        g.setColour(legends.withAlpha(0.6f));
        g.drawLine(220+std::sin(angle)*30,96-std::cos(angle)*30,220+std::sin(angle)*33,96-std::cos(angle)*33,0.7f);
    }
    label(g,"MIN",168,126,32,12,7,true);label(g,"MAX",240,126,32,12,7,true);
    // Phones and volume are drawn controls only; no audio gain is implied.
    gradient(g,{358,18,310,98},juce::Colour(0xff121b21),juce::Colour(0xff4b595d),3);
    g.setColour(juce::Colour(0xff070f14));g.fillRoundedRectangle(363,23,300,88,2);
    const auto* lcd=hasLive?&live.lcd:boot?&boot->lcd:nullptr;
    const bool display=lcd && lcd->displayKnown && lcd->displayEnabled;
    gradient(g,{370,29,286,76},juce::Colour(display?0xffb9cca0:0xff586655),juce::Colour(display?0xff879b6c:0xff384638),1);
    const std::array<std::string,2> rows=lcd?std::array<std::string,2>{lcd->row(0),midiActivityRow(*lcd,midiLights)}:std::array<std::string,2>{};
    for (unsigned row=0;row<2;++row) for (unsigned col=0;col<16;++col) {
        // All 16 firmware columns retain D20 metrics; trim one blank column's
        // width from each outer margin, not the firmware character content.
        // A 16-cell block occupies 15*14.9+15 by 35+31 logical pixels.
        const float x=393.75f+float(col)*14.9f,y=34.0f+float(row)*35.0f;
        g.setColour(juce::Colour(0xff182b14).withAlpha(0.045f));
        for(unsigned py=0;py<8;++py) for(unsigned px=0;px<5;++px) g.fillRect(x-1+float(px)*2.0f,y+float(py)*3.0f,1.5f,2.0f);
        if (!display) continue;
        const auto code=static_cast<unsigned char>(rows[row][col]);
        g.setColour(juce::Colour(0xff10230b).withAlpha(0.9f));
        if (code<16) {
            for (unsigned py=0;py<8;++py) for (unsigned px=0;px<5;++px) {
                const auto index=(code&7u)*8+py;
                if(lcd->cgramKnown[index] && (lcd->cgram[index]&(1u<<(4-px))))
                    g.fillRect(x+float(px)*2.2f,y+4+float(py)*2.8f,1.8f,2.3f);
            }
        } else {
            g.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(),21,juce::Font::plain));
            g.drawText(juce::String::charToString(juce::juce_wchar(code)),int(x),int(y),15,31,juce::Justification::centredLeft);
        }
    }
    label(g,"PART",controlsX,topRow-22,50,15,9,true);
    for (int col=0;col<3;++col) {
        constexpr const char* upper[]{"EDIT","DEC","INC"};
        constexpr const char* lower[]{"EXIT","CANCEL","ENTER"};
        label(g,upper[col],controlsX+col*columnPitch,bottomRow-22,50,15,9,true);
        label(g,lower[col],controlsX+col*columnPitch,bottomRow+28,50,13,8,true);
    }
    for (int i=0;i<2;++i) {
        const float x=float(controlsX+(i+1)*columnPitch+25),y=float(topRow-14);juce::Path arrow;
        if(i==0) {arrow.startNewSubPath(x+4,y-3);arrow.lineTo(x-4,y);arrow.lineTo(x+4,y+3);}
        else {arrow.startNewSubPath(x-4,y-3);arrow.lineTo(x+4,y);arrow.lineTo(x-4,y+3);}
        arrow.closeSubPath();g.setColour(legends);g.fillPath(arrow);
    }
    label(g,"PCM CARD",964,12,334,17,10,true);
    label(g,"MIDI",1322,36,76,12,8,true);label(g,"MESSAGE",1322,48,76,12,8,true);
    const juce::Rectangle<float> midiLens(1352,68,16,5);
    g.setColour(juce::Colour(0xff030708));g.fillRoundedRectangle(midiLens.expanded(1),2);
    if(midiLights.all){g.setColour(juce::Colour(0xff66ed54).withAlpha(.18f));g.fillRoundedRectangle(midiLens.expanded(3),3);}
    g.setColour(juce::Colour(midiLights.all?0xff66ed54:0xff151b1d));g.fillRoundedRectangle(midiLens,1);
}
