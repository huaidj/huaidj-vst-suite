#pragma once
#include "PluginProcessor.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include "HuaiDJHelp.h"
class MasherLookAndFeel;
class MasherEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit MasherEditor(MasherProcessor&);
    ~MasherEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    MasherProcessor& proc;
    std::unique_ptr<MasherLookAndFeel> look;
    juce::Label title,subtitle,status,statusHelp,timing,memoryNote;
    juce::ComboBox preset,slowRate,detailRate,grid;
    juce::Label slowLabel,detailLabel,gridLabel,echoTimes;
    juce::Slider motifDepth;
    juce::ComboBox motifRate;
    juce::Label motifDepthLabel,motifRateLabel;
    juce::ToggleButton hold{"Hold"};
    juce::TextButton clear{"Clear capture"},home{"Home / 1 bar"},reload{"Reload"};
    std::array<juce::Slider,10> knobs;
    std::array<juce::Label,10> labels;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> attachments;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> slowAttachment,detailAttachment,gridAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> holdAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> motifDepthAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> motifRateAttachment;
    juce::Rectangle<float> performancePanel,outputPanel;
    juce::TooltipWindow tooltip {this,650};
    juce::ComboBox helpLanguage,themeChoice;
    std::unique_ptr<juce::Drawable> productMark;
    juce::TextButton helpOpen{"Help / ?"},helpClose{"Close / X"};
    struct HelpSurface : juce::Component {void paint(juce::Graphics& g) override {g.fillAll(findColour(juce::ResizableWindow::backgroundColourId));}} helpPanel;
    juce::Label helpHeading,helpState;
    juce::TextEditor helpDocument;
    std::unique_ptr<juce::PropertiesFile> helpPreferences;
    std::vector<huaidjHelp::Entry> helpEntries;
    std::vector<std::pair<juce::Component*,bool>> helpDisabledControls;
    juce::String lastHelpId,focusTipId;
    int helpPreference=0,helpResolved=2;
    void applyTheme();
    void initialiseHelp();
    void updateHelpLanguage();
    void updateHelpContext();
    void showHelpManual();
    void closeHelpManual();
    juce::String helpIdFor(juce::Component*) const;
    void timerCallback() override;
    void refreshStatus();
};
