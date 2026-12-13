#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <memory>
#include <regex>
#include <set>

juce::AudioProcessorValueTreeState::ParameterLayout BloomProcessor::makeParameters() {
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    auto add=[&](const juce::String& id,const juce::String& name,float low,float high,float value,float step=.001f){
        layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id,1},name,juce::NormalisableRange<float>(low,high,step),value));
    };
    add("timbre","Timbre",0,1,.8f); add("motion","Motion",0,1,.2f);
    add("attack","Attack",0,1,0); add("release","Release",0,1,.12f);
    add("chorus","Chorus",0,1,.25f); add("space","Space",0,1,.4f);
    add("width","Width",0,1,.8f); add("level","Level",-36,6,-3,.01f);
    add("delay","Delay",0,1,.15f);
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"division",1},"Delay division",juce::StringArray{"1/4","1/8","1/8 dotted","1/2"},2));
    for(int i=1;i<=4;++i) {
        auto prefix="layer"+juce::String(i);
        add(prefix+"Gain","Layer "+juce::String(i)+" level",-60,6,0,.01f);
        add(prefix+"Pan","Layer "+juce::String(i)+" pan",-1,1,0);
        add(prefix+"Tune","Layer "+juce::String(i)+" tune",-12,12,0,.01f);
        layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{prefix+"On",1},"Layer "+juce::String(i)+" on",true));
    }
    return layout;
}

BloomProcessor::BloomProcessor():AudioProcessor(BusesProperties().withOutput("Stereo",juce::AudioChannelSet::stereo(),true)),
    Thread("SessionBloom content loader"),parameters(*this,nullptr,"SessionBloom",makeParameters()) {
    const auto overridePath=juce::SystemStats::getEnvironmentVariable("SESSIONBLOOM_CONTENT",{});
    contentRoot=overridePath.isNotEmpty()?juce::File(overridePath):juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Library/Application Support/SessionBloom/Content");
    if(overridePath.isEmpty() && !contentRoot.getChildFile("presets.json").existsAsFile()){
        auto portable=juce::File::getSpecialLocation(juce::File::currentApplicationFile).getSiblingFile("Content");
        contentRoot=portable.getChildFile("presets.json").existsAsFile()?portable:juce::File::getCurrentWorkingDirectory().getChildFile("Content");
    }
    auto data=juce::JSON::parse(contentRoot.getChildFile("presets.json"));
    if(auto* array=data.getArray())for(auto& row:*array) {
        auto id=row["id"].toString(); auto file=row["sfz"].toString();
        if(id.isNotEmpty() && file.startsWith("Programs/") && !file.contains(".."))
            presets.push_back({id,row["name"].toString(),row["category"].toString(),row["description"].toString(),file,row});
    }
    const char* ids[]={"timbre","motion","attack","release","chorus","space","width","level","delay","division"};
    for(size_t i=0;i<macro.size();++i)macro[i]=parameters.getRawParameterValue(ids[i]);
    for(int i=0;i<4;++i) {
        auto p="layer"+juce::String(i+1);
        gainValue[i]=parameters.getRawParameterValue(p+"Gain"); panValue[i]=parameters.getRawParameterValue(p+"Pan");
        tuneValue[i]=parameters.getRawParameterValue(p+"Tune"); onValue[i]=parameters.getRawParameterValue(p+"On");
    }
    if(presets.empty())setError("Factory content missing. Run Install SessionBloom.command from the delivery folder.");
    else applyDefaults(0);
}

BloomProcessor::~BloomProcessor(){signalThreadShouldExit();notify();stopThread(-1);cancelPendingUpdate();clearEngines();}
void BloomProcessor::setError(const juce::String& value){const juce::ScopedLock l(errorLock);error=value;}
void BloomProcessor::applyDefaults(int index) {
    if(auto* p=presets[static_cast<size_t>(index)].data["parameters"].getDynamicObject())
        for(auto& entry:p->getProperties())if(auto* param=parameters.getParameter(entry.name.toString()))
            param->setValueNotifyingHost(param->convertTo0to1(static_cast<float>(entry.value)));
}
void BloomProcessor::requestPreset(int index,bool defaults) {
    if(!validIndex(index)){setError("Unknown preset; current instrument retained.");return;}
    setError({});
    requestedIndex.store(index);
    wantsDefaults.store(defaults);
    requestedSerial.fetch_add(1); notify();
}
void BloomProcessor::collectRetired() {
    auto read=retireRead.load(std::memory_order_relaxed);
    const auto write=retireWrite.load(std::memory_order_acquire);
    while(read!=write){delete retired[read%retirementSize]; ++read;}
    retireRead.store(read,std::memory_order_release);
}
bool BloomProcessor::retire(Engine* engine) {
    if(!engine)return true;
    const auto write=retireWrite.load(std::memory_order_relaxed);
    if(write-retireRead.load(std::memory_order_acquire)>=retirementSize)return false;
    retired[write%retirementSize]=engine;retireWrite.store(write+1,std::memory_order_release);return true;
}
void BloomProcessor::clearEngines(){delete prepared.exchange(nullptr);delete pending.exchange(nullptr);delete active;delete fading;active=fading=nullptr;collectRetired();fadeRemaining=0;}
void BloomProcessor::loadFailed(uint64_t serial,const juce::String& message){
    if(serial!=requestedSerial.load())return;
    setError(message);failedSerial.store(serial);
    if(validIndex(activeIndex.load()))requestedIndex.store(activeIndex.load());
}
void BloomProcessor::handleAsyncUpdate(){
    std::unique_ptr<Engine> engine(prepared.exchange(nullptr,std::memory_order_acq_rel));
    if(!engine||engine->serial!=requestedSerial.load())return;
    if(engine->defaults)applyDefaults(engine->index);
    delete pending.exchange(engine.release(),std::memory_order_acq_rel);
}

void BloomProcessor::run() {
    uint64_t handled=0;
    while(!threadShouldExit()) {
        collectRetired();
        const auto serial=requestedSerial.load(); const int index=requestedIndex.load();
        if(serial!=handled && validIndex(index)) {
            handled=serial;
            const auto file=contentRoot.getChildFile(presets[static_cast<size_t>(index)].sfz);
            const auto text=file.loadFileAsString().toStdString();
            bool valid=file.existsAsFile() && !text.empty();
            // Validate each actual sample path before replacing the playable engine.
            static const std::regex samples(R"(sample=([^\r\n]*?)(?=\s+\w+=|\r|\n|$))");
            size_t sampleCount=0;std::set<std::string> sampleFiles;
            for(auto it=std::sregex_iterator(text.begin(),text.end(),samples);it!=std::sregex_iterator();++it) {
                auto sample=juce::String((*it)[1].str()).trim(); ++sampleCount;
                if(!sample.startsWith("*")){auto asset=file.getSiblingFile(sample);if(!asset.existsAsFile()||asset.getSize()==0){valid=false;break;}sampleFiles.insert(asset.getFullPathName().toStdString());}
            }
            if(!valid || sampleCount==0) {loadFailed(serial,"Preset content is missing or damaged: "+file.getFileName());continue;}
            auto engine=std::make_unique<Engine>(); engine->index=index;engine->serial=serial;engine->defaults=wantsDefaults.load();
            engine->trim=juce::Decibels::decibelsToGain(static_cast<float>(presets[static_cast<size_t>(index)].data.getProperty("output_trim_db",0.0)));
            sfizz_set_sample_rate(engine->synth,static_cast<float>(sampleRateHz));
            sfizz_set_samples_per_block(engine->synth,chunkSize);
            sfizz_set_num_voices(engine->synth,256);
            sfizz_set_preload_size(engine->synth,65536);
            if(!sfizz_load_file(engine->synth,file.getFullPathName().toRawUTF8()) || sfizz_get_num_regions(engine->synth)==0 || sfizz_get_num_preloaded_samples(engine->synth)<sampleFiles.size()) {
                loadFailed(serial,"Unable to load "+file.getFileName());continue;
            }
            if(threadShouldExit())break;
            if(serial!=requestedSerial.load())continue;
            setError({});
            delete prepared.exchange(engine.release(),std::memory_order_acq_rel);triggerAsyncUpdate();
        }
        wait(8);
    }
    collectRetired();
}

void BloomProcessor::prepareToPlay(double rate,int) {
    signalThreadShouldExit();notify();stopThread(-1);clearEngines();
    sampleRateHz=rate;fadeLength=juce::jmax(32,static_cast<int>(rate*.04));
    parts.setSize(8,chunkSize);oldParts.setSize(8,chunkSize);scratch.setSize(2,chunkSize);
    effects.prepare(rate,chunkSize);
    for(int i=0;i<4;++i){layerGain[i].reset(rate,.025);layerPan[i].reset(rate,.025);layerGain[i].setCurrentAndTargetValue(juce::Decibels::decibelsToGain(gainValue[i]->load())*onValue[i]->load());layerPan[i].setCurrentAndTargetValue(panValue[i]->load());}
    noteVelocity.fill(0);noteHeld.fill(false);pedal=pitch=wheel=0;
    activeIndex.store(-1);activeSerial.store(0);requestedSerial.fetch_add(1);needsReset.store(false);
    startThread();
}
void BloomProcessor::releaseResources(){signalThreadShouldExit();notify();stopThread(-1);clearEngines();}
void BloomProcessor::reset(){needsReset.store(true);}

void BloomProcessor::adoptPending() {
    if(fading && fadeRemaining<=0 && retire(fading))fading=nullptr;
    if(fading)return;
    if(auto* next=pending.exchange(nullptr,std::memory_order_acq_rel)) {
        if(next->serial!=requestedSerial.load()){if(!retire(next)){fading=next;fadeRemaining=0;}return;}
        fading=active;active=next;fadeRemaining=fading?fadeLength:0;
        activeIndex.store(active->index);activeSerial.store(active->serial);
        sfizz_send_cc(active->synth,0,64,pedal);sfizz_send_cc(active->synth,0,1,wheel);sfizz_send_pitch_wheel(active->synth,0,pitch);
        for(int note=0;note<128;++note)if(noteVelocity[note]>0){sfizz_send_note_on(active->synth,0,note,noteVelocity[note]);if(!noteHeld[note])sfizz_send_note_off(active->synth,0,note,0);}
    }
}
void BloomProcessor::sendEvent(Engine* e,const juce::MidiMessage& m,int offset) {
    if(!e)return;
    if(m.isNoteOn())sfizz_send_note_on(e->synth,offset,m.getNoteNumber(),m.getVelocity());
    else if(m.isNoteOff())sfizz_send_note_off(e->synth,offset,m.getNoteNumber(),m.getVelocity());
    else if(m.isPitchWheel())sfizz_send_pitch_wheel(e->synth,offset,m.getPitchWheelValue()-8192);
    else if(m.isController()) {
        // Reserved macro/tuning controllers belong to automation, not incoming MIDI.
        int cc=m.getControllerNumber();if(cc==1||cc==7||cc==11||cc==64||cc==120||cc==121||cc==123)sfizz_send_cc(e->synth,offset,cc,m.getControllerValue());
    } else if(m.isChannelPressure())sfizz_send_channel_aftertouch(e->synth,offset,m.getChannelPressureValue());
    else if(m.isAftertouch())sfizz_send_poly_aftertouch(e->synth,offset,m.getNoteNumber(),m.getAfterTouchValue());
}
void BloomProcessor::updateControls(Engine* e) {
    if(!e)return;
    if(e->freewheel!=isNonRealtime()){e->freewheel=isNonRealtime();if(e->freewheel)sfizz_enable_freewheeling(e->synth);else sfizz_disable_freewheeling(e->synth);}
    sfizz_set_sample_quality(e->synth,SFIZZ_PROCESS_LIVE,4);
    sfizz_set_sample_quality(e->synth,SFIZZ_PROCESS_FREEWHEELING,8);
    for(int i=0;i<4;++i)sfizz_send_hdcc(e->synth,0,20+i,(tuneValue[i]->load()+12.0f)/24.0f);
    sfizz_send_hdcc(e->synth,0,74,macro[0]->load());sfizz_send_hdcc(e->synth,0,71,macro[1]->load());
    sfizz_send_hdcc(e->synth,0,73,macro[2]->load());sfizz_send_hdcc(e->synth,0,72,macro[3]->load());
}
void BloomProcessor::renderEngine(Engine* e,juce::AudioBuffer<float>& b,int count){b.clear();if(e){std::array<float*,8> channels;for(int c=0;c<8;++c)channels[c]=b.getWritePointer(c);sfizz_render_block(e->synth,channels.data(),8,count);b.applyGain(0,count,e->trim);}}

void BloomProcessor::processBlock(juce::AudioBuffer<float>& audio,juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    const int total=audio.getNumSamples();
    keyboard.processNextMidiBuffer(midi,0,total,true);
    audio.clear();if(audio.getNumChannels()<2)return;
    if(needsReset.exchange(false)){for(auto* e:{active,fading})if(e){sfizz_all_sound_off(e->synth);sfizz_send_cc(e->synth,0,64,0);sfizz_send_cc(e->synth,0,1,0);sfizz_send_pitch_wheel(e->synth,0,0);}effects.reset();noteVelocity.fill(0);noteHeld.fill(false);pedal=pitch=wheel=0;}
    double bpm=120;
    if(auto* playhead=getPlayHead())if(auto position=playhead->getPosition())if(auto tempo=position->getBpm())bpm=*tempo;
    auto event=midi.cbegin();const auto end=midi.cend();
    float peak=0;
    for(int start=0;start<total;start+=chunkSize) {
        const int count=juce::jmin(chunkSize,total-start);
        adoptPending();updateControls(active);updateControls(fading);
        for(int i=0;i<4;++i){layerGain[i].setTargetValue(onValue[i]->load()>.5f?juce::Decibels::decibelsToGain(gainValue[i]->load(),-59.9f):0);layerPan[i].setTargetValue(panValue[i]->load());}
        while(event!=end && (*event).samplePosition<start+count) {
            auto metadata=*event;auto m=metadata.getMessage();int offset=juce::jlimit(0,count-1,metadata.samplePosition-start);
            if(m.isNoteOn()){noteVelocity[m.getNoteNumber()]=m.getVelocity();noteHeld[m.getNoteNumber()]=true;}
            else if(m.isNoteOff()){noteHeld[m.getNoteNumber()]=false;if(pedal<64)noteVelocity[m.getNoteNumber()]=0;}
            else if(m.isPitchWheel())pitch=m.getPitchWheelValue()-8192;
            else if(m.isController()) {
                int cc=m.getControllerNumber(),v=m.getControllerValue();
                if(cc==64){pedal=v;if(v<64)for(int n=0;n<128;++n)if(!noteHeld[n])noteVelocity[n]=0;}
                if(cc==1)wheel=v;
                if(cc==120||cc==123){noteVelocity.fill(0);noteHeld.fill(false);}
                if(cc==121){pedal=0;wheel=0;for(int n=0;n<128;++n)if(!noteHeld[n])noteVelocity[n]=0;}
            }
            sendEvent(active,m,offset);if(fadeRemaining>0)sendEvent(fading,m,offset);++event;
        }
        renderEngine(active,parts,count);if(fading&&fadeRemaining>0)renderEngine(fading,oldParts,count);
        scratch.clear();
        for(int n=0;n<count;++n) {
            const float blend=(fading&&fadeRemaining>0)?1.0f-static_cast<float>(fadeRemaining)/fadeLength:1.0f;
            for(int l=0;l<4;++l) {
                const float gain=layerGain[l].getNextValue(),pan=layerPan[l].getNextValue();
                for(int c=0;c<2;++c){const int ch=l*2+c;float x=parts.getSample(ch,n)*blend;if(blend<1)x+=oldParts.getSample(ch,n)*(1-blend);const float balance=c==0?juce::jmin(1.0f,1-pan):juce::jmin(1.0f,1+pan);scratch.addSample(c,n,x*gain*balance);}
            }
            if(fadeRemaining>0)--fadeRemaining;
        }
        effects.process(scratch,count,macro[4]->load(),macro[5]->load(),macro[8]->load(),macro[6]->load(),macro[7]->load(),macro[1]->load(),bpm,static_cast<int>(macro[9]->load()));
        for(int c=0;c<2;++c){audio.copyFrom(c,start,scratch,c,0,count);peak=juce::jmax(peak,scratch.getMagnitude(c,0,count));}
    }
    meter.store(juce::jmax(peak,meter.load()*.88f));voices.store(active?sfizz_get_num_active_voices(active->synth):0);
    midi.clear();
}

void BloomProcessor::getStateInformation(juce::MemoryBlock& dest) {
    auto state=parameters.copyState(); const int i=requestedIndex.load();
    if(validIndex(i))state.setProperty("presetID",presets[static_cast<size_t>(i)].id,nullptr);
    state.setProperty("version",1,nullptr);
    if(auto xml=state.createXml())copyXmlToBinary(*xml,dest);
}
void BloomProcessor::setStateInformation(const void* data,int size) {
    if(size<=0||size>1024*1024){setError("Invalid preset state; current sound retained.");return;}
    auto xml=getXmlFromBinary(data,size);
    if(!xml||!xml->hasTagName(parameters.state.getType())){setError("Invalid preset state; current sound retained.");return;}
    auto state=juce::ValueTree::fromXml(*xml);auto id=state["presetID"].toString();int index=-1;
    for(size_t i=0;i<presets.size();++i)if(presets[i].id==id){index=static_cast<int>(i);break;}
    if(index<0){setError("Preset ID is not in this factory library; current sound retained.");return;}
    for(auto* item:getParameters())if(auto* param=dynamic_cast<juce::RangedAudioParameter*>(item)){
        auto child=state.getChildWithProperty("id",param->paramID);const float v=static_cast<float>(child["value"]);const auto range=param->getNormalisableRange();
        if(!child.isValid()||!std::isfinite(v)||v<range.start||v>range.end){setError("Invalid or missing parameter rejected.");return;}
    }
    parameters.replaceState(state);requestPreset(index,false);
}
bool BloomProcessor::waitUntilReady(int ms) {
    const auto deadline=juce::Time::getMillisecondCounter()+static_cast<juce::uint32>(ms);
    while(juce::Time::getMillisecondCounter()<deadline){handleUpdateNowIfNeeded();adoptPending();if(errorText().isNotEmpty())return false;if(!isLoading())return true;juce::Thread::sleep(5);}
    return false;
}
juce::AudioProcessorEditor* BloomProcessor::createEditor(){return new BloomEditor(*this);}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new BloomProcessor();}
