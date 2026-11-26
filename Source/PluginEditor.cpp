#include "PluginEditor.h"
#include <cmath>
#include "HuaiDJColours.h"
#include "HuaiDJV4Assets.h"
namespace {
const char* ids[]={"shape","tone","drive","space","answer","movement","mix","output","slowdepth","detaildepth"};
juce::Typeface::Ptr monoTypeface(){static auto face=juce::Typeface::createSystemTypefaceFor(huaidjV4::monoFont,sizeof(huaidjV4::monoFont));return face;}
juce::Font uiFont(float height,bool=false){return juce::Font(juce::FontOptions(monoTypeface()).withHeight(height).withFallbacks({"Noto Sans SC","Microsoft YaHei"}).withHorizontalScale(height>=25.0f?1.125f:.875f));}
void configureLabel(juce::Label& l,float size=14.0f,juce::Colour colour=huaidj::colours::night::text,bool bold=false){l.setFont(uiFont(size,bold));l.setColour(juce::Label::textColourId,colour);l.setBorderSize(juce::BorderSize<int>(0));l.setMinimumHorizontalScale(1.0f);}
void percentage(juce::Slider& s){s.textFromValueFunction=[](double v){return juce::String(v*100.0,0)+" %";};s.valueFromTextFunction=[](const juce::String& v){return v.getDoubleValue()/100.0;};s.updateText();}
}
// Native JUCE drawing only; all host parameter attachments remain unchanged.
class MasherLookAndFeel final:public juce::LookAndFeel_V4 {
public:
    juce::Colour ground,surface,ink,muted,rule,accent,fillAccent,onAccent;
    bool day=false;
    std::unique_ptr<juce::Drawable> icons[2][4];
    MasherLookAndFeel(){for(int d=0;d<2;++d)for(int n=0;n<4;++n)icons[d][n]=juce::Drawable::createFromSVGString(juce::String::fromUTF8(d?huaidjV4::actionsDay[n]:huaidjV4::actionsNight[n]));setDay(false);}
    juce::Typeface::Ptr getTypefaceForFont(const juce::Font& font) override{if(font.getTypefaceName()==juce::Font::getDefaultSansSerifFontName()||font.getTypefaceName()==juce::Font::getDefaultMonospacedFontName())return monoTypeface();return juce::LookAndFeel_V4::getTypefaceForFont(font);}
    juce::Font getPopupMenuFont() override{return uiFont(14);}
    void setDay(bool value){
        day=value;
        ground=value?huaidj::colours::day::bg:huaidj::colours::night::bg;
        surface=value?huaidj::colours::day::surface:huaidj::colours::night::surface;
        ink=value?huaidj::colours::day::text:huaidj::colours::night::text;
        muted=value?huaidj::colours::day::text2:huaidj::colours::night::text2;
        rule=value?huaidj::colours::day::borderControl:huaidj::colours::night::borderControl;
        accent=value?huaidj::colours::day::accentText:huaidj::colours::night::accentText;
        fillAccent=value?huaidj::colours::day::accent:huaidj::colours::night::accent;
        onAccent=value?huaidj::colours::day::onAccent:huaidj::colours::night::onAccent;
        setColour(juce::ResizableWindow::backgroundColourId,ground);setColour(juce::Label::textColourId,ink);
        setColour(juce::Slider::textBoxTextColourId,ink);setColour(juce::Slider::textBoxBackgroundColourId,ground);setColour(juce::Slider::textBoxOutlineColourId,rule);setColour(juce::Slider::textBoxHighlightColourId,accent.withAlpha(.3f));
        setColour(juce::ComboBox::backgroundColourId,ground);setColour(juce::ComboBox::textColourId,ink);setColour(juce::ComboBox::outlineColourId,rule);setColour(juce::ComboBox::arrowColourId,muted);
        setColour(juce::PopupMenu::backgroundColourId,surface);setColour(juce::PopupMenu::textColourId,ink);setColour(juce::PopupMenu::highlightedBackgroundColourId,ink);setColour(juce::PopupMenu::highlightedTextColourId,ground);
        setColour(juce::TextButton::textColourOffId,ink);setColour(juce::TextButton::textColourOnId,ground);
        setColour(juce::TextEditor::backgroundColourId,ground);setColour(juce::TextEditor::textColourId,ink);setColour(juce::TextEditor::outlineColourId,rule);setColour(juce::TextEditor::focusedOutlineColourId,accent);setColour(juce::TextEditor::highlightColourId,accent.withAlpha(.3f));setColour(juce::CaretComponent::caretColourId,accent);
        setColour(juce::TooltipWindow::backgroundColourId,surface);setColour(juce::TooltipWindow::textColourId,ink);setColour(juce::TooltipWindow::outlineColourId,rule);
    }
    void drawRotarySlider(juce::Graphics& g,int x,int y,int width,int height,float pos,float start,float end,juce::Slider& s) override {
        const auto area=juce::Rectangle<float>((float)x,(float)y,(float)width,(float)height).reduced(7.0f);const auto radius=juce::jmin(area.getWidth(),area.getHeight())*.43f;const auto c=area.getCentre();const auto a=start+pos*(end-start);
        g.setColour(ground);g.fillEllipse(c.x-radius,c.y-radius,radius*2,radius*2);g.setColour(s.hasKeyboardFocus(true)?accent:rule);g.drawEllipse(c.x-radius,c.y-radius,radius*2,radius*2,s.hasKeyboardFocus(true)?2.5f:2.0f);
        g.setColour(s.isEnabled()?accent:muted);const auto direction=juce::Point<float>(std::sin(a),-std::cos(a));const auto tip=c+direction*radius*.78f;const auto from=c+direction*radius*.12f;g.drawLine(from.x,from.y,tip.x,tip.y,3.0f);
    }
    void drawLinearSlider(juce::Graphics& g,int x,int y,int width,int height,float sliderPos,float,float,juce::Slider::SliderStyle,juce::Slider& s) override {
        const auto cy=(float)y+(float)height*.5f;g.setColour(rule);g.drawLine((float)x,cy,(float)(x+width),cy,3.0f);g.setColour(s.isEnabled()?accent:muted);g.drawLine((float)x,cy,sliderPos,cy,3.0f);g.setColour(ink);g.fillEllipse(sliderPos-4.5f,cy-4.5f,9.0f,9.0f);
        if(s.hasKeyboardFocus(true)){g.setColour(accent);g.drawRoundedRectangle(s.getLocalBounds().toFloat().reduced(1.0f),0.0f,2.0f);}
    }
    void drawButtonBackground(juce::Graphics& g,juce::Button& b,const juce::Colour&,bool over,bool down) override {
        const auto r=b.getLocalBounds().toFloat().reduced(1.0f);g.setColour(b.getComponentID()=="action-home"&&b.isEnabled()?fillAccent:down?surface:ground);g.fillRect(r);g.setColour(b.hasKeyboardFocus(true)?accent:over?ink:rule);g.drawRoundedRectangle(r,0.0f,b.hasKeyboardFocus(true)?2.0f:1.0f);
    }
    juce::Font getTextButtonFont(juce::TextButton&,int) override{return uiFont(14);}
    juce::Font getComboBoxFont(juce::ComboBox&) override{return uiFont(14);}
    void drawButtonText(juce::Graphics& g,juce::TextButton& b,bool,bool down) override{
        const auto id=b.getComponentID();const int icon=id=="action-home"?0:id=="action-clear"?1:id=="action-reload"?2:-1;
        g.setFont(uiFont(14));g.setColour(!b.isEnabled()?muted:id=="action-home"?onAccent:ink);
        const float offset=down?1.0f:0.0f;
        if(icon>=0&&icons[day?1:0][icon]){icons[day?1:0][icon]->drawWithin(g,{8.0f,((float)b.getHeight()-18.0f)*.5f+offset,18.0f,18.0f},juce::RectanglePlacement::centred,1.0f);g.drawFittedText(b.getButtonText(),32,(int)offset,b.getWidth()-38,b.getHeight(),juce::Justification::centred,1,1.0f);}
        else g.drawFittedText(b.getButtonText(),4,(int)offset,b.getWidth()-8,b.getHeight(),juce::Justification::centred,1,1.0f);
    }
    void drawToggleButton(juce::Graphics& g,juce::ToggleButton& b,bool over,bool down) override {
        const auto r=b.getLocalBounds().toFloat().reduced(1.0f);const bool on=b.getToggleState();g.setColour(on?(day?huaidj::colours::day::accentWash:huaidj::colours::night::accentWash):down?surface:ground);g.fillRoundedRectangle(r,0.0f);g.setColour(b.hasKeyboardFocus(true)?accent:over?ink:rule);g.drawRoundedRectangle(r,0.0f,b.hasKeyboardFocus(true)?2.0f:1.0f);
        g.setColour(ink);g.setFont(uiFont(14));if(icons[day?1:0][3])icons[day?1:0][3]->drawWithin(g,{8.0f,(r.getHeight()-18.0f)*.5f,18.0f,18.0f},juce::RectanglePlacement::centred,1.0f);g.drawText(on?"Hold on":"Hold",29,0,b.getWidth()-34,b.getHeight(),juce::Justification::centredLeft);
    }
    void drawComboBox(juce::Graphics& g,int w,int h,bool,int,int,int,int,juce::ComboBox& b) override {
        const auto r=juce::Rectangle<float>(0,0,(float)w,(float)h).reduced(1.0f);g.setColour(ground);g.fillRoundedRectangle(r,0.0f);g.setColour(b.hasKeyboardFocus(true)?accent:rule);g.drawRoundedRectangle(r,0.0f,b.hasKeyboardFocus(true)?2.0f:1.0f);
        juce::Path p;p.startNewSubPath((float)w-17,(float)h*.44f);p.lineTo((float)w-12,(float)h*.59f);p.lineTo((float)w-7,(float)h*.44f);g.setColour(muted);g.strokePath(p,juce::PathStrokeType(1.5f));
    }
};
MasherEditor::MasherEditor(MasherProcessor& p):AudioProcessorEditor(&p),proc(p),look(std::make_unique<MasherLookAndFeel>()){
    setLookAndFeel(look.get());setOpaque(true);setWantsKeyboardFocus(false);
    title.setText(proc.getName().replace("Masher ",juce::String::fromUTF8("坏DJ ")),juce::dontSendNotification);configureLabel(title,25.0f,look->ink,true);
    subtitle.setText(MASHER_MODE==0?"Live capture into evolving grains":MASHER_MODE==1?"Long contours for sustained audio":MASHER_MODE==2?"Four bars to capture. Four bars to reply.":MASHER_MODE==3?"Two distances. Space between the hits.":"Elastic time and moving pitch",juce::dontSendNotification);configureLabel(subtitle,14.0f,look->muted);
    configureLabel(status,17.0f,look->ink,true);status.setName("Processor status");status.setComponentID("processor-status");configureLabel(statusHelp,14.0f,look->muted);statusHelp.setName("Status help");statusHelp.setComponentID("status-help");configureLabel(timing,14.0f,look->muted);timing.setName("Timing source");timing.setJustificationType(juce::Justification::centredRight);
    configureLabel(memoryNote,14.0f,look->muted);memoryNote.setText("Parameters saved; temporary audio is not restored.",juce::dontSendNotification);
    for(auto* c:{&title,&subtitle,&status,&statusHelp,&timing,&memoryNote,&slowLabel,&detailLabel,&gridLabel,&echoTimes,&motifDepthLabel,&motifRateLabel})addAndMakeVisible(c);
    preset.setName("Factory preset");preset.setComponentID("preset");preset.setTooltip("Apply a factory preset. Cancels Home, releases Hold and clears temporary audio.");preset.addItemList({"Ready","Vivid","Subtle"},1);preset.setSelectedId(proc.getCurrentProgram()+1,juce::dontSendNotification);preset.onChange=[this]{proc.setCurrentProgram(preset.getSelectedId()-1);refreshStatus();};addAndMakeVisible(preset);
    reload.setName("Reload preset");reload.setComponentID("action-reload");reload.setTooltip("Reapply the selected factory preset. Cancels Home, releases Hold and clears captured audio and tails.");reload.onClick=[this]{proc.setCurrentProgram(proc.getCurrentProgram());refreshStatus();};addAndMakeVisible(reload);
    for(int i=0;i<10;++i){auto& s=knobs[(size_t)i];auto& l=labels[(size_t)i];s.setSliderStyle(i<6?juce::Slider::RotaryHorizontalVerticalDrag:juce::Slider::LinearHorizontal);s.setTextBoxStyle(i<6?juce::Slider::TextBoxBelow:i<8?juce::Slider::TextBoxAbove:juce::Slider::TextBoxRight,false,i<8?106:70,i<8?26:24);s.setNumDecimalPlacesToDisplay(i==7?1:2);s.setName(proc.state.getParameter(ids[i])->getName(40));s.setComponentID(juce::String("param-")+ids[i]);s.setWantsKeyboardFocus(true);s.setScrollWheelEnabled(false);
        s.setTooltip(i==6?"Dry / wet mix. Editing cancels an active Home transition.":i==7?"Output level in dB. Editing cancels an active Home transition.":i==8?"Depth of the slow contour. Zero removes this layer; its cycle is independent.":i==9?"Depth of beat-synced detail. Zero removes this layer; its cycle is independent.":proc.state.getParameter(ids[i])->getName(40)+". Drag or type a value; Shift-drag for fine adjustment.");
        addAndMakeVisible(s);configureLabel(l,i<6?13.0f:14.0f,i<8?look->ink:look->muted,i<6);l.setText(proc.state.getParameter(ids[i])->getName(40),juce::dontSendNotification);l.setJustificationType(i<6?juce::Justification::centred:juce::Justification::centredLeft);addAndMakeVisible(l);attachments.push_back(std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.state,ids[i],s));if(i!=7)percentage(s);else s.setTextValueSuffix(" dB");
    }
    slowRate.setName("Long Cycle");slowRate.setComponentID("param-slowrate");detailRate.setName("Detail Cycle");detailRate.setComponentID("param-detailrate");slowRate.addItemList({"1 bar","2 bars","4 bars","8 bars","16 bars"},1);detailRate.addItemList({"1/16 note","1/8 note","1/4 note","1/2 note","1 bar","2 bars"},1);slowRate.setTooltip("One complete slow contour. The depth is independent.");detailRate.setTooltip("One complete detail cycle. This does not set Fragment triggering.");slowLabel.setText("Long cycle",juce::dontSendNotification);detailLabel.setText("Detail cycle",juce::dontSendNotification);for(auto* l:{&slowLabel,&detailLabel,&gridLabel,&motifRateLabel})configureLabel(*l,14.0f,look->muted);for(auto* c:{&slowRate,&detailRate})addAndMakeVisible(c);
    slowAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc.state,"slowrate",slowRate);detailAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc.state,"detailrate",detailRate);
    hold.setName("Hold");hold.setComponentID("action-hold");hold.setWantsKeyboardFocus(true);hold.setTooltip(MASHER_MODE==0?"Freeze new capture and musical motion; captured grains continue. Empty memory needs Hold off or Reload, then source audio.":MASHER_MODE==2?"Freeze the musical clock and stop new capture or fragment triggers; existing tails continue.":MASHER_MODE==1?"Freeze musical motion; incoming audio continues through the current tone.":"Stop new sends and freeze musical motion; existing echoes continue to decay.");addAndMakeVisible(hold);holdAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.state,"hold",hold);
    clear.setName("Clear capture");clear.setComponentID("action-clear");clear.setTooltip("Clear temporary audio memory and cancel Home. Keeps tone parameters and Hold; this audio cannot be restored with Undo.");clear.onClick=[this]{proc.requestClear();};addAndMakeVisible(clear);
    home.setName("Home - 1 bar");home.setComponentID("action-home");home.setTooltip("Submit Mix 0% and Output 0 dB, then fade the audio over one bar. Keeps tone, Hold and memory. Editing Mix or Output cancels the fade.");home.onClick=[this]{proc.requestHome();refreshStatus();};addAndMakeVisible(home);for(auto* b:{&reload,&clear,&home})b->setWantsKeyboardFocus(true);
    if(MASHER_MODE==2){grid.setName("Fragment Grid");grid.setComponentID("param-grid");grid.addItemList({"1/16 note","1/8 note","1/4 note"},1);grid.setTooltip("When captured fragments trigger. Independent from Motif Cycle, which controls colour and accents.");gridLabel.setText("Fragment Grid",juce::dontSendNotification);addAndMakeVisible(grid);gridAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc.state,"grid",grid);}
    else if(MASHER_MODE==3||MASHER_MODE==4){gridLabel.setText(MASHER_MODE==3?"Echo taps":"Tape time",juce::dontSendNotification);echoTimes.setText(MASHER_MODE==3?"3/16 + 3/8 notes":"70 - 270 ms + motion",juce::dontSendNotification);configureLabel(echoTimes,13.0f,look->ink);}
    motifDepthLabel.setText("Motif depth",juce::dontSendNotification);configureLabel(motifDepthLabel,14.0f,look->muted);motifRateLabel.setText("Motif cycle",juce::dontSendNotification);motifDepth.setSliderStyle(juce::Slider::LinearHorizontal);motifDepth.setTextBoxStyle(juce::Slider::TextBoxRight,false,70,24);motifDepth.setName("Motif Depth");motifDepth.setComponentID("param-motifdepth");motifDepth.setWantsKeyboardFocus(true);motifDepth.setScrollWheelEnabled(false);motifDepth.setTooltip("Depth of independent 16-step colour and accents. Reply develops a related answer in the second four bars; zero disables this layer.");motifRate.setName("Motif Cycle");motifRate.setComponentID("param-motifrate");motifRate.addItemList({"1 bar / 1/16 grid","2 bars / 1/8 grid","4 bars / 1/4 grid"},1);motifRate.setTooltip("One full 16-step motif. Fragment Grid separately sets the actual fragment trigger rhythm.");addAndMakeVisible(motifDepth);addAndMakeVisible(motifRate);motifDepthAttachment=std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.state,"motifdepth",motifDepth);motifRateAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc.state,"motifrate",motifRate);percentage(motifDepth);
    int order=1;preset.setExplicitFocusOrder(order++);reload.setExplicitFocusOrder(order++);hold.setExplicitFocusOrder(order++);home.setExplicitFocusOrder(order++);for(int i=0;i<6;++i)knobs[(size_t)i].setExplicitFocusOrder(order++);knobs[8].setExplicitFocusOrder(order++);slowRate.setExplicitFocusOrder(order++);knobs[9].setExplicitFocusOrder(order++);detailRate.setExplicitFocusOrder(order++);motifDepth.setExplicitFocusOrder(order++);motifRate.setExplicitFocusOrder(order++);knobs[6].setExplicitFocusOrder(order++);knobs[7].setExplicitFocusOrder(order++);grid.setExplicitFocusOrder(order++);clear.setExplicitFocusOrder(order++);
    initialiseHelp();setSize(940,620);setResizable(true,true);setResizeLimits(800,620,1400,920);refreshStatus();startTimerHz(8);
}
MasherEditor::~MasherEditor(){stopTimer();for(int i=0;i<getNumChildComponents();++i)getChildComponent(i)->setLookAndFeel(nullptr);setLookAndFeel(nullptr);}
void MasherEditor::refreshStatus(){
    const auto raw=proc.statusText();const bool held=proc.state.getRawParameterValue("hold")->load()>.5f;const bool returning=raw.contains("Returning home");const auto divider=juce::String("   |   ");const auto clock=raw.contains(divider)?raw.upToFirstOccurrenceOf(divider,false,false):juce::String();auto main=raw.contains(divider)?raw.fromFirstOccurrenceOf(divider,false,false).trim():raw;juce::String help="Parameters saved; temporary audio is not restored.";
    if(returning)help="Targets set; audio fades over one bar. Hold and memory stay.";
    else if(raw.contains("Unsupported sample rate"))help="Use a supported 8 - 192 kHz sample rate; current output is dry.";
    else if(MASHER_MODE==0&&held){const bool empty=raw.contains("Feed audio");main=empty?"Hold on / memory empty":"Audio captured / Hold on";help=empty?"Release Hold or Reload, then feed source audio.":"Capture and motion held; grains keep playing.";}
    else if(MASHER_MODE==2&&raw.contains("Waiting")){main=held?"Hold on / no complete call":"Waiting for a complete 4-bar call";help=held?"Release Hold and play from an 8-bar phrase start.":"Play from the phrase start: four bars in, four bars reply.";}
    else if(MASHER_MODE==3||MASHER_MODE==4)help=held?"Hold on: no new sends; existing tails keep decaying.":"Feed source audio; Hold stops new sends, not the tails.";
    else if(MASHER_MODE==1)help=held?"Hold on: motion held; incoming audio still passes.":"Dry source plus a moving high-passed colour and space layer.";
    else if(MASHER_MODE==0)help="Feed source audio to capture; Hold keeps a discovered texture.";
    status.setText(main,juce::dontSendNotification);statusHelp.setText(help,juce::dontSendNotification);timing.setText(clock,juce::dontSendNotification);labels[6].setText(returning?"Mix target":"Mix",juce::dontSendNotification);labels[7].setText(returning?"Output target":"Output",juce::dontSendNotification);preset.setSelectedId(proc.getCurrentProgram()+1,juce::dontSendNotification);
}
void MasherEditor::timerCallback(){refreshStatus();updateHelpContext();}
void MasherEditor::paint(juce::Graphics& g){g.fillAll(look->ground);g.setColour(look->surface);g.fillRect(performancePanel);g.fillRect(outputPanel);if(productMark)productMark->drawWithin(g,{20.0f,10.0f,48.0f,48.0f},juce::RectanglePlacement::centred,1.0f);}
void MasherEditor::resized(){
    const int w=getWidth(),h=getHeight();const float sy=(float)h/620.0f;const auto y=[sy](int v){return juce::roundToInt((float)v*sy);};const int content=w-56;const int motionWidth=juce::roundToInt((float)content*.73f),outX=28+motionWidth+18;
    title.setBounds(82,16,w-360,34);subtitle.setBounds(82,53,w-110,22);reload.setBounds(w-250,24,96,34);preset.setBounds(w-144,24,116,34);performancePanel={28.0f,(float)y(88),(float)content,(float)y(92)};
    status.setBounds(44,y(105),w-366,y(30));statusHelp.setBounds(44,y(138),w-366,y(36));hold.setBounds(w-292,y(107),100,36);home.setBounds(w-180,y(107),136,36);timing.setBounds(w-292,y(151),248,20);
    const int cell=content/6;for(int i=0;i<6;++i){const int x=28+i*content/6;knobs[(size_t)i].setBounds(x,y(194),cell-4,y(112));labels[(size_t)i].setBounds(x,y(308),cell-4,22);}
    const int sliderWidth=juce::roundToInt((float)motionWidth*.49f),cycleX=28+sliderWidth+26,cycleW=motionWidth-sliderWidth-26;
    for(int row=0;row<3;++row){const int top=y(346+row*68);auto& depth=row==2?motifDepth:knobs[row==0?8:9];auto& label=row==2?motifDepthLabel:labels[row==0?8:9];auto& rate=row==0?slowRate:row==1?detailRate:motifRate;auto& rateLabel=row==0?slowLabel:row==1?detailLabel:motifRateLabel;label.setBounds(28,top,sliderWidth,22);depth.setBounds(28,top+y(25),sliderWidth,y(32));rateLabel.setBounds(cycleX,top,cycleW,22);rate.setBounds(cycleX,top+y(25),cycleW,y(32));}
    outputPanel={(float)outX,(float)y(346),(float)(w-28-outX),(float)y(204)};for(int i=0;i<2;++i){const int top=y(357+i*90);labels[(size_t)(6+i)].setBounds(outX+16,top,w-outX-60,22);knobs[(size_t)(6+i)].setBounds(outX+16,top+y(25),w-outX-60,y(53));}
    if(MASHER_MODE==2||MASHER_MODE==3||MASHER_MODE==4){memoryNote.setVisible(false);gridLabel.setBounds(28,y(560),100,30);grid.setBounds(134,y(560),160,30);echoTimes.setBounds(134,y(560),240,30);}else{gridLabel.setVisible(false);echoTimes.setVisible(false);memoryNote.setBounds(28,y(560),w-220,30);}
    clear.setBounds(w-172,y(558),144,36);
    helpOpen.setBounds(w-294,h-28,78,24);helpLanguage.setBounds(w-208,h-28,180,24);
    helpPanel.setBounds(28,y(88),w-56,h-y(88)-64);
    const int hw=helpPanel.getWidth(),hh=helpPanel.getHeight();helpHeading.setBounds(16,8,hw-120,28);helpClose.setBounds(hw-96,8,80,28);helpState.setBounds(16,40,hw-32,54);helpDocument.setBounds(16,100,hw-32,hh-162);themeChoice.setBounds(16,hh-48,220,32);
}

void MasherEditor::initialiseHelp(){
    helpEntries=huaidjHelp::catalogue();
    for(auto& entry:helpEntries)if(entry.id.startsWith("param-"))if(auto* parameter=proc.state.getParameter(entry.id.substring(6)))entry.title=parameter->getName(64);
    juce::PropertiesFile::Options options;options.applicationName="HuaiDJ-Audio-Help";options.filenameSuffix="settings";options.folderName="HuaiDJ";options.osxLibrarySubFolder="Application Support";options.millisecondsBeforeSaving=0;options.storageFormat=juce::PropertiesFile::storeAsXML;
    auto file=options.getDefaultFile();const auto sandbox=juce::SystemStats::getEnvironmentVariable("HUAIDJ_HELP_SETTINGS_DIR",{});if(sandbox.isNotEmpty())file=juce::File(sandbox).getChildFile("help-language.settings");
    helpPreferences=std::make_unique<juce::PropertiesFile>(file,options);helpPreference=juce::jlimit(0,3,helpPreferences->getIntValue("helpLanguage",0));
    helpLanguage.setName("Help language");helpLanguage.setComponentID("help-language");helpLanguage.addItemList({"Auto (Windows UI)",juce::String::fromUTF8("中文"),"English",juce::String::fromUTF8("中英双语 / Both")},1);helpLanguage.setSelectedId(helpPreference+1,juce::dontSendNotification);
    helpLanguage.onChange=[this]{helpPreference=helpLanguage.getSelectedId()-1;helpPreferences->setValue("helpLanguage",helpPreference);helpPreferences->saveIfNeeded();updateHelpLanguage();if(helpPanel.isVisible())showHelpManual();};
    addAndMakeVisible(helpLanguage);helpOpen.setName("Full help manual");helpOpen.setComponentID("help-open");helpOpen.onClick=[this]{showHelpManual();};addAndMakeVisible(helpOpen);
    addChildComponent(helpPanel);helpPanel.setOpaque(true);helpPanel.setFocusContainerType(juce::Component::FocusContainerType::focusContainer);helpPanel.setColour(juce::ResizableWindow::backgroundColourId,look->surface);helpPanel.setName("Context help panel");helpPanel.setComponentID("help-panel");
    helpHeading.setName("Help heading");configureLabel(helpHeading,18,look->ink,true);helpPanel.addAndMakeVisible(helpHeading);
    helpState.setName("Help current state");configureLabel(helpState,14,look->muted);helpPanel.addAndMakeVisible(helpState);
    helpDocument.setName("Help manual document");helpDocument.setComponentID("help-document");helpDocument.setMultiLine(true);helpDocument.setReadOnly(true);helpDocument.setScrollbarsShown(true);helpDocument.setReturnKeyStartsNewLine(true);helpDocument.setFont(juce::Font(juce::FontOptions(monoTypeface()).withPointHeight(16).withFallbacks({"Noto Sans SC","Microsoft YaHei"})));helpDocument.setColour(juce::TextEditor::backgroundColourId,look->surface);helpDocument.setColour(juce::TextEditor::textColourId,look->ink);helpPanel.addAndMakeVisible(helpDocument);
    helpClose.setName("Close help manual");helpClose.setComponentID("help-close");helpClose.setTooltip(juce::String::fromUTF8("关闭说明书，不改变声音。\nClose the manual without changing audio."));helpClose.onClick=[this]{closeHelpManual();};helpPanel.addAndMakeVisible(helpClose);
    themeChoice.setName("UI theme");themeChoice.setComponentID("ui-theme");themeChoice.addItem(juce::String::fromUTF8("Night / 夜间"),1);themeChoice.addItem(juce::String::fromUTF8("Day / 白天"),2);
    themeChoice.setSelectedId(helpPreferences->getIntValue("uiTheme",0)==1?2:1,juce::dontSendNotification);
    themeChoice.setTooltip(juce::String::fromUTF8("只改变插件界面；不改变声音，也不自动推测Live主题。\nChanges this plugin UI only; no audio change or inferred Live theme."));
    themeChoice.onChange=[this]{helpPreferences->setValue("uiTheme",themeChoice.getSelectedId()-1);helpPreferences->saveIfNeeded();applyTheme();};helpPanel.addAndMakeVisible(themeChoice);themeChoice.setExplicitFocusOrder(3);applyTheme();
    helpOpen.setExplicitFocusOrder(30);helpLanguage.setExplicitFocusOrder(31);helpClose.setExplicitFocusOrder(1);helpDocument.setExplicitFocusOrder(2);
    getProperties().set("huaidj.help.settingsFile",file.getFullPathName());getProperties().set("huaidj.help.hostLanguageSupported",false);getProperties().set("huaidj.help.hostInfoViewVerified",false);updateHelpLanguage();
}
void MasherEditor::updateHelpLanguage(){
    const auto system=juce::SystemStats::getDisplayLanguage();helpResolved=huaidjHelp::resolve(helpPreference,{},system);
    getProperties().set("huaidj.help.language",helpResolved);getProperties().set("huaidj.help.languageSource",helpPreference?"manual":huaidjHelp::code(system)?"Windows preferred UI language":"English fallback");
    std::function<void(juce::Component&)> apply=[&](juce::Component& c){for(const auto& e:helpEntries)if(c.getComponentID()==e.id){const auto zh=e.zh.upToFirstOccurrenceOf(juce::String::fromUTF8("。"),true,false);const auto en=e.en.upToFirstOccurrenceOf(". ",false,false);auto summary=helpResolved==huaidjHelp::chinese?zh:helpResolved==huaidjHelp::bilingual?zh+"\n"+en:en;if(auto* t=dynamic_cast<juce::SettableTooltipClient*>(&c))t->setTooltip(summary+"\nHelp: full manual");break;}for(auto* child:c.getChildren())apply(*child);};apply(*this);
}
juce::String MasherEditor::helpIdFor(juce::Component* c) const{
    if(c==nullptr||!isParentOf(c))return {};
    while(c&&c!=this){for(const auto& e:helpEntries)if(c->getComponentID()==e.id)return e.id;c=c->getParentComponent();}return {};
}
void MasherEditor::updateHelpContext(){
    auto* focus=juce::Component::getCurrentlyFocusedComponent();auto id=helpIdFor(focus);auto* hovered=isMouseOver(true)?getComponentAt(getMouseXYRelative()):nullptr;const auto hoverId=helpIdFor(hovered);if(hoverId.isNotEmpty())id=hoverId;
    if(!helpPanel.isVisible()){
        if(id.isNotEmpty()&&id!="help-open"&&id!="help-language")lastHelpId=id;else if(id.isEmpty())lastHelpId.clear();
        if(hoverId.isNotEmpty()&&!focusTipId.isEmpty()&&focusTipId!=hoverId){tooltip.hideTip();focusTipId.clear();}
        if(getPeer()!=nullptr&&hoverId.isEmpty()&&id.isNotEmpty()&&focusTipId!=id){for(const auto& e:helpEntries)if(e.id==id)tooltip.displayTip(localPointToGlobal(juce::Point<int>(28,getHeight()-90)),huaidjHelp::render(e,helpResolved));focusTipId=id;}
        if(id.isEmpty()&&!focusTipId.isEmpty()){tooltip.hideTip();focusTipId.clear();}
    }else helpState.setText(huaidjHelp::readout(proc,lastHelpId,helpResolved),juce::dontSendNotification);
    getProperties().set("huaidj.help.contextId",id);getProperties().set("huaidj.help.focusTipId",focusTipId);
}
void MasherEditor::showHelpManual(){
    if(!helpPanel.isVisible())for(auto* c:getChildren()){const auto id=c->getComponentID();if(id.startsWith("param-")||id.startsWith("action-")||id=="preset"){helpDisabledControls.emplace_back(c,c->isEnabled());c->setEnabled(false);}}
    helpHeading.setText(juce::String::fromUTF8("坏DJ / HuaiDJ — ")+(helpResolved==huaidjHelp::chinese?juce::String::fromUTF8("完整说明书"):helpResolved==huaidjHelp::bilingual?juce::String::fromUTF8("说明书 / Manual"):juce::String("Full manual")),juce::dontSendNotification);
    juce::String text;
    if(helpResolved!=huaidjHelp::english)text+=juce::String::fromUTF8("帮助语言来源：")+getProperties()["huaidj.help.languageSource"].toString()+juce::String::fromUTF8("。当前VST接口未可靠取得Live界面语言，也未证实可以逐控件写入Live左侧Info View。本页是插件内替代帮助，不是宿主Info已验收。\n\n");
    if(helpResolved!=huaidjHelp::chinese)text+="Language source: "+getProperties()["huaidj.help.languageSource"].toString()+". Live UI language is not reliably available through the current VST interface. Per-control Live Info View integration is unverified. This is the plugin-local alternative, not host acceptance.\n\n";
    for(const auto& e:helpEntries)if(e.id==lastHelpId)text+=e.title+"\n"+huaidjHelp::render(e,helpResolved)+"\n\n";
    for(const auto& e:helpEntries)text+=e.title+"\n"+huaidjHelp::render(e,helpResolved)+"\n\n";
    helpDocument.setText(text,false);helpDocument.applyColourToAllText(look->ink);helpState.setText(huaidjHelp::readout(proc,lastHelpId,helpResolved),juce::dontSendNotification);helpPanel.setVisible(true);helpPanel.toFront(false);resized();helpDocument.setCaretPosition(0);if(getPeer()!=nullptr)helpDocument.grabKeyboardFocus();getProperties().set("huaidj.help.document",text);tooltip.hideTip();
}
void MasherEditor::closeHelpManual(){helpPanel.setVisible(false);for(auto& item:helpDisabledControls)item.first->setEnabled(item.second);helpDisabledControls.clear();tooltip.hideTip();if(getPeer()!=nullptr)helpOpen.grabKeyboardFocus();}

void MasherEditor::applyTheme(){
    const bool day=themeChoice.getSelectedId()==2;look->setDay(day);
    productMark=juce::Drawable::createFromSVGString(juce::String::fromUTF8(day?huaidjV4::productsDay[MASHER_MODE]:huaidjV4::productsNight[MASHER_MODE]));
    std::function<void(juce::Component&)> labelsToInk=[&](juce::Component& c){if(auto* l=dynamic_cast<juce::Label*>(&c))l->setColour(juce::Label::textColourId,look->ink);for(auto* child:c.getChildren())labelsToInk(*child);};labelsToInk(*this);
    for(auto* l:{&subtitle,&statusHelp,&timing,&memoryNote,&slowLabel,&detailLabel,&gridLabel,&motifDepthLabel,&motifRateLabel,&helpState})l->setColour(juce::Label::textColourId,look->muted);
    labels[8].setColour(juce::Label::textColourId,look->muted);labels[9].setColour(juce::Label::textColourId,look->muted);
    helpPanel.setColour(juce::ResizableWindow::backgroundColourId,look->surface);helpDocument.setColour(juce::TextEditor::backgroundColourId,look->surface);helpDocument.setColour(juce::TextEditor::textColourId,look->ink);helpDocument.applyColourToAllText(look->ink);
    getProperties().set("huaidj.assets.version","4.0.0");getProperties().set("huaidj.assets.productMarkLoaded",productMark!=nullptr);getProperties().set("huaidj.ui.repeatedFooter",false);
    getProperties().set("huaidj.ui.theme",day?"day":"night");getProperties().set("huaidj.ui.embeddedFont",monoTypeface()!=nullptr?monoTypeface()->getName():juce::String());getProperties().set("huaidj.ui.hostThemeDetected",false);
    sendLookAndFeelChange();repaint();
}
