#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "Dsp.h"
#include "ContextCapture.h"
#include <algorithm>
#include <cstdint>
#include <atomic>
#include <cmath>
#include <memory>
#include <stdexcept>

namespace {
using namespace juce;
const Colour bg(0xff171b21), panel(0xff232a34), ink(0xffe6edf6), muted(0xff9caab9), accent(0xff58c1b6);
const StringArray keys {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B / H"};
class Processor final : public AudioProcessor {
public:
 Processor():AudioProcessor(BusesProperties().withInput("Input",AudioChannelSet::stereo(),true).withInput("Music Reference",AudioChannelSet::stereo(),false).withOutput("Output",AudioChannelSet::stereo(),true)){}
 const String getName() const override {return "LZ Transition Designer";}
 bool acceptsMidi() const override{return false;} bool producesMidi() const override{return false;} bool isMidiEffect() const override{return false;}
 double getTailLengthSeconds() const override{return 0;}
 int getNumPrograms() override{return 1;} int getCurrentProgram() override{return 0;} void setCurrentProgram(int) override{} const String getProgramName(int) override{return {};} void changeProgramName(int,const String&) override{}
 bool hasEditor() const override{return true;} AudioProcessorEditor* createEditor() override;
 bool isBusesLayoutSupported(const BusesLayout& b) const override {auto o=b.getMainOutputChannelSet();auto i=b.getMainInputChannelSet();auto sc=b.getChannelSet(true,1);return (o==AudioChannelSet::mono()||o==AudioChannelSet::stereo())&&i==o&&(sc.isDisabled()||sc==AudioChannelSet::mono()||sc==AudioChannelSet::stereo());}
 void prepareToPlay(double rate,int) override {auto oldRate=sr.exchange(rate);const SpinLock::ScopedLockType guard(audioLock);playing=false;capturing=false;captureReady=false;learning=false;contextReady=false;hostValid=false;if(std::abs(oldRate-rate)>.01)timelineArmed=false;}
 void releaseResources() override {const SpinLock::ScopedLockType guard(audioLock);playing=false;capturing=false;learning=false;hostValid=false;}
 void processBlock(AudioBuffer<float>& b,MidiBuffer&) override {
   ScopedNoDenormals noDenormals;
   bool timed=false,transportPlaying=false;std::int64_t blockTime=0;
   if(auto* ph=getPlayHead())if(auto p=ph->getPosition()){
    transportPlaying=p->getIsPlaying()||isNonRealtime();
    if(auto t=p->getTimeInSamples()){blockTime=*t;timed=true;}
    else if(auto t=p->getTimeInSeconds()){blockTime=std::int64_t(std::llround(*t*sr.load()));timed=true;}
   }
   if(timed)hostSample.store(blockTime);hostValid.store(timed);
   const SpinLock::ScopedTryLockType guard(audioLock);if(!guard.isLocked())return;
   auto main=getBusBuffer(b,true,0);auto out=getBusBuffer(b,false,0);
   bool hasSide=getChannelCountOfBus(true,1)>0;sidechainAvailable.store(hasSide);
   if(capturing&&main.getNumChannels()>0){
    size_t n=std::min(size_t(main.getNumSamples()),capture.size()-captured);
    auto* l=main.getReadPointer(0);auto* r=main.getReadPointer(main.getNumChannels()>1?1:0);
    for(size_t i=0;i<n;++i){capture.l[captured+i]=l[i];capture.r[captured+i]=r[i];}
    captured+=n;captureCount.store(captured);if(captured==capture.size()){capturing=false;captureReady=true;}
   }
   if(learning&&timed&&transportPlaying&&(!useReferenceBus||hasSide)){
    auto ingest=[&](const AudioBuffer<float>& input){
      if(input.getNumChannels()>0)context.ingest(blockTime,input.getReadPointer(0),input.getReadPointer(input.getNumChannels()>1?1:0),size_t(input.getNumSamples()));
    };
    if(useReferenceBus){auto side=getBusBuffer(b,true,1);ingest(side);}else ingest(main);
    contextProgress.store(context.progress());if(context.complete()){learning=false;contextReady=true;}
   }
   // The reference bus is never copied to the output. The FX overlays main audio.
   if(playing){
    for(int i=0;i<out.getNumSamples()&&pos<preview.size();++i,++pos)
      for(int c=0;c<out.getNumChannels();++c)out.addSample(c,i,c==0?preview.l[pos]:preview.r[pos]);
    if(pos>=preview.size())playing=false;
   }else if(timelineArmed&&timed&&transportPlaying){
    for(int i=0;i<out.getNumSamples();++i){auto j=blockTime+std::int64_t(i)-timelineStart;
     if(j<0||std::uint64_t(j)>=timelineAudio.size())continue;
     for(int c=0;c<out.getNumChannels();++c)out.addSample(c,i,c==0?timelineAudio.l[size_t(j)]:timelineAudio.r[size_t(j)]);
    }
   }
 }
 void beginContext(double hitSeconds,bool side){
  lz::ContextCapture fresh;auto rate=sr.load();fresh.arm(rate,std::int64_t(std::llround(hitSeconds*rate)),4.);
  {const SpinLock::ScopedLockType guard(audioLock);std::swap(fresh,context);learning=true;contextReady=false;contextProgress=0;useReferenceBus=side;playing=false;timelineArmed=false;}
 }
 std::pair<lz::Audio,lz::Audio> finishContext(){
  lz::ContextCapture old;
  {const SpinLock::ScopedLockType guard(audioLock);learning=false;contextReady=false;std::swap(old,context);}
  return old.split();
 }
 void armTimeline(const lz::Audio& a,double hit,double anchor){
  auto next=lz::resample(a,sr.load());lz::Audio old;
  {const SpinLock::ScopedLockType guard(audioLock);old=std::move(timelineAudio);timelineAudio=std::move(next);timelineStart=std::int64_t(std::llround((hit-anchor)*sr.load()));playing=false;timelineArmed=!timelineAudio.empty();}
 }
 void disarmTimeline(){const SpinLock::ScopedLockType guard(audioLock);timelineArmed=false;}
 std::atomic<bool> hostValid{false},sidechainAvailable{false},contextReady{false},timelineArmed{false};
 std::atomic<std::int64_t> hostSample{0};std::atomic<double> contextProgress{0};
 void play(const lz::Audio& a){auto next=lz::resample(a,sr.load());lz::Audio old;{const SpinLock::ScopedLockType guard(audioLock);if(capturing||captureReady||learning)return;timelineArmed=false;old=std::move(preview);preview=std::move(next);pos=0;playing=!preview.empty();}}
 void stop(){const SpinLock::ScopedLockType guard(audioLock);playing=false;}
 void beginCapture(){lz::Audio a;a.rate=sr.load();size_t n=size_t(a.rate*60);a.l.resize(n);a.r.resize(n);lz::Audio old;{const SpinLock::ScopedLockType guard(audioLock);old=std::move(capture);capture=std::move(a);captured=0;captureCount.store(0);playing=false;captureReady=false;capturing=true;}}
 lz::Audio finishCapture(){lz::Audio a;size_t n=0;{const SpinLock::ScopedLockType guard(audioLock);capturing=false;captureReady=false;n=captured;a=std::move(capture);captured=0;captureCount.store(0);}a.l.resize(n);a.r.resize(n);return a;}
 std::atomic<double> sr{48000};std::atomic<size_t> captureCount{0};std::atomic<bool> captureReady{false};
 lz::Audio source,pad;String sourceName,padName; // editor/message thread only
 lz::Settings getSettings(){const ScopedLock guard(stateLock);return settings;}
 void putSettings(lz::Settings s){const ScopedLock guard(stateLock);settings=s;}
 void getStateInformation(MemoryBlock& dest) override {auto s=getSettings();XmlElement e("LZTransitionDesigner");e.setAttribute("mode",int(s.mode));e.setAttribute("root",s.root);e.setAttribute("chord",s.chord);e.setAttribute("octave",s.octave);e.setAttribute("duration",s.duration);e.setAttribute("padSeconds",s.padSeconds);e.setAttribute("blend",s.blend);e.setAttribute("tone",s.tone);e.setAttribute("air",s.air);e.setAttribute("gain",s.gain);e.setAttribute("seed",int(s.seed));e.setAttribute("startRoot",s.startRoot);e.setAttribute("transitionType",int(s.transitionType));copyXmlToBinary(e,dest);}
 void setStateInformation(const void* data,int size) override {auto e=getXmlFromBinary(data,size);if(!e||!e->hasTagName("LZTransitionDesigner"))return;lz::Settings s;s.mode=lz::Mode(jlimit(0,10,e->getIntAttribute("mode",4)));s.root=jlimit(0,11,e->getIntAttribute("root",7));s.chord=jlimit(0,2,e->getIntAttribute("chord",1));s.octave=jlimit(2,5,e->getIntAttribute("octave",3));s.duration=jlimit(.5,30.,e->getDoubleAttribute("duration",5));s.padSeconds=jlimit(1.,60.,e->getDoubleAttribute("padSeconds",8));s.blend=jlimit(0.,5.,e->getDoubleAttribute("blend",1.1));s.tone=jlimit(0.,1.,e->getDoubleAttribute("tone",.65));s.air=jlimit(0.,1.,e->getDoubleAttribute("air",.45));s.gain=jlimit(0.,1.,e->getDoubleAttribute("gain",.8));s.seed=unsigned(e->getIntAttribute("seed",42));s.startRoot=jlimit(-1,11,e->getIntAttribute("startRoot",-1));s.transitionType=lz::Mode(jlimit(1,10,e->getIntAttribute("transitionType",1)));putSettings(s);disarmTimeline();}
private:
 SpinLock audioLock;CriticalSection stateLock;lz::Settings settings;lz::Audio preview,capture;size_t pos=0,captured=0;bool playing=false,capturing=false,learning=false,useReferenceBus=false;
 lz::ContextCapture context;lz::Audio timelineAudio;std::int64_t timelineStart=0;
};
class Editor final : public AudioProcessorEditor, private Timer {
public:
 explicit Editor(Processor& p):AudioProcessorEditor(p),proc(p){
   setOpaque(true);setSize(900,824);formats.registerBasicFormats();
   setupButton(load,"Load FX",[this]{choose(false);});setupButton(loadPad,"Load pad",[this]{choose(true);});setupButton(clearFx,"Clear FX",[this]{proc.source={};proc.sourceName.clear();refresh();changed();});setupButton(clearPad,"Clear pad",[this]{proc.pad={};proc.padName.clear();refresh();changed();});setupButton(match,"Match pad root",[this]{matchPad();});
   setupButton(capture,"Capture input",[this]{if(!capturing){if(learningContext){status.setText("Finish context learning first.",dontSendNotification);return;}proc.beginCapture();capturing=true;capture.setButtonText("Finish capture");status.setText("Play the FX clip in Fairlight, then finish capture.",dontSendNotification);}else finishCapture();});
   setupButton(renderBtn,"Render",[this]{renderNow();});setupButton(playBtn,"Preview",[this]{if(ensureRendered()){proc.play(rendered);syncBtn.setButtonText("Place at cut");}});setupButton(stopBtn,"Stop",[this]{proc.stop();});setupButton(exportBtn,"Export WAV",[this]{exportWav();});setupButton(variation,"New variation",[this]{++seed;changed();status.setText("Variation ready. Render or preview.",dontSendNotification);});
   const StringArray modes{"Tune sample","Riser","Swoosh","Pad","FX + Pad transition","Downer","Impact","Sub drop","Swell","Braam","Reverse impact"};
   for(int i=0;i<modes.size();++i)mode.addItem(modes[i],i+1);
   for(int i:{1,2,5,6,7,8,9,10})shape.addItem(modes[i],i+1);
   reference.addItem("Main input",1);reference.addItem("Music sidechain",2);reference.setSelectedId(1,dontSendNotification);
   addAndMakeVisible(reference);addAndMakeVisible(cutField);cutField.setText("0.000");cutField.setInputRestrictions(16,"0123456789.-");
   cutField.onTextChange=[this]{proc.disarmTimeline();syncBtn.setButtonText("Place at cut");};
   setupButton(markCut,"Mark playhead",[this]{
    if(!proc.hostValid.load()){status.setText("No host position yet. Play briefly, or enter host timeline seconds.",dontSendNotification);return;}
    cutField.setText(String(double(proc.hostSample.load())/proc.sr.load(),3));status.setText("Last host position marked. Verify cut seconds before learning.",dontSendNotification);
   });
   setupButton(learn,"Learn +/- 4s",[this]{
    if(learningContext){finishLearning();return;}
    if(capturing){status.setText("Finish source capture first.",dontSendNotification);return;}
    if(!validCut()){status.setText("Enter a valid host cut position first.",dontSendNotification);return;}
    if(reference.getSelectedId()==2&&!proc.sidechainAvailable.load()){status.setText("Enable the Music Reference sidechain in Fairlight first.",dontSendNotification);return;}
    proc.beginContext(cutField.getText().getDoubleValue(),reference.getSelectedId()==2);learningContext=true;learn.setButtonText("Finish learn");
    status.setText("Play across the cut, starting at least 4 seconds before it.",dontSendNotification);
   });
   setupButton(syncBtn,"Place at cut",[this]{
    if(proc.timelineArmed.load()){proc.disarmTimeline();syncBtn.setButtonText("Place at cut");return;}
    if(!validCut()||!proc.hostValid.load()){status.setText("A valid host transport position and cut are required.",dontSendNotification);return;}
    if(ensureRendered()){proc.armTimeline(rendered,cutField.getText().getDoubleValue(),anchor);syncBtn.setButtonText("Disarm placement");status.setText("Armed: playback and bounce use host sample position. Save WAV for persistent placement.",dontSendNotification);}
   });
   addAndMakeVisible(contextInfo);contextInfo.setColour(Label::textColourId,accent);contextInfo.setFont(Font(13.f));contextInfo.setText("Before: not learned     |     After: not learned",dontSendNotification);
   for(int i=0;i<keys.size();i++)root.addItem(keys[i],i+1);chord.addItem("Root only",1);chord.addItem("Minor",2);chord.addItem("Major",3);for(int i=2;i<=5;i++)octave.addItem(String(i),i-1);
   for(auto* c:{&mode,&root,&chord,&octave,&shape}){addAndMakeVisible(*c);c->onChange=[this]{changed();refreshPitch();};c->setColour(ComboBox::backgroundColourId,panel);c->setColour(ComboBox::textColourId,ink);c->setColour(ComboBox::outlineColourId,Colour(0xff435163));}
   setupSlider(duration,.5,30,.1," s");setupSlider(padSeconds,1,60,.1," s");setupSlider(blend,0,5,.05," s");setupSlider(tone,0,1,.01,"");setupSlider(air,0,1,.01,"");setupSlider(gain,0,1,.01,"");
   for(auto* l:{&sourceInfo,&padInfo,&pitchInfo,&status}){addAndMakeVisible(*l);l->setColour(Label::textColourId,ink);l->setFont(Font(14.0f));l->setJustificationType(Justification::centredLeft);l->setMinimumHorizontalScale(.75f);}
   auto s=proc.getSettings();mode.setSelectedId(int(s.mode)+1,dontSendNotification);root.setSelectedId(s.root+1,dontSendNotification);chord.setSelectedId(s.chord+1,dontSendNotification);octave.setSelectedId(s.octave-1,dontSendNotification);duration.setValue(s.duration,dontSendNotification);padSeconds.setValue(s.padSeconds,dontSendNotification);blend.setValue(s.blend,dontSendNotification);tone.setValue(s.tone,dontSendNotification);air.setValue(s.air,dontSendNotification);gain.setValue(s.gain,dontSendNotification);seed=s.seed;startRoot=s.startRoot;shape.setSelectedId(int(s.transitionType)+1,dontSendNotification);refresh();status.setText("Load audio or generate an original transition. All exports are stereo 48 kHz / 24-bit.",dontSendNotification);startTimerHz(5);
 }
 ~Editor() override {stopTimer();if(capturing)proc.finishCapture();if(learningContext)proc.finishContext();proc.stop();}
 void paint(Graphics& g) override {
   g.fillAll(bg);g.setColour(panel);g.fillRoundedRectangle(20,86,860,114,10);g.fillRoundedRectangle(20,211,860,116,10);g.fillRoundedRectangle(20,339,860,114,10);g.fillRoundedRectangle(20,466,860,132,10);g.fillRoundedRectangle(20,610,860,106,10);
   g.setColour(ink);g.setFont(Font(27.f,Font::bold));g.drawText("LZ  /  TRANSITION DESIGNER",22,15,740,34,Justification::centredLeft);g.setColour(muted);g.setFont(14.f);g.drawText("TONAL SOUND DESIGN     /     FAIRLIGHT WORKFLOW     /     v0.2",24,51,850,20,Justification::centredLeft);
   tag(g,"01  SOURCE & REFERENCE",32,92);tag(g,"02  HARMONY",32,217);tag(g,"03  SHAPE & TEXTURE",32,345);tag(g,"04  TIMELINE CONTEXT",32,472);tag(g,"05  WAVEFORM / DRAG TO ALIGN WITH CUT",32,615);
   tag(g,"MODE",34,245);tag(g,"FX SHAPE",251,245);tag(g,"TARGET ROOT",445,245);tag(g,"CHORD",593,245);tag(g,"OCTAVE",749,245);
   tag(g,"FX LENGTH",34,373);tag(g,"PAD LENGTH",176,373);tag(g,"CROSSFADE",318,373);tag(g,"TONE",460,373);tag(g,"AIR",602,373);tag(g,"GAIN",744,373);
   auto wave=waveBounds();g.setColour(bg);g.fillRoundedRectangle(wave.toFloat(),4);
   g.setColour(Colour(0xff3d4c58));g.drawHorizontalLine(wave.getCentreY(),float(wave.getX()),float(wave.getRight()));
   if(!rendered.empty()&&!dirty){
    auto d=rendered.size()/rendered.rate;auto scale=wave.getWidth()/waveSpan();auto hit=wave.getCentreX();auto left=hit-anchor*scale;
    Graphics::ScopedSaveState saved(g);g.reduceClipRegion(wave);
    g.setColour(accent.withAlpha(.12f));g.fillRect(float(left),float(wave.getY()),float(d*scale),float(wave.getHeight()));
    g.setColour(accent);
    for(size_t i=0;i<peaks.size();++i){
     auto x=left+(double(i)/std::max<size_t>(1,peaks.size()-1))*d*scale;
     if(x>=wave.getX()&&x<wave.getRight())g.drawVerticalLine(int(x),wave.getCentreY()-peaks[i].second*23,wave.getCentreY()-peaks[i].first*23);
    }
    g.setColour(Colour(0xffffcc83));g.drawVerticalLine(hit,float(wave.getY()),float(wave.getBottom()));g.setFont(11.f);g.drawText("CUT",hit+4,wave.getY(),40,14,Justification::centredLeft);
   }else{g.setColour(muted);g.drawText("Render to see waveform. Drag the audio relative to the fixed cut marker.",wave,Justification::centred);}

 }
 void resized() override {
   load.setBounds(32,119,104,30);clearFx.setBounds(142,119,80,30);capture.setBounds(228,119,145,30);sourceInfo.setBounds(385,119,479,30);
   loadPad.setBounds(32,157,104,30);clearPad.setBounds(142,157,80,30);match.setBounds(228,157,145,30);padInfo.setBounds(385,157,479,30);
   mode.setBounds(34,264,208,32);shape.setBounds(251,264,184,32);root.setBounds(445,264,138,32);chord.setBounds(593,264,146,32);octave.setBounds(749,264,115,32);pitchInfo.setBounds(34,299,830,25);
   Slider* all[]={&duration,&padSeconds,&blend,&tone,&air,&gain};for(int i=0;i<6;i++)all[i]->setBounds(34+i*142,393,130,44);
   reference.setBounds(32,498,175,30);cutField.setBounds(215,498,100,30);markCut.setBounds(323,498,124,30);learn.setBounds(455,498,125,30);syncBtn.setBounds(588,498,276,30);contextInfo.setBounds(32,539,830,44);
   renderBtn.setBounds(20,731,115,38);playBtn.setBounds(145,731,115,38);stopBtn.setBounds(270,731,85,38);variation.setBounds(365,731,155,38);exportBtn.setBounds(700,731,180,38);status.setBounds(22,779,856,30);
 }
 void mouseDown(const MouseEvent& e) override{
  if(!dirty&&!rendered.empty()&&waveBounds().contains(e.getPosition())){dragWave=true;dragAnchor=anchor;dragX=e.x;}
 }
 void mouseDrag(const MouseEvent& e) override{
  if(!dragWave)return;anchor=jlimit(-5.,rendered.size()/rendered.rate+5.,dragAnchor-(e.x-dragX)*waveSpan()/waveBounds().getWidth());anchorManual=true;proc.disarmTimeline();syncBtn.setButtonText("Place at cut");repaint();
 }
 void mouseUp(const MouseEvent&) override{if(dragWave){dragWave=false;status.setText("FX start relative to cut: "+String(-anchor,3)+" s. Place at cut to arm.",dontSendNotification);}}
private:
 Rectangle<int> waveBounds()const{return {32,642,836,60};}
 double waveSpan()const{return std::max(12.,rendered.empty()?12.:rendered.size()/rendered.rate*2+12.);}
 bool validCut()const{auto t=cutField.getText();return t.isNotEmpty()&&t.containsAnyOf("0123456789")&&std::isfinite(t.getDoubleValue())&&std::abs(t.getDoubleValue())<864000.;}
 void makePeaks(){peaks.clear();if(rendered.empty())return;size_t n=std::min<size_t>(1000,rendered.size());peaks.resize(n);for(size_t i=0;i<n;++i){float lo=0,hi=0;for(size_t j=i*rendered.size()/n;j<(i+1)*rendered.size()/n;++j){lo=std::min(lo,rendered.l[j]);hi=std::max(hi,rendered.l[j]);}peaks[i]={lo,hi};}}
 void finishLearning(){
  auto pair=proc.finishContext();learningContext=false;learn.setButtonText("Learn +/- 4s");
  if(pair.first.empty()||pair.second.empty()){status.setText("Insufficient coverage. Play across the full 8-second window; check routing and host time.",dontSendNotification);return;}
  auto a=lz::analyzeContext(pair.first),b=lz::analyzeContext(pair.second);
  auto name=[&](const lz::ContextAnalysis& x){return x.tonal()?keys[x.root]+(x.chord==1?" minor":x.chord==2?" major":" root"):String("uncertain");};
  contextInfo.setText("Before: "+name(a)+"  |  After: "+name(b)+"   |   RMS "+String(a.rms,3)+" / "+String(b.rms,3),dontSendNotification);
  auto s=lz::matchContext(controls(),a,b);startRoot=s.startRoot;root.setSelectedId(s.root+1,dontSendNotification);chord.setSelectedId(s.chord+1,dontSendNotification);gain.setValue(s.gain,dontSendNotification);changed();refreshPitch();
  status.setText(b.tonal()?"Matched destination; generated riser starts on the previous root.":"Destination uncertain; using previous root or existing target.",dontSendNotification);
  renderNow();
 }
 Processor& proc;AudioFormatManager formats;std::unique_ptr<FileChooser> chooser;TextButton load,loadPad,clearFx,clearPad,match,capture,renderBtn,playBtn,stopBtn,exportBtn,variation;ComboBox mode,root,chord,octave,shape,reference;TextEditor cutField;TextButton markCut,learn,syncBtn;Label contextInfo;std::vector<std::pair<float,float>> peaks;int startRoot=-1,dragX=0;double anchor=0,dragAnchor=0;bool anchorManual=false,dragWave=false,learningContext=false;Slider duration,padSeconds,blend,tone,air,gain;Label sourceInfo,padInfo,pitchInfo,status;lz::Audio rendered;lz::Pitch detected;lz::Root padDetected;unsigned seed=42;bool dirty=true,capturing=false;
 void tag(Graphics& g,const String& s,int x,int y){g.setColour(muted);g.setFont(Font(12.f,Font::bold));g.drawText(s,x,y,300,18,Justification::centredLeft);}
 void setupButton(TextButton& b,const String& t,std::function<void()> cb){b.setButtonText(t);b.setColour(TextButton::buttonColourId,panel.brighter(.10f));b.setColour(TextButton::textColourOffId,ink);if(t=="Export WAV")b.setColour(TextButton::buttonColourId,Colour(0xff17766b));b.onClick=std::move(cb);addAndMakeVisible(b);}
 void setupSlider(Slider& s,double lo,double hi,double step,const String& suffix){s.setRange(lo,hi,step);s.setSliderStyle(Slider::LinearHorizontal);s.setTextBoxStyle(Slider::TextBoxBelow,false,90,19);s.setTextValueSuffix(suffix);s.setColour(Slider::trackColourId,accent);s.setColour(Slider::textBoxTextColourId,ink);s.setColour(Slider::textBoxOutlineColourId,Colours::transparentBlack);s.onValueChange=[this]{changed();};addAndMakeVisible(s);}
 lz::Settings controls(){lz::Settings s;s.mode=lz::Mode(jlimit(0,10,mode.getSelectedId()-1));s.transitionType=lz::Mode(jlimit(1,10,shape.getSelectedId()-1));s.startRoot=startRoot;s.root=jlimit(0,11,root.getSelectedId()-1);s.chord=jlimit(0,2,chord.getSelectedId()-1);s.octave=jlimit(2,5,octave.getSelectedId()+1);s.duration=duration.getValue();s.padSeconds=padSeconds.getValue();s.blend=blend.getValue();s.tone=tone.getValue();s.air=air.getValue();s.gain=gain.getValue();s.seed=seed;return s;}
 void changed(){dirty=true;proc.disarmTimeline();syncBtn.setButtonText("Place at cut");proc.putSettings(controls());repaint();}
 void refresh(){detected=lz::endPitch(proc.source);padDetected=lz::padRoot(proc.pad);sourceInfo.setText(proc.source.empty()?"No source FX loaded":proc.sourceName+"   /   "+String(proc.source.size()/proc.source.rate,2)+" s",dontSendNotification);padInfo.setText(proc.pad.empty()?"No reference pad (synthesized pad will be used)":proc.padName+"   /   "+(padDetected.note>=0&&padDetected.confidence>=.12?keys[padDetected.note]+" root candidate":"Root uncertain"),dontSendNotification);refreshPitch();}
 void refreshPitch(){String s="Target: "+keys[jlimit(0,11,root.getSelectedId()-1)]+"   |   ";if(proc.source.empty())s+="Synthesized FX tuned by design";else if(detected.tonal())s+="Detected end: "+String(lz::noteName(detected.midi))+" ("+String(detected.hz,1)+" Hz)   |   Shift: "+String(lz::correction(detected,root.getSelectedId()-1),2)+" semitones";else s+="No reliable tonal end detected - pitch preserved";pitchInfo.setText(s,dontSendNotification);}
 void matchPad(){if(padDetected.note>=0&&padDetected.confidence>=.12){root.setSelectedId(padDetected.note+1,sendNotificationSync);status.setText("Matched reference root candidate; verify by ear for complex chords.",dontSendNotification);}else status.setText("Reference root uncertain. Automatic match not applied.",dontSendNotification);}
 lz::Audio readAudio(const File& f){std::unique_ptr<AudioFormatReader> reader(formats.createReaderFor(f));if(!reader)throw std::runtime_error("Unsupported or unreadable file");if(reader->sampleRate<8000||reader->sampleRate>192000||reader->lengthInSamples<1||reader->lengthInSamples>reader->sampleRate*60)throw std::runtime_error("Import 0-60 seconds at 8-192 kHz");int n=int(reader->lengthInSamples);AudioBuffer<float> b(2,n);b.clear();if(!reader->read(&b,0,n,0,true,true))throw std::runtime_error("Audio decode failed");lz::Audio a;a.rate=reader->sampleRate;a.l.assign(b.getReadPointer(0),b.getReadPointer(0)+n);if(reader->numChannels==1)a.r=a.l;else a.r.assign(b.getReadPointer(1),b.getReadPointer(1)+n);return a;}
 void choose(bool isPad){chooser=std::make_unique<FileChooser>(isPad?"Select a reference pad":"Select FX audio",File{},"*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");Component::SafePointer<Editor> safe(this);chooser->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles,[safe,isPad](const FileChooser& fc){if(safe==nullptr)return;auto file=fc.getResult();if(!file.existsAsFile())return;try{auto a=safe->readAudio(file);if(isPad){safe->proc.pad=std::move(a);safe->proc.padName=file.getFileName();}else{safe->proc.source=std::move(a);safe->proc.sourceName=file.getFileName();}safe->refresh();safe->changed();if(isPad)safe->matchPad();else safe->status.setText("FX analyzed automatically. Choose target, then render or preview.",dontSendNotification);}catch(const std::exception& e){safe->status.setText(String(e.what()),dontSendNotification);}});}
 void finishCapture(){auto a=proc.finishCapture();capturing=false;capture.setButtonText("Capture input");if(a.empty()){status.setText("No host audio captured. Start playback first.",dontSendNotification);return;}proc.source=std::move(a);proc.sourceName="Captured host audio";refresh();changed();status.setText("Capture analyzed. Ready to render.",dontSendNotification);}
 void timerCallback() override {if(learningContext){if(proc.contextReady.load()){finishLearning();return;}status.setText("Learning music context: "+String(proc.contextProgress.load()*100,0)+"%   |   "+(proc.hostValid.load()?String("Host time available"):String("No host time")),dontSendNotification);return;}if(capturing){if(proc.captureReady.load()){finishCapture();return;}status.setText("Capturing host input: "+String(proc.captureCount.load()/proc.sr.load(),1)+" / 60 s",dontSendNotification);}}
 bool renderNow(){if(capturing||learningContext){status.setText("Finish capture before rendering.",dontSendNotification);return false;}auto s=controls();if(s.mode==lz::Mode::Tune&&proc.source.empty()){status.setText("Load or capture an FX sample first.",dontSendNotification);return false;}proc.stop();try{rendered=lz::render(s,proc.source,proc.pad);dirty=false;makePeaks();if(!anchorManual){auto d=rendered.size()/rendered.rate;anchor=s.mode==lz::Mode::Pad?0.:s.mode==lz::Mode::Transition?std::min(d,proc.source.empty()?s.duration:proc.source.size()/proc.source.rate):s.mode==lz::Mode::Impact||s.mode==lz::Mode::SubDrop||s.mode==lz::Mode::Braam||s.mode==lz::Mode::Downer?0.:s.mode==lz::Mode::Swoosh||s.mode==lz::Mode::Swell?d*.5:d;}repaint();status.setText("Rendered "+String(rendered.size()/rendered.rate,2)+" s  |  48 kHz stereo  |  ready to preview or export",dontSendNotification);return !rendered.empty();}catch(const std::exception& e){status.setText(String(e.what()),dontSendNotification);return false;}}
 bool ensureRendered(){return (!dirty&&!rendered.empty())||renderNow();}
 void exportWav(){if(!ensureRendered())return;chooser=std::make_unique<FileChooser>("Export 24-bit WAV",File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("LZ-Transition.wav"),"*.wav");Component::SafePointer<Editor> safe(this);chooser->launchAsync(FileBrowserComponent::saveMode|FileBrowserComponent::canSelectFiles|FileBrowserComponent::warnAboutOverwriting,[safe](const FileChooser& fc){if(safe==nullptr)return;auto f=fc.getResult();if(f==File{})return;try{f=f.withFileExtension("wav");lz::writeWav(safe->rendered,f.getFullPathName().toStdString());safe->status.setText("Saved: "+f.getFileName()+" - import into Resolve.",dontSendNotification);}catch(const std::exception& e){safe->status.setText(String(e.what()),dontSendNotification);}});}
};
AudioProcessorEditor* Processor::createEditor(){return new Editor(*this);}
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new Processor();}
