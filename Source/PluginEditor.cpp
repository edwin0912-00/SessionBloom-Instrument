#include "PluginEditor.h"

namespace {
const juce::Colour background(0xff111619), panel(0xff1c2429), line(0xff303e44), mint(0xff88e4c7), white(0xffe2eceb), muted(0xff91a5ac);
juce::Font font(float size,bool bold=false){return juce::Font(juce::FontOptions("Helvetica Neue",size,bold?juce::Font::bold:juce::Font::plain));}
}
BloomLook::BloomLook() {
    setColour(juce::Slider::textBoxTextColourId,white);setColour(juce::Slider::textBoxOutlineColourId,juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxBackgroundColourId,juce::Colours::transparentBlack);
    setColour(juce::Slider::thumbColourId,mint);setColour(juce::Slider::trackColourId,mint.withAlpha(.55f));
    setColour(juce::Slider::backgroundColourId,line);setColour(juce::Label::textColourId,muted);
    setColour(juce::ComboBox::backgroundColourId,panel);setColour(juce::ComboBox::textColourId,white);setColour(juce::ComboBox::outlineColourId,line);
    setColour(juce::PopupMenu::backgroundColourId,panel);setColour(juce::PopupMenu::textColourId,white);setColour(juce::PopupMenu::highlightedBackgroundColourId,line);
    setColour(juce::TextEditor::backgroundColourId,panel);setColour(juce::TextEditor::textColourId,white);setColour(juce::TextEditor::outlineColourId,line);
    setColour(juce::TextButton::textColourOffId,muted);setColour(juce::TextButton::textColourOnId,mint);
}
void BloomLook::drawRotarySlider(juce::Graphics& g,int x,int y,int width,int height,float pos,float start,float end,juce::Slider&) {
    auto box=juce::Rectangle<float>(static_cast<float>(x),static_cast<float>(y),static_cast<float>(width),static_cast<float>(height)).reduced(8);
    const float radius=juce::jmin(box.getWidth(),box.getHeight())*.5f,cx=box.getCentreX(),cy=box.getCentreY(),angle=start+pos*(end-start);
    juce::Path ring;ring.addCentredArc(cx,cy,radius,radius,0,start,end,true);
    g.setColour(line);g.strokePath(ring,juce::PathStrokeType(2.5f));
    juce::Path value;value.addCentredArc(cx,cy,radius,radius,0,start,angle,true);
    g.setColour(mint);g.strokePath(value,juce::PathStrokeType(2.5f));
    const float inner=radius-6;
    g.setColour(juce::Colours::black.withAlpha(.35f));g.fillEllipse(cx-inner,cy-inner+3,inner*2,inner*2);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff3a484d),cx,cy-inner,juce::Colour(0xff202b30),cx,cy+inner,false));
    g.fillEllipse(cx-inner,cy-inner,inner*2,inner*2);
    g.setColour(juce::Colour(0xff536065));g.drawEllipse(cx-inner,cy-inner,inner*2,inner*2,1);
    g.setColour(white);const float a=angle-juce::MathConstants<float>::halfPi;
    g.drawLine(cx+std::cos(a)*(inner*.52f),cy+std::sin(a)*(inner*.52f),cx+std::cos(a)*(inner*.84f),cy+std::sin(a)*(inner*.84f),2.2f);
}
juce::Label* BloomLook::createSliderTextBox(juce::Slider& slider){auto* l=juce::LookAndFeel_V4::createSliderTextBox(slider);l->setFont(font(11));l->setColour(juce::Label::outlineColourId,juce::Colours::transparentBlack);l->setColour(juce::Label::backgroundColourId,juce::Colours::transparentBlack);return l;}
void BloomLook::drawButtonBackground(juce::Graphics& g,juce::Button& b,const juce::Colour&,bool over,bool down) {
    auto r=b.getLocalBounds().toFloat().reduced(.5f);
    g.setColour(b.getToggleState()?mint.withAlpha(.13f):over?line:panel);g.fillRoundedRectangle(r,5);
    g.setColour(down?mint:b.getToggleState()?mint.withAlpha(.6f):line);g.drawRoundedRectangle(r,5,1);
}

BloomEditor::BloomEditor(BloomProcessor& p):AudioProcessorEditor(p),processor(p),keyboard(p.keyboard,juce::MidiKeyboardComponent::horizontalKeyboard),tooltips(this,700) {
    setLookAndFeel(&look);setOpaque(true);setTitle("SessionBloom instrument");
    browser.setModel(this);browser.setRowHeight(46);browser.setColour(juce::ListBox::backgroundColourId,background);browser.setOutlineThickness(0);browser.setTitle("Factory presets");addAndMakeVisible(browser);
    search.setTextToShowWhenEmpty("Search sounds...",muted);search.setTitle("Search presets");search.onTextChange=[this]{filter();};addAndMakeVisible(search);
    category.addItem("All sounds",1);juce::StringArray categories;
    for(auto& preset:p.presets)categories.addIfNotAlreadyThere(preset.category);
    for(int i=0;i<categories.size();++i)category.addItem(categories[i],i+2);
    category.setSelectedId(1);category.setTitle("Preset category");category.onChange=[this]{filter();};addAndMakeVisible(category);
    previous.onClick=[this]{if(!processor.presets.empty())processor.setCurrentProgram((processor.getCurrentProgram()+processor.getNumPrograms()-1)%processor.getNumPrograms());};
    next.onClick=[this]{if(!processor.presets.empty())processor.setCurrentProgram((processor.getCurrentProgram()+1)%processor.getNumPrograms());};
    save.onClick=[this]{savePreset();};load.onClick=[this]{loadPreset();};panic.onClick=[this]{processor.reset();processor.keyboard.reset();};
    for(auto* b:{&previous,&next,&save,&load,&panic}){addAndMakeVisible(*b);b->setMouseCursor(juce::MouseCursor::PointingHandCursor);}
    const char* names[]={"TIMBRE","MOTION","ATTACK","RELEASE","CHORUS","SPACE","WIDTH","LEVEL"};
    const char* ids[]={"timbre","motion","attack","release","chorus","space","width","level"};
    for(size_t i=0;i<knobs.size();++i){configureSlider(knobs[i],names[i],true);attachments[i]=std::make_unique<SliderAttachment>(p.parameters,ids[i],knobs[i]);labels[i].setText(names[i],juce::dontSendNotification);labels[i].setFont(font(10,true));labels[i].setJustificationType(juce::Justification::centred);addAndMakeVisible(labels[i]);}
    for(size_t i=0;i<7;++i){knobs[i].textFromValueFunction=[](double v){return juce::String(juce::roundToInt(v*100))+" %";};knobs[i].valueFromTextFunction=[](const juce::String& s){return s.getDoubleValue()/100.;};knobs[i].updateText();}
    knobs[7].setTextValueSuffix(" dB");knobs[7].setNumDecimalPlacesToDisplay(1);knobs[7].updateText();
    for(int i=0;i<4;++i){auto& l=layers[i];const auto prefix="layer"+juce::String(i+1);
        l.name.setFont(font(11,true));l.name.setColour(juce::Label::textColourId,white);addAndMakeVisible(l.name);
        l.power.setClickingTogglesState(true);l.power.setTitle("Layer "+juce::String(i+1)+" enabled");addAndMakeVisible(l.power);
        l.buttonAttachment=std::make_unique<ButtonAttachment>(p.parameters,prefix+"On",l.power);
        configureSlider(l.gain,"Layer level",false);configureSlider(l.pan,"Layer balance",false);configureSlider(l.tune,"Layer tuning",false);
        l.gain.setTextValueSuffix(" dB");l.tune.setTextValueSuffix(" st");
        l.sliderAttachments[0]=std::make_unique<SliderAttachment>(p.parameters,prefix+"Gain",l.gain);
        l.sliderAttachments[1]=std::make_unique<SliderAttachment>(p.parameters,prefix+"Pan",l.pan);
        l.sliderAttachments[2]=std::make_unique<SliderAttachment>(p.parameters,prefix+"Tune",l.tune);
        l.gain.setNumDecimalPlacesToDisplay(1);l.tune.setNumDecimalPlacesToDisplay(1);l.pan.setNumDecimalPlacesToDisplay(2);
        l.gain.updateText();l.pan.updateText();l.tune.updateText();
    }
    configureSlider(delay,"Echo amount",false);delayAttachment=std::make_unique<SliderAttachment>(p.parameters,"delay",delay);
    division.addItemList({"1/4","1/8","1/8 dotted","1/2"},1);division.setTitle("Tempo-synced echo division");addAndMakeVisible(division);
    divisionAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.parameters,"division",division);
    keyboard.setAvailableRange(36,96);keyboard.setLowestVisibleKey(48);keyboard.setKeyWidth(19);
    keyboard.setColour(juce::MidiKeyboardComponent::whiteNoteColourId,juce::Colour(0xffc2cfcd));keyboard.setColour(juce::MidiKeyboardComponent::blackNoteColourId,background);
    keyboard.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId,mint.withAlpha(.65f));keyboard.setColour(juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId,mint.withAlpha(.3f));addAndMakeVisible(keyboard);
    setResizable(true,true);setResizeLimits(960,700,1400,900);setSize(1040,730);filter();refreshPreset();startTimerHz(20);
}
BloomEditor::~BloomEditor(){stopTimer();browser.setModel(nullptr);setLookAndFeel(nullptr);}
void BloomEditor::configureSlider(juce::Slider& s,const juce::String& title,bool rotary){
    s.setSliderStyle(rotary?juce::Slider::RotaryHorizontalVerticalDrag:juce::Slider::LinearHorizontal);
    s.setTextBoxStyle(rotary?juce::Slider::TextBoxBelow:juce::Slider::TextBoxRight,false,70,18);
    s.setTitle(title);s.setTooltip(title+" / drag to adjust, double-click to reset");s.setDoubleClickReturnValue(true,0);s.setNumDecimalPlacesToDisplay(2);addAndMakeVisible(s);
}
void BloomEditor::filter(){rows.clear();const auto text=search.getText().trim();const auto cat=category.getSelectedId()==1?juce::String():category.getText();
    for(size_t i=0;i<processor.presets.size();++i){auto& p=processor.presets[i];if((cat.isEmpty()||p.category==cat)&&(text.isEmpty()||(p.name+" "+p.category+" "+p.description).containsIgnoreCase(text)))rows.push_back(static_cast<int>(i));}
    browser.updateContent();selecting=true;browser.deselectAllRows();for(size_t i=0;i<rows.size();++i)if(rows[i]==processor.getCurrentProgram())browser.selectRow(static_cast<int>(i));selecting=false;repaint();
}
void BloomEditor::paintListBoxItem(int row,juce::Graphics& g,int width,int height,bool selected){if(row<0||row>=getNumRows())return;auto& p=processor.presets[static_cast<size_t>(rows[static_cast<size_t>(row)])];
    if(selected){g.setColour(mint.withAlpha(.1f));g.fillRoundedRectangle(4,2,static_cast<float>(width-8),static_cast<float>(height-4),5);g.setColour(mint);g.fillRoundedRectangle(4,9,2,28,1);}
    g.setColour(selected?mint:white);g.setFont(font(12,selected));g.drawText(p.name,14,6,width-24,19,juce::Justification::centredLeft,true);
    g.setColour(muted);g.setFont(font(10));g.drawText(p.category,14,25,width-24,15,juce::Justification::centredLeft,true);
}
void BloomEditor::selectedRowsChanged(int row){if(!selecting&&row>=0&&row<getNumRows())processor.setCurrentProgram(rows[static_cast<size_t>(row)]);}
void BloomEditor::refreshPreset(){displayed=processor.getCurrentProgram();selecting=true;for(size_t i=0;i<rows.size();++i)if(rows[i]==displayed)browser.selectRow(static_cast<int>(i));selecting=false;
    if(processor.validIndex(displayed)){auto* a=processor.presets[static_cast<size_t>(displayed)].data["layers"].getArray();for(int i=0;i<4;++i){const bool filled=a&&i<a->size();layers[i].name.setText(juce::String(i+1)+"  "+(filled?(*a)[i]["source"].toString().toUpperCase():"EMPTY"),juce::dontSendNotification);for(auto* component:std::array<juce::Component*,4>{&layers[i].power,&layers[i].gain,&layers[i].pan,&layers[i].tune})component->setEnabled(filled);}}
    repaint();
}
void BloomEditor::timerCallback(){if(displayed!=processor.getCurrentProgram())refreshPreset();for(auto& layer:layers)layer.power.setButtonText(layer.power.getToggleState()?"ON":"OFF");repaint(display.expanded(2));repaint(0,getHeight()-25,getWidth(),25);}
void BloomEditor::resized(){
    const int margin=24,left=222,x=margin+left+24,w=getWidth()-x-margin;
    search.setBounds(margin,92,left,32);category.setBounds(margin,133,left,28);browser.setBounds(margin,174,left,getHeight()-220);
    display={x,88,w,128};previous.setBounds(x+w-88,103,32,26);next.setBounds(x+w-48,103,32,26);
    save.setBounds(getWidth()-192,25,64,28);load.setBounds(getWidth()-120,25,64,28);
    controlArea={x,238,w,120};const int slot=w/8;
    for(int i=0;i<8;++i){labels[i].setBounds(x+i*slot,238,slot,18);knobs[i].setBounds(x+i*slot,258,slot,98);}
    delay.setBounds(x+58,373,200,25);division.setBounds(x+275,373,115,26);panic.setBounds(x+w-74,373,74,26);
    layerArea={x,423,w,getHeight()-423-110};const int lw=w/4;
    for(int i=0;i<4;++i){int lx=x+i*lw;auto& l=layers[i];l.name.setBounds(lx+12,437,lw-57,22);l.power.setBounds(lx+lw-42,436,32,23);l.gain.setBounds(lx+10,472,lw-20,25);l.pan.setBounds(lx+10,512,lw-20,25);l.tune.setBounds(lx+10,552,lw-20,25);}
    keyboard.setBounds(x,getHeight()-88,w,55);
}
void BloomEditor::paint(juce::Graphics& g){
    g.fillAll(background);g.setColour(panel);g.fillRect(0,0,getWidth(),72);g.setColour(line);g.drawHorizontalLine(72,0,static_cast<float>(getWidth()));
    const float cx=41,cy=35;g.setColour(mint);
    for(int i=0;i<6;++i){float a=static_cast<float>(i)*juce::MathConstants<float>::twoPi/6;g.drawLine(cx+std::cos(a)*5,cy+std::sin(a)*5,cx+std::cos(a)*15,cy+std::sin(a)*15,2);}
    g.setColour(white);g.setFont(font(25,true));g.drawText("SessionBloom",68,15,250,36,juce::Justification::centredLeft);
    g.setColour(muted);g.setFont(font(10));g.drawText("FOUR-LAYER SOUND INSTRUMENT",321,29,250,15,juce::Justification::centredLeft);
    g.setFont(font(10,true));g.drawText("FACTORY COLLECTION  /  32",25,76,220,14,juce::Justification::centredLeft);
    g.setColour(line);g.drawVerticalLine(258,90,static_cast<float>(getHeight()-28));
    auto screen=display.toFloat();g.setGradientFill(juce::ColourGradient(juce::Colour(0xff172e2c),screen.getX(),screen.getY(),juce::Colour(0xff112220),screen.getRight(),screen.getBottom(),false));g.fillRoundedRectangle(screen,9);g.setColour(mint.withAlpha(.2f));g.drawRoundedRectangle(screen,9,1);
    if(processor.validIndex(displayed)){const auto& p=processor.presets[static_cast<size_t>(displayed)];
        g.setColour(mint);g.setFont(font(10,true));g.drawText(juce::String(displayed+1).paddedLeft('0',2)+"  /  "+p.category.toUpperCase(),display.getX()+20,display.getY()+13,display.getWidth()-130,18,juce::Justification::centredLeft);
        g.setColour(white);g.setFont(font(29,true));g.drawFittedText(p.name,display.getX()+20,display.getY()+38,display.getWidth()-45,40,juce::Justification::centredLeft,1);
        g.setColour(muted);g.setFont(font(10));g.drawText(p.description,display.getX()+20,display.getY()+85,display.getWidth()-40,18,juce::Justification::centredLeft,true);
    }
    const auto error=processor.errorText();g.setColour(error.isNotEmpty()?juce::Colour(0xffe4aa88):mint);g.setFont(font(10));
    g.drawText(error.isNotEmpty()?error:processor.isLoading()?"LOADING SOUND...":juce::String(processor.voiceCount())+" VOICES  /  NATIVE ARM64",display.getX()+20,display.getBottom()-22,display.getWidth()-40,15,juce::Justification::centredLeft,true);
    g.setColour(muted);g.setFont(font(10,true));g.drawText("ECHO",controlArea.getX(),374,50,25,juce::Justification::centredLeft);
    const int lw=layerArea.getWidth()/4;
    for(int i=0;i<4;++i){auto r=juce::Rectangle<float>(static_cast<float>(layerArea.getX()+i*lw+3),static_cast<float>(layerArea.getY()),static_cast<float>(lw-6),static_cast<float>(layerArea.getHeight()));g.setColour(panel);g.fillRoundedRectangle(r,7);g.setColour(line);g.drawRoundedRectangle(r,7,1);
        g.setColour(muted);g.setFont(font(8,true));const int lx=layerArea.getX()+i*lw+13;g.drawText("LEVEL",lx,460,lw-20,13,juce::Justification::centredLeft);g.drawText("BALANCE",lx,500,lw-20,13,juce::Justification::centredLeft);g.drawText("TUNE",lx,540,lw-20,13,juce::Justification::centredLeft);
    }
    g.setColour(muted);g.setFont(font(9));g.drawText("ORIGINAL SOUND DESIGN  /  OFFLINE  /  v1.0.0",25,getHeight()-23,360,15,juce::Justification::centredLeft);
    const int mx=getWidth()-170,my=getHeight()-19;g.setColour(line);g.fillRoundedRectangle(static_cast<float>(mx),static_cast<float>(my),130,5,2);g.setColour(mint);g.fillRoundedRectangle(static_cast<float>(mx),static_cast<float>(my),130*juce::jlimit(0.0f,1.0f,processor.meterLevel()),5,2);
}
void BloomEditor::savePreset(){
    auto directory=juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Library/Application Support/SessionBloom/User Presets");directory.createDirectory();
    chooser=std::make_unique<juce::FileChooser>("Save SessionBloom sound",directory.getNonexistentChildFile("My Sound",".bloom"),"*.bloom");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode|juce::FileBrowserComponent::canSelectFiles,[safe=juce::Component::SafePointer<BloomEditor>(this)](const juce::FileChooser& c){if(!safe)return;auto f=c.getResult();if(f==juce::File())return;f=f.withFileExtension("bloom");if(f.exists())f=f.getNonexistentSibling();juce::MemoryBlock data;safe->processor.getStateInformation(data);f.replaceWithData(data.getData(),data.getSize());});
}
void BloomEditor::loadPreset(){chooser=std::make_unique<juce::FileChooser>("Load SessionBloom sound",juce::File(),"*.bloom");chooser->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles,[safe=juce::Component::SafePointer<BloomEditor>(this)](const juce::FileChooser& c){if(!safe)return;auto f=c.getResult();if(!f.existsAsFile()||f.getSize()>1024*1024)return;juce::MemoryBlock data;if(f.loadFileAsData(data))safe->processor.setStateInformation(data.getData(),static_cast<int>(data.getSize()));});}
