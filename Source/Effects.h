#pragma once
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <vector>

// Audio-thread-only state; all storage is allocated in prepare().
class BloomEffects {
public:
    void prepare(double sr, int maxBlock) {
        sampleRate = sr;
        chorus.prepare({sr, static_cast<juce::uint32>(maxBlock), 2});
        chorus.setCentreDelay(12.0f);
        chorus.setFeedback(.08f);
        reverb.setSampleRate(sr);
        for (auto& c : echo) c.assign(static_cast<size_t>(sr*3.1)+4, 0.0f);
        position = 0;
        for (auto* s : {&delayFrames, &delayMix, &width, &output, &roomMix}) s->reset(sr, .05);
        delayFrames.setCurrentAndTargetValue(static_cast<float>(sr*.375));
        delayMix.setCurrentAndTargetValue(0);
        roomMix.setCurrentAndTargetValue(0);
        width.setCurrentAndTargetValue(1);
        output.setCurrentAndTargetValue(.707f);
        wet.setSize(2,maxBlock);
        reset();
    }
    void reset() {
        chorus.reset(); reverb.reset();
        for (auto& c : echo) std::fill(c.begin(),c.end(),0.0f);
        previousInput.fill(0); previousOutput.fill(0); damping.fill(0); position=0;
    }
    void process(juce::AudioBuffer<float>& audio, int count, float ch, float space,
                 float delay, float stereo, float db, float motion, double bpm, int division) {
        chorus.setRate(.17f + motion*.45f);
        chorus.setDepth(.28f + ch*.55f);
        chorus.setMix(ch*.52f);
        juce::dsp::AudioBlock<float> block(audio);
        auto sub=block.getSubBlock(0,static_cast<size_t>(count));
        juce::dsp::ProcessContextReplacing<float> context(sub);
        chorus.process(context);
        static constexpr float beats[] = {1.0f, .5f, .75f, 2.0f};
        delayFrames.setTargetValue(static_cast<float>(sampleRate*60.0/juce::jlimit(30.0,300.0,bpm))*beats[juce::jlimit(0,3,division)]);
        delayMix.setTargetValue(delay*.58f);
        roomMix.setTargetValue(space*.55f);
        width.setTargetValue(stereo*1.5f);
        output.setTargetValue(juce::Decibels::decibelsToGain(db));
        auto* left=audio.getWritePointer(0); auto* right=audio.getWritePointer(1);
        for(int n=0;n<count;++n) {
            const float d=juce::jlimit(1.0f,static_cast<float>(echo[0].size()-2),delayFrames.getNextValue());
            float read=static_cast<float>(position)-d;
            if(read<0)read+=static_cast<float>(echo[0].size());
            const auto a=static_cast<size_t>(read), b=(a+1)%echo[0].size();
            const float f=read-static_cast<float>(a);
            const float dl=echo[0][a]+f*(echo[0][b]-echo[0][a]);
            const float dr=echo[1][a]+f*(echo[1][b]-echo[1][a]);
            damping[0]+=.19f*(dl-damping[0]); damping[1]+=.19f*(dr-damping[1]);
            echo[0][position]=left[n]+damping[1]*.37f;
            echo[1][position]=right[n]+damping[0]*.37f;
            position=(position+1)%echo[0].size();
            const float mix=delayMix.getNextValue();
            left[n]+=dl*mix; right[n]+=dr*mix;
        }
        wet.copyFrom(0,0,audio,0,0,count); wet.copyFrom(1,0,audio,1,0,count);
        juce::Reverb::Parameters rp;
        rp.roomSize=.7f+space*.25f; rp.damping=.43f; rp.wetLevel=1; rp.dryLevel=0; rp.width=1; rp.freezeMode=0;
        reverb.setParameters(rp);
        reverb.processStereo(wet.getWritePointer(0),wet.getWritePointer(1),count);
        const float dc=static_cast<float>(std::exp(-2.0*juce::MathConstants<double>::pi*12.0/sampleRate));
        for(int n=0;n<count;++n) {
            const float room=roomMix.getNextValue();
            float l=left[n]+wet.getSample(0,n)*room, r=right[n]+wet.getSample(1,n)*room;
            const float mid=(l+r)*.5f, side=(l-r)*.5f*width.getNextValue(), gain=output.getNextValue();
            std::array<float,2> values{(mid+side)*gain,(mid-side)*gain};
            for(int c=0;c<2;++c) {
                float x=values[static_cast<size_t>(c)];
                if(!std::isfinite(x))x=0;
                float y=x-previousInput[c]+dc*previousOutput[c];
                previousInput[c]=x; previousOutput[c]=y;
                // Transparent below -2.5 dBFS; a smooth bounded knee protects dense chords.
                if(std::abs(y)>.75f)y=std::copysign(.75f+.14f*std::tanh((std::abs(y)-.75f)/.14f),y);
                audio.setSample(c,n,y);
            }
        }
    }
private:
    double sampleRate=48000;
    juce::dsp::Chorus<float> chorus;
    juce::Reverb reverb;
    juce::AudioBuffer<float> wet;
    std::array<std::vector<float>,2> echo;
    size_t position=0;
    std::array<float,2> previousInput{},previousOutput{},damping{};
    juce::SmoothedValue<float> delayFrames,delayMix,width,output,roomMix;
};
