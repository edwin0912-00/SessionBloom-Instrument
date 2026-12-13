#include "PluginProcessor.h"
#include <iostream>
#include <fstream>
#include <stdexcept>
#include <CoreFoundation/CoreFoundation.h>

static void require(bool result,const std::string& message){if(!result)throw std::runtime_error(message);}
static void parameter(juce::AudioProcessor& p,const juce::String& id,float v){
    for(auto* param:p.getParameters())if(auto* named=dynamic_cast<juce::RangedAudioParameter*>(param))if(named->paramID==id){named->setValueNotifyingHost(named->convertTo0to1(v));return;}
    for(auto* param:p.getParameters())if(param->getName(100).equalsIgnoreCase(id)){require(v>=0&&v<=1,"Hosted setter expects normalized value");param->setValueNotifyingHost(v);return;}
    throw std::runtime_error("Unknown parameter "+id.toStdString());
}
static float value(juce::AudioProcessor& p,const juce::String& id){for(auto* param:p.getParameters())if(auto* named=dynamic_cast<juce::RangedAudioParameter*>(param))if(named->paramID==id)return named->convertFrom0to1(named->getValue());for(auto* param:p.getParameters())if(param->getName(100).equalsIgnoreCase(id))return param->getValue();throw std::runtime_error("Missing parameter");}
static void wav(const juce::File& file,const juce::AudioBuffer<float>& b,double rate){auto stream=file.createOutputStream();require(stream!=nullptr,"WAV stream");require(stream->setPosition(0)&&stream->truncate().wasOk(),"WAV truncate");juce::WavAudioFormat format;auto writer=std::unique_ptr<juce::AudioFormatWriter>(format.createWriterFor(stream.release(),rate,static_cast<unsigned>(b.getNumChannels()),24,{},0));require(writer!=nullptr,"WAV writer");require(writer->writeFromAudioSampleBuffer(b,0,b.getNumSamples()),"WAV write");}
struct Measure {double peak=0,rms=0,seconds=0;};
static Measure measure(const juce::AudioBuffer<float>& b){Measure m;double sum=0;for(int c=0;c<b.getNumChannels();++c)for(int n=0;n<b.getNumSamples();++n){double x=b.getSample(c,n);require(std::isfinite(x),"Nonfinite output");m.peak=std::max(m.peak,std::abs(x));sum+=x*x;}m.rms=std::sqrt(sum/(b.getNumChannels()*b.getNumSamples()));return m;}
static juce::AudioBuffer<float> render(juce::AudioProcessor& p,const juce::MidiBuffer& score,double sr,double duration,int block=128){
    const int total=static_cast<int>(duration*sr);juce::AudioBuffer<float> output(2,total),buffer(2,block);output.clear();
    auto it=score.cbegin();const auto end=score.cend();
    for(int start=0;start<total;start+=block){const int count=std::min(block,total-start);buffer.setSize(2,count,false,false,true);buffer.clear();juce::MidiBuffer midi;
        while(it!=end&&(*it).samplePosition<start+count){auto e=*it;if(e.samplePosition>=start)midi.addEvent(e.getMessage(),e.samplePosition-start);++it;}
        p.processBlock(buffer,midi);for(int c=0;c<2;++c)output.copyFrom(c,start,buffer,c,0,count);
    }return output;
}
static void note(juce::MidiBuffer& m,double sr,double t,double length,int key,int velocity){m.addEvent(juce::MidiMessage::noteOn(1,key,static_cast<juce::uint8>(velocity)),static_cast<int>(t*sr));m.addEvent(juce::MidiMessage::noteOff(1,key),static_cast<int>((t+length)*sr));}
static void ready(BloomProcessor& p,int preset,double sr=48000,int block=128){p.setNonRealtime(true);p.setCurrentProgram(preset);p.prepareToPlay(sr,block);require(p.waitUntilReady(),"Load failed: "+p.errorText().toStdString());p.reset();}

int main(int argc,char** argv){try{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File root=juce::File::getCurrentWorkingDirectory(),out=root.getChildFile("verification");out.createDirectory();
    const juce::String mode=argc>1?argv[1]:"--probe";
    if(mode=="--host"){
        require(argc>2,"Plugin path required");juce::AudioPluginFormatManager formats;juce::addDefaultFormatsToManager(formats);juce::OwnedArray<juce::PluginDescription> descriptions;
        auto file=juce::File(argv[2]);for(auto* f:formats.getFormats())f->findAllTypesForFile(descriptions,file.getFullPathName());require(!descriptions.isEmpty(),"Plugin scan returned no instruments");
        juce::String error;auto instance=formats.createPluginInstance(*descriptions[0],48000,128,error);require(instance!=nullptr,"Host load: "+error.toStdString());instance->setNonRealtime(true);instance->prepareToPlay(48000,128);instance->setCurrentProgram(0);for(int i=0;i<120;++i)CFRunLoopRunInMode(kCFRunLoopDefaultMode,.01,false);
        juce::MidiBuffer score;for(int n:{48,55,59,64})note(score,48000,.1,1.2,n,90);auto b=render(*instance,score,48000,4.5);auto m=measure(b);require(m.peak>.002&&m.peak<.9,"Hosted output empty/clipped");
        juce::MemoryBlock state;parameter(*instance,"timbre",.432f);instance->getStateInformation(state);parameter(*instance,"timbre",.1f);instance->setStateInformation(state.getData(),static_cast<int>(state.getSize()));require(std::abs(value(*instance,"timbre")-.432f)<.002,"Hosted state restore");
        wav(out.getChildFile("hosted-vst3.wav"),b,48000);instance->releaseResources();std::cout<<"HOST PASS "<<descriptions[0]->name<<" peak="<<m.peak<<" state_bytes="<<state.getSize()<<std::endl;return 0;
    }
    BloomProcessor p;require(p.getNumPrograms()==32,"Expected 32 factory presets");ready(p,0);
    if(mode=="--screenshot"){
        std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());editor->setSize(1040,730);CFRunLoopRunInMode(kCFRunLoopDefaultMode,.1,false);auto image=editor->createComponentSnapshot(editor->getLocalBounds(),true,2.0f);juce::MemoryOutputStream stream;juce::PNGImageFormat png;require(png.writeImageToStream(image,stream)&&out.getChildFile("SessionBloom-interface.png").replaceWithData(stream.getData(),stream.getDataSize()),"Screenshot failed");std::cout<<"SCREENSHOT PASS"<<std::endl;return 0;
    }
    if(mode=="--behavior") {
        auto* report=new juce::DynamicObject();juce::var results(report);
        ready(p,24);parameter(p,"layer2On",0);parameter(p,"chorus",0);parameter(p,"space",0);parameter(p,"delay",0);parameter(p,"motion",0);
        auto single=[&](int velocity,int bend=8192){p.reset();juce::MidiBuffer s;s.addEvent(juce::MidiMessage::pitchWheel(1,bend),0);note(s,48000,.1,1.3,40,velocity);return render(p,s,48000,1.5);};
        auto soft=single(40),hard=single(120);require(measure(hard).rms>measure(soft).rms*1.4,"Velocity expression missing");
        auto frequency=[](const juce::AudioBuffer<float>& b){int crossings=0;for(int n=14401;n<62400;++n)if(b.getSample(0,n-1)<=0&&b.getSample(0,n)>0)++crossings;return static_cast<double>(crossings);};
        auto bent=single(120,16383);const double ratio=frequency(bent)/frequency(hard);require(std::abs(ratio-std::pow(2.,2./12))<.025,"Pitch wheel range incorrect");
        parameter(p,"layer1Tune",12);auto octave=single(120);require(std::abs(frequency(octave)/frequency(hard)-2)<.04,"Layer tuning incorrect");parameter(p,"layer1Tune",0);
        parameter(p,"timbre",.432f);juce::MemoryBlock state;p.getStateInformation(state);auto before=single(90);parameter(p,"timbre",.9f);p.setStateInformation(state.getData(),static_cast<int>(state.getSize()));require(p.waitUntilReady(),"State load failed");auto after=single(90);double delta=0;for(int n=14400;n<60000;++n)delta=std::max(delta,std::abs(static_cast<double>(before.getSample(0,n)-after.getSample(0,n))));require(delta<.0001,"Restored audio differs");
        report->setProperty("velocity_rms_ratio",measure(hard).rms/measure(soft).rms);report->setProperty("pitch_bend_frequency_ratio",ratio);report->setProperty("state_audio_max_difference",delta);
        const auto original=p.presets[1].sfz;const int current=p.activePreset();p.presets[1].sfz="Programs/missing-test.sfz";p.requestPreset(1,true);require(!p.waitUntilReady(5000),"Missing preset accepted");require(p.activePreset()==current&&std::abs(value(p,"timbre")-.432f)<.002,"Missing preset changed playable state");
        out.getChildFile("broken.flac").replaceWithText("deliberately invalid FLAC");out.getChildFile("broken.sfz").replaceWithText("<region> sample=broken.flac key=60\n");p.presets[1].sfz="../verification/broken.sfz";p.requestPreset(1,true);require(!p.waitUntilReady(5000),"Corrupt sample accepted");require(p.activePreset()==current,"Corrupt sample replaced current engine");p.presets[1].sfz=original;
        report->setProperty("missing_and_corrupt_content","rejected; previous sound and parameters retained");
        ready(p,6);juce::AudioBuffer<float> block(2,128);juce::MidiBuffer midi;for(int n=48;n<72;++n)midi.addEvent(juce::MidiMessage::noteOn(1,n,static_cast<juce::uint8>(90)),0);p.processBlock(block,midi);
        for(int i=0;i<180;++i){parameter(p,"timbre",(i%9)/8.f);parameter(p,"motion",(i%7)/6.f);parameter(p,"space",(i%11)/10.f);parameter(p,"delay",(i%5)/4.f);parameter(p,"layer1Pan",(i%9)/4.f-1);p.processBlock(block,midi);require(measure(block).peak<.9,"Automation invalid output");}
        for(int i=0;i<20;++i){p.requestPreset(i%32,true);CFRunLoopRunInMode(kCFRunLoopDefaultMode,.015,false);p.processBlock(block,midi);}
        p.requestPreset(0,true);for(int i=0;i<400&&p.isLoading();++i){CFRunLoopRunInMode(kCFRunLoopDefaultMode,.01,false);p.processBlock(block,midi);}require(!p.isLoading()&&p.activePreset()==0,"Latest preset request not committed");
        p.reset();p.processBlock(block,midi);require(measure(block).peak<1e-7,"Panic did not silence voices and effects");report->setProperty("automation_and_fast_switch","passed");report->setProperty("panic","voices and tails silenced");
        ready(p,6);p.setNonRealtime(false);for(int n=28;n<92;++n)midi.addEvent(juce::MidiMessage::noteOn(1,n,static_cast<juce::uint8>(85)),0);
        std::vector<double> timings;int peakVoices=0;for(int i=0;i<380;++i){auto start=juce::Time::getMillisecondCounterHiRes();p.processBlock(block,midi);double dt=juce::Time::getMillisecondCounterHiRes()-start;if(i>=20)timings.push_back(dt);peakVoices=std::max(peakVoices,p.voiceCount());}
        std::sort(timings.begin(),timings.end());report->setProperty("live_64_note_peak_sample_voices",peakVoices);report->setProperty("live_48k_128_deadline_ms",128./48);report->setProperty("live_callback_median_ms",timings[timings.size()/2]);report->setProperty("live_callback_p95_ms",timings[timings.size()*95/100]);report->setProperty("live_callback_max_ms",timings.back());
        out.getChildFile("behavior-checks.json").replaceWithText(juce::JSON::toString(results,true));std::cout<<juce::JSON::toString(results,true)<<std::endl<<"BEHAVIOR PASS"<<std::endl;return 0;
    }
    if(mode=="--calibrate") {
        auto* gains=new juce::DynamicObject();juce::var calibration(gains);
        for(int i=0;i<32;++i){ready(p,i);juce::MidiBuffer score;
            if(p.presets[i].category=="Bass")note(score,48000,.1,3.0,40,100);else for(int n:{48,55,60,64})note(score,48000,.1,3.0,n,90);
            auto b=render(p,score,48000,5);auto m=measure(b);require(m.peak>.0001,"Calibration silence");const double factor=std::min(.32/m.peak,.065/std::max(m.rms,1e-6));
            const double current=static_cast<double>(p.presets[i].data.getProperty("output_trim_db",0.0));const double db=juce::jlimit(0.,32.,current+20*std::log10(factor));gains->setProperty(p.presets[i].id,db);
            std::cout<<"CALIBRATE "<<i+1<<" trim_db="<<db<<" baseline_peak="<<m.peak<<std::endl;
        }out.getChildFile("calibration.json").replaceWithText(juce::JSON::toString(calibration,true));return 0;
    }
    if(mode=="--all") {
        auto* report=new juce::DynamicObject();juce::var rootReport(report);juce::Array<juce::var> rows;
        for(int i=0;i<32;++i){ready(p,i);juce::MidiBuffer score;
            int cell=0;for(int key:{36,60,84})for(int vel:{35,80,120}){note(score,48000,.1+cell*.8,.4,key,vel);++cell;}
            score.addEvent(juce::MidiMessage::controllerEvent(1,64,127),static_cast<int>(7.4*48000));note(score,48000,7.5,.3,60,95);score.addEvent(juce::MidiMessage::pitchWheel(1,12000),static_cast<int>(7.8*48000));score.addEvent(juce::MidiMessage::pitchWheel(1,8192),static_cast<int>(8.0*48000));score.addEvent(juce::MidiMessage::controllerEvent(1,64,0),static_cast<int>(8.2*48000));
            auto start=juce::Time::getMillisecondCounterHiRes();auto b=render(p,score,48000,18);auto m=measure(b);m.seconds=(juce::Time::getMillisecondCounterHiRes()-start)/1000;
            require(m.peak>.001&&m.peak<.9,"Preset silent/clipped: "+std::to_string(i));require(p.voiceCount()==0,"Stuck voices: "+std::to_string(i));
            auto* row=new juce::DynamicObject();row->setProperty("preset",p.getProgramName(i));row->setProperty("peak",m.peak);row->setProperty("rms",m.rms);row->setProperty("render_seconds",m.seconds);row->setProperty("voices_after_release",p.voiceCount());rows.add(juce::var(row));
            std::cout<<"PRESET "<<i+1<<" PASS peak="<<m.peak<<" rms="<<m.rms<<" render="<<m.seconds<<std::endl;
            if(i==0||i==6||i==14||i==25)wav(out.getChildFile("check-"+juce::String(i+1)+".wav"),b,48000);
        }
        report->setProperty("presets",rows);juce::Array<juce::var> matrix;
        for(double sr:{44100.,48000.,96000.})for(int block:{64,128,512}){ready(p,6,sr,block);juce::MidiBuffer score;for(int n=28;n<92;++n)note(score,sr,.05,1,n,85);auto start=juce::Time::getMillisecondCounterHiRes();auto b=render(p,score,sr,2,block);double seconds=(juce::Time::getMillisecondCounterHiRes()-start)/1000;auto m=measure(b);require(m.peak>.001&&m.peak<.9,"Stress output");auto* r=new juce::DynamicObject();r->setProperty("rate",sr);r->setProperty("block",block);r->setProperty("render_seconds",seconds);r->setProperty("audio_seconds",2);r->setProperty("peak",m.peak);matrix.add(juce::var(r));std::cout<<"MATRIX "<<sr<<"/"<<block<<" render="<<seconds<<std::endl;}
        report->setProperty("matrix_64_notes_4_layers",matrix);
        ready(p,0);parameter(p,"timbre",.432f);parameter(p,"layer2Tune",3.25f);juce::MemoryBlock saved;p.getStateInformation(saved);parameter(p,"timbre",.1f);p.setStateInformation(saved.getData(),static_cast<int>(saved.getSize()));require(p.waitUntilReady(),"Restored engine load");require(std::abs(value(p,"timbre")-.432f)<.002&&std::abs(value(p,"layer2Tune")-3.25f)<.01,"State restoration");
        p.requestPreset(999,true);require(p.getCurrentProgram()==0&&!p.errorText().isEmpty(),"Invalid preset must fail");const char bad[]="not preset state";p.setStateInformation(bad,sizeof(bad));require(std::abs(value(p,"timbre")-.432f)<.002,"Invalid state modified sound");
        report->setProperty("state_roundtrip","passed");report->setProperty("negative_controls","invalid index and invalid state rejected");report->setProperty("auditory_review","Numerical checks do not establish subjective sound quality. Demos provided for listening.");
        out.getChildFile("processor-checks.json").replaceWithText(juce::JSON::toString(rootReport,true));std::cout<<"ALL PASS"<<std::endl;return 0;
    }
    if(mode=="--demo") {
        const double sr=48000,beat=.6,duration=28;
        juce::AudioBuffer<float> mix(2,static_cast<int>(sr*duration));mix.clear();
        const std::array<std::array<int,5>,4> chords{{{{48,55,59,62,64}},{{45,52,55,59,60}},{{41,48,52,55,57}},{{43,50,55,57,62}}}};
        for(int track=0;track<4;++track){const int patches[]={6,0,25,15};ready(p,patches[track]);parameter(p,"level",track==0?-4:track==1?-1:track==2?-2:-6);juce::MidiBuffer score;
            for(int bar=0;bar<8;++bar){auto chord=chords[bar%4];double t=bar*4*beat+.08;
                if(track==0)for(int key:chord)note(score,sr,t,beat*3.8,key,74+bar%3*4);
                if(track==1)for(int step=0;step<8;++step)note(score,sr,t+step*.5*beat,.7,chord[step%5]+12,55+(step%3)*11);
                if(track==2){note(score,sr,t,beat*1.5,chord[0]-12,86);note(score,sr,t+beat*2.5,beat*.85,chord[0]-12,71);}
                if(track==3)for(int step=0;step<3;++step)note(score,sr,t+(step+.5)*beat,1.3,chord[(step+2)%5]+24,53+step*9);
            }
            auto b=render(p,score,sr,duration);for(int c=0;c<2;++c)mix.addFrom(c,0,b,c,0,mix.getNumSamples());std::cout<<"DEMO TRACK "<<track+1<<" rendered through processor"<<std::endl;
        }
        auto m=measure(mix);if(m.peak>.86)mix.applyGain(static_cast<float>(.86/m.peak));wav(out.getChildFile("SessionBloom - First Light.wav"),mix,sr);
        for(int index:{0,6,14,21})for(int wet=0;wet<2;++wet){ready(p,index);if(!wet){parameter(p,"chorus",0);parameter(p,"space",0);parameter(p,"delay",0);}juce::MidiBuffer score;for(int n:{48,55,59,64})note(score,sr,.1,2,n,90);auto b=render(p,score,sr,10);wav(out.getChildFile(juce::String(index+1).paddedLeft('0',2)+" - "+p.getProgramName(index)+(wet?" - FX.wav":" - Dry.wav")),b,sr);}
        std::cout<<"DEMO PASS peak="<<measure(mix).peak<<std::endl;return 0;
    }
    juce::MidiBuffer score;note(score,48000,.1,1,60,100);auto b=render(p,score,48000,4);auto m=measure(b);require(m.peak>.001&&m.peak<.9,"Probe silent or clipped");wav(out.getChildFile("probe.wav"),b,48000);std::cout<<"PROBE PASS peak="<<m.peak<<" rms="<<m.rms<<std::endl;
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<std::endl;return 1;}}
