#pragma once
#include "PluginProcessor.h"

class BloomLook final : public juce::LookAndFeel_V4 {
public:
    BloomLook();
    juce::Label* createSliderTextBox(juce::Slider&) override;
    void drawRotarySlider(juce::Graphics&,int,int,int,int,float,float,float,juce::Slider&) override;
    void drawButtonBackground(juce::Graphics&,juce::Button&,const juce::Colour&,bool,bool) override;
};

class BloomEditor final : public juce::AudioProcessorEditor,private juce::Timer,private juce::ListBoxModel {
public:
    explicit BloomEditor(BloomProcessor&);
    ~BloomEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    using SliderAttachment=juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment=juce::AudioProcessorValueTreeState::ButtonAttachment;
    struct LayerControls {
        juce::Label name;
        juce::TextButton power{"ON"};
        juce::Slider gain,pan,tune;
        std::unique_ptr<ButtonAttachment> buttonAttachment;
        std::array<std::unique_ptr<SliderAttachment>,3> sliderAttachments;
    };
    void timerCallback() override;
    int getNumRows() override {return static_cast<int>(rows.size());}
    void paintListBoxItem(int,juce::Graphics&,int,int,bool) override;
    void selectedRowsChanged(int) override;
    void filter();
    void refreshPreset();
    void configureSlider(juce::Slider&,const juce::String&,bool rotary);
    void savePreset();
    void loadPreset();
    BloomProcessor& processor;
    BloomLook look;
    juce::ListBox browser;
    juce::TextEditor search;
    juce::ComboBox category,division;
    juce::TextButton previous{"<"},next{">"},save{"SAVE"},load{"LOAD"},panic{"PANIC"};
    std::array<juce::Slider,8> knobs;
    std::array<juce::Label,8> labels;
    std::array<std::unique_ptr<SliderAttachment>,8> attachments;
    std::array<LayerControls,4> layers;
    juce::Slider delay;
    std::unique_ptr<SliderAttachment> delayAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> divisionAttachment;
    juce::MidiKeyboardComponent keyboard;
    juce::TooltipWindow tooltips;
    std::unique_ptr<juce::FileChooser> chooser;
    std::vector<int> rows;
    int displayed=-2;
    bool selecting=false;
    juce::Rectangle<int> display,controlArea,layerArea;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BloomEditor)
};
