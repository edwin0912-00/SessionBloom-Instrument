#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <sfizz.h>
#include "Effects.h"
#include <array>
#include <atomic>
#include <vector>

class BloomProcessor final : public juce::AudioProcessor, private juce::Thread, private juce::AsyncUpdater {
public:
    struct Preset { juce::String id,name,category,description,sfz; juce::var data; };
    BloomProcessor();
    ~BloomProcessor() override;
    const juce::String getName() const override { return "SessionBloom"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 25.0; }
    int getNumPrograms() override { return static_cast<int>(presets.size()); }
    int getCurrentProgram() override { return requestedIndex.load(); }
    void setCurrentProgram(int index) override { requestPreset(index,true); }
    const juce::String getProgramName(int i) override { return validIndex(i)?presets[static_cast<size_t>(i)].name:juce::String(); }
    void changeProgramName(int,const juce::String&) override {}
    void prepareToPlay(double,int) override;
    void releaseResources() override;
    void reset() override;
    bool isBusesLayoutSupported(const BusesLayout& b) const override { return b.getMainOutputChannelSet()==juce::AudioChannelSet::stereo() && b.getMainInputChannelSet().isDisabled(); }
    void processBlock(juce::AudioBuffer<float>&,juce::MidiBuffer&) override;
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*,int) override;
    void requestPreset(int,bool applyDefaults);
    bool validIndex(int i) const { return i>=0 && i<static_cast<int>(presets.size()); }
    bool isLoading() const { const auto s=requestedSerial.load();return s!=activeSerial.load()&&s!=failedSerial.load(); }
    int activePreset() const { return activeIndex.load(); }
    juce::String errorText() const { const juce::ScopedLock l(errorLock); return error; }
    float meterLevel() const { return meter.load(); }
    int voiceCount() const { return voices.load(); }
    bool waitUntilReady(int milliseconds=20000);
    juce::File contentRoot;
    std::vector<Preset> presets;
    juce::AudioProcessorValueTreeState parameters;
    juce::MidiKeyboardState keyboard;
    static juce::AudioProcessorValueTreeState::ParameterLayout makeParameters();

private:
    struct Engine {
        sfizz_synth_t* synth=sfizz_create_synth();
        int index=0; uint64_t serial=0;
        bool defaults=false,freewheel=false;
        float trim=1.0f;
        ~Engine(){sfizz_free(synth);}
    };
    static constexpr int chunkSize=1024, retirementSize=8;
    void run() override;
    void handleAsyncUpdate() override;
    void loadFailed(uint64_t,const juce::String&);
    void setError(const juce::String&);
    void clearEngines();
    bool retire(Engine*);
    void collectRetired();
    void adoptPending();
    void sendEvent(Engine*,const juce::MidiMessage&,int);
    void updateControls(Engine*);
    void renderEngine(Engine*,juce::AudioBuffer<float>&,int);
    void applyDefaults(int);
    std::atomic<int> requestedIndex{0},activeIndex{-1};
    std::atomic<uint64_t> requestedSerial{1},activeSerial{0};
    std::atomic<uint64_t> failedSerial{0};
    std::atomic<bool> wantsDefaults{false};
    std::atomic<Engine*> prepared{nullptr};
    std::atomic<Engine*> pending{nullptr};
    Engine* active=nullptr;
    Engine* fading=nullptr;
    int fadeRemaining=0,fadeLength=2048;
    std::array<Engine*,retirementSize> retired{};
    std::atomic<unsigned> retireWrite{0},retireRead{0};
    std::atomic<bool> needsReset{false};
    std::atomic<float> meter{0};
    std::atomic<int> voices{0};
    double sampleRateHz=48000;
    juce::AudioBuffer<float> parts,scratch,oldParts;
    BloomEffects effects;
    std::array<juce::SmoothedValue<float>,4> layerGain,layerPan;
    std::array<std::atomic<float>*,4> gainValue{},panValue{},tuneValue{},onValue{};
    std::array<std::atomic<float>*,10> macro{};
    std::array<int,128> noteVelocity{};
    std::array<bool,128> noteHeld{};
    int pedal=0,pitch=0,wheel=0;
    mutable juce::CriticalSection errorLock;
    juce::String error;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BloomProcessor)
};
