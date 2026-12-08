#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "Dsp.h"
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
 Processor():AudioProcessor(BusesProperties().withInput("Input",AudioChannelSet::stereo(),true).withOutput("Output",AudioChannelSet::stereo(),true)){}
 const String getName() const override {return "LZ Transition Designer";}
 bool acceptsMidi() const override{return false;} bool producesMidi() const override{return false;} bool isMidiEffect() const override{return false;}
 double getTailLengthSeconds() const override{return 0;}
 int getNumPrograms() override{return 1;} int getCurrentProgram() override{return 0;} void setCurrentProgram(int) override{} const String getProgramName(int) override{return {};} void changeProgramName(int,const String&) override{}
 bool hasEditor() const override{return true;} AudioProcessorEditor* createEditor() override;
 bool isBusesLayoutSupported(const BusesLayout& b) const override {auto o=b.getMainOutputChannelSet();auto i=b.getMainInputChannelSet();return (o==AudioChannelSet::mono()||o==AudioChannelSet::stereo())&&i==o;}
 void prepareToPlay(double rate,int) override {sr.store(rate);const SpinLock::ScopedLockType guard(audioLock);playing=false;capturing=false;captureReady=false;}
 void releaseResources() override {const SpinLock::ScopedLockType guard(audioLock);playing=false;capturing=false;}
 void processBlock(AudioBuffer<float>& b,MidiBuffer&) override {
   ScopedNoDenormals noDenormals; const SpinLock::ScopedTryLockType guard(audioLock);if(!guard.isLocked())return;
   if(capturing&&b.getNumChannels()>0){size_t n=std::min(size_t(b.getNumSamples()),capture.size()-captured);auto* l=b.getReadPointer(0);auto* r=b.getReadPointer(b.getNumChannels()>1?1:0);for(size_t i=0;i<n;++i){capture.l[captured+i]=l[i];capture.r[captured+i]=r[i];}captured+=n;captureCount.store(captured);if(captured==capture.size()){capturing=false;captureReady=true;}}
   if(playing){for(int i=0;i<b.getNumSamples();i++){if(pos>=preview.size()){for(int c=0;c<b.getNumChannels();c++)b.setSample(c,i,0);playing=false;continue;}for(int c=0;c<b.getNumChannels();c++)b.setSample(c,i,c==0?preview.l[pos]:preview.r[pos]);++pos;}}
 }
 void play(const lz::Audio& a){auto next=lz::resample(a,sr.load());lz::Audio old;{const SpinLock::ScopedLockType guard(audioLock);if(capturing||captureReady)return;old=std::move(preview);preview=std::move(next);pos=0;playing=!preview.empty();}}
 void stop(){const SpinLock::ScopedLockType guard(audioLock);playing=false;}
 void beginCapture(){lz::Audio a;a.rate=sr.load();size_t n=size_t(a.rate*60);a.l.resize(n);a.r.resize(n);lz::Audio old;{const SpinLock::ScopedLockType guard(audioLock);old=std::move(capture);capture=std::move(a);captured=0;captureCount.store(0);playing=false;captureReady=false;capturing=true;}}
 lz::Audio finishCapture(){lz::Audio a;size_t n=0;{const SpinLock::ScopedLockType guard(audioLock);capturing=false;captureReady=false;n=captured;a=std::move(capture);captured=0;captureCount.store(0);}a.l.resize(n);a.r.resize(n);return a;}
 std::atomic<double> sr{48000};std::atomic<size_t> captureCount{0};std::atomic<bool> captureReady{false};
 lz::Audio source,pad;String sourceName,padName; // editor/message thread only
 lz::Settings getSettings(){const ScopedLock guard(stateLock);return settings;}
 void putSettings(lz::Settings s){const ScopedLock guard(stateLock);settings=s;}
 void getStateInformation(MemoryBlock& dest) override {auto s=getSettings();XmlElement e("LZTransitionDesigner");e.setAttribute("mode",int(s.mode));e.setAttribute("root",s.root);e.setAttribute("chord",s.chord);e.setAttribute("octave",s.octave);e.setAttribute("duration",s.duration);e.setAttribute("padSeconds",s.padSeconds);e.setAttribute("blend",s.blend);e.setAttribute("tone",s.tone);e.setAttribute("air",s.air);e.setAttribute("gain",s.gain);e.setAttribute("seed",int(s.seed));copyXmlToBinary(e,dest);}
 void setStateInformation(const void* data,int size) override {auto e=getXmlFromBinary(data,size);if(!e||!e->hasTagName("LZTransitionDesigner"))return;lz::Settings s;s.mode=lz::Mode(jlimit(0,4,e->getIntAttribute("mode",4)));s.root=jlimit(0,11,e->getIntAttribute("root",7));s.chord=jlimit(0,2,e->getIntAttribute("chord",1));s.octave=jlimit(2,5,e->getIntAttribute("octave",3));s.duration=jlimit(.5,30.,e->getDoubleAttribute("duration",5));s.padSeconds=jlimit(1.,60.,e->getDoubleAttribute("padSeconds",8));s.blend=jlimit(0.,5.,e->getDoubleAttribute("blend",1.1));s.tone=jlimit(0.,1.,e->getDoubleAttribute("tone",.65));s.air=jlimit(0.,1.,e->getDoubleAttribute("air",.45));s.gain=jlimit(0.,1.,e->getDoubleAttribute("gain",.8));s.seed=unsigned(e->getIntAttribute("seed",42));putSettings(s);}
private:
 SpinLock audioLock;CriticalSection stateLock;lz::Settings settings;lz::Audio preview,capture;size_t pos=0,captured=0;bool playing=false,capturing=false;
};
class Editor final : public AudioProcessorEditor, private Timer {
public:
 explicit Editor(Processor& p):AudioProcessorEditor(p),proc(p){
   setOpaque(true);setSize(900,654);formats.registerBasicFormats();
   setupButton(load,"Load FX",[this]{choose(false);});setupButton(loadPad,"Load pad",[this]{choose(true);});setupButton(clearFx,"Clear FX",[this]{proc.source={};proc.sourceName.clear();refresh();changed();});setupButton(clearPad,"Clear pad",[this]{proc.pad={};proc.padName.clear();refresh();changed();});setupButton(match,"Match pad root",[this]{matchPad();});
   setupButton(capture,"Capture input",[this]{if(!capturing){proc.beginCapture();capturing=true;capture.setButtonText("Finish capture");status.setText("Play the FX clip in Fairlight, then finish capture.",dontSendNotification);}else finishCapture();});
   setupButton(renderBtn,"Render",[this]{renderNow();});setupButton(playBtn,"Preview",[this]{if(ensureRendered())proc.play(rendered);});setupButton(stopBtn,"Stop",[this]{proc.stop();});setupButton(exportBtn,"Export WAV",[this]{exportWav();});setupButton(variation,"New variation",[this]{++seed;changed();status.setText("Variation ready. Render or preview.",dontSendNotification);});
   for(int i=0;i<5;i++)mode.addItem(StringArray{"Tune sample","Riser","Swoosh","Pad","FX + Pad transition"}[i],i+1);
   for(int i=0;i<keys.size();i++)root.addItem(keys[i],i+1);chord.addItem("Root only",1);chord.addItem("Minor",2);chord.addItem("Major",3);for(int i=2;i<=5;i++)octave.addItem(String(i),i-1);
   for(auto* c:{&mode,&root,&chord,&octave}){addAndMakeVisible(*c);c->onChange=[this]{changed();refreshPitch();};c->setColour(ComboBox::backgroundColourId,panel);c->setColour(ComboBox::textColourId,ink);c->setColour(ComboBox::outlineColourId,Colour(0xff435163));}
   setupSlider(duration,.5,30,.1," s");setupSlider(padSeconds,1,60,.1," s");setupSlider(blend,0,5,.05," s");setupSlider(tone,0,1,.01,"");setupSlider(air,0,1,.01,"");setupSlider(gain,0,1,.01,"");
   for(auto* l:{&sourceInfo,&padInfo,&pitchInfo,&status}){addAndMakeVisible(*l);l->setColour(Label::textColourId,ink);l->setFont(Font(14.0f));l->setJustificationType(Justification::centredLeft);l->setMinimumHorizontalScale(.75f);}
   auto s=proc.getSettings();mode.setSelectedId(int(s.mode)+1,dontSendNotification);root.setSelectedId(s.root+1,dontSendNotification);chord.setSelectedId(s.chord+1,dontSendNotification);octave.setSelectedId(s.octave-1,dontSendNotification);duration.setValue(s.duration,dontSendNotification);padSeconds.setValue(s.padSeconds,dontSendNotification);blend.setValue(s.blend,dontSendNotification);tone.setValue(s.tone,dontSendNotification);air.setValue(s.air,dontSendNotification);gain.setValue(s.gain,dontSendNotification);seed=s.seed;refresh();status.setText("Load audio or generate an original transition. All exports are stereo 48 kHz / 24-bit.",dontSendNotification);startTimerHz(5);
 }
 ~Editor() override {stopTimer();if(capturing)proc.finishCapture();proc.stop();}
 void paint(Graphics& g) override {
   g.fillAll(bg);g.setColour(panel);g.fillRoundedRectangle(20,86,860,114,10);g.fillRoundedRectangle(20,211,860,116,10);g.fillRoundedRectangle(20,339,860,114,10);g.fillRoundedRectangle(20,466,860,92,10);
   g.setColour(ink);g.setFont(Font(27.f,Font::bold));g.drawText("LZ  /  TRANSITION DESIGNER",22,15,740,34,Justification::centredLeft);g.setColour(muted);g.setFont(14.f);g.drawText("TONAL SOUND DESIGN     /     FAIRLIGHT WORKFLOW     /     v0.1",24,51,850,20,Justification::centredLeft);
   tag(g,"01  SOURCE & REFERENCE",32,92);tag(g,"02  HARMONY",32,217);tag(g,"03  SHAPE & TEXTURE",32,345);tag(g,"04  WAVEFORM / OUTPUT",32,472);
   tag(g,"MODE",34,245);tag(g,"TARGET ROOT",340,245);tag(g,"CHORD",518,245);tag(g,"OCTAVE",700,245);
   tag(g,"FX LENGTH",34,373);tag(g,"PAD LENGTH",176,373);tag(g,"CROSSFADE",318,373);tag(g,"TONE",460,373);tag(g,"AIR",602,373);tag(g,"GAIN",744,373);
   Rectangle<int> wave(32,499,836,47);g.setColour(bg);g.fillRoundedRectangle(wave.toFloat(),4);g.setColour(Colour(0xff3d4c58));g.drawHorizontalLine(wave.getCentreY(),float(wave.getX()),float(wave.getRight()));
   if(!rendered.empty()&&!dirty){g.setColour(accent);for(int x=0;x<wave.getWidth();x++){size_t a=size_t(x)*rendered.size()/wave.getWidth(),b=size_t(x+1)*rendered.size()/wave.getWidth();float lo=0,hi=0;for(size_t j=a;j<b;j++){lo=std::min(lo,rendered.l[j]);hi=std::max(hi,rendered.l[j]);}g.drawVerticalLine(wave.getX()+x,wave.getCentreY()-hi*22,wave.getCentreY()-lo*22);}}else{g.setColour(muted);g.drawText("Render to see the waveform",wave,Justification::centred);}
 }
 void resized() override {
   load.setBounds(32,119,104,30);clearFx.setBounds(142,119,80,30);capture.setBounds(228,119,145,30);sourceInfo.setBounds(385,119,479,30);
   loadPad.setBounds(32,157,104,30);clearPad.setBounds(142,157,80,30);match.setBounds(228,157,145,30);padInfo.setBounds(385,157,479,30);
   mode.setBounds(34,264,292,32);root.setBounds(340,264,162,32);chord.setBounds(518,264,166,32);octave.setBounds(700,264,164,32);pitchInfo.setBounds(34,299,830,25);
   Slider* all[]={&duration,&padSeconds,&blend,&tone,&air,&gain};for(int i=0;i<6;i++)all[i]->setBounds(34+i*142,393,130,44);
   renderBtn.setBounds(20,571,115,38);playBtn.setBounds(145,571,115,38);stopBtn.setBounds(270,571,85,38);variation.setBounds(365,571,155,38);exportBtn.setBounds(700,571,180,38);status.setBounds(22,615,856,30);
 }
private:
 Processor& proc;AudioFormatManager formats;std::unique_ptr<FileChooser> chooser;TextButton load,loadPad,clearFx,clearPad,match,capture,renderBtn,playBtn,stopBtn,exportBtn,variation;ComboBox mode,root,chord,octave;Slider duration,padSeconds,blend,tone,air,gain;Label sourceInfo,padInfo,pitchInfo,status;lz::Audio rendered;lz::Pitch detected;lz::Root padDetected;unsigned seed=42;bool dirty=true,capturing=false;
 void tag(Graphics& g,const String& s,int x,int y){g.setColour(muted);g.setFont(Font(12.f,Font::bold));g.drawText(s,x,y,300,18,Justification::centredLeft);}
 void setupButton(TextButton& b,const String& t,std::function<void()> cb){b.setButtonText(t);b.setColour(TextButton::buttonColourId,panel.brighter(.10f));b.setColour(TextButton::textColourOffId,ink);if(t=="Export WAV")b.setColour(TextButton::buttonColourId,Colour(0xff17766b));b.onClick=std::move(cb);addAndMakeVisible(b);}
 void setupSlider(Slider& s,double lo,double hi,double step,const String& suffix){s.setRange(lo,hi,step);s.setSliderStyle(Slider::LinearHorizontal);s.setTextBoxStyle(Slider::TextBoxBelow,false,90,19);s.setTextValueSuffix(suffix);s.setColour(Slider::trackColourId,accent);s.setColour(Slider::textBoxTextColourId,ink);s.setColour(Slider::textBoxOutlineColourId,Colours::transparentBlack);s.onValueChange=[this]{changed();};addAndMakeVisible(s);}
 lz::Settings controls(){lz::Settings s;s.mode=lz::Mode(jlimit(0,4,mode.getSelectedId()-1));s.root=jlimit(0,11,root.getSelectedId()-1);s.chord=jlimit(0,2,chord.getSelectedId()-1);s.octave=jlimit(2,5,octave.getSelectedId()+1);s.duration=duration.getValue();s.padSeconds=padSeconds.getValue();s.blend=blend.getValue();s.tone=tone.getValue();s.air=air.getValue();s.gain=gain.getValue();s.seed=seed;return s;}
 void changed(){dirty=true;proc.putSettings(controls());repaint();}
 void refresh(){detected=lz::endPitch(proc.source);padDetected=lz::padRoot(proc.pad);sourceInfo.setText(proc.source.empty()?"No source FX loaded":proc.sourceName+"   /   "+String(proc.source.size()/proc.source.rate,2)+" s",dontSendNotification);padInfo.setText(proc.pad.empty()?"No reference pad (synthesized pad will be used)":proc.padName+"   /   "+(padDetected.note>=0&&padDetected.confidence>=.12?keys[padDetected.note]+" root candidate":"Root uncertain"),dontSendNotification);refreshPitch();}
 void refreshPitch(){String s="Target: "+keys[jlimit(0,11,root.getSelectedId()-1)]+"   |   ";if(proc.source.empty())s+="Synthesized FX tuned by design";else if(detected.tonal())s+="Detected end: "+String(lz::noteName(detected.midi))+" ("+String(detected.hz,1)+" Hz)   |   Shift: "+String(lz::correction(detected,root.getSelectedId()-1),2)+" semitones";else s+="No reliable tonal end detected - pitch preserved";pitchInfo.setText(s,dontSendNotification);}
 void matchPad(){if(padDetected.note>=0&&padDetected.confidence>=.12){root.setSelectedId(padDetected.note+1,sendNotificationSync);status.setText("Matched reference root candidate; verify by ear for complex chords.",dontSendNotification);}else status.setText("Reference root uncertain. Automatic match not applied.",dontSendNotification);}
 lz::Audio readAudio(const File& f){std::unique_ptr<AudioFormatReader> reader(formats.createReaderFor(f));if(!reader)throw std::runtime_error("Unsupported or unreadable file");if(reader->sampleRate<8000||reader->sampleRate>192000||reader->lengthInSamples<1||reader->lengthInSamples>reader->sampleRate*60)throw std::runtime_error("Import 0-60 seconds at 8-192 kHz");int n=int(reader->lengthInSamples);AudioBuffer<float> b(2,n);b.clear();if(!reader->read(&b,0,n,0,true,true))throw std::runtime_error("Audio decode failed");lz::Audio a;a.rate=reader->sampleRate;a.l.assign(b.getReadPointer(0),b.getReadPointer(0)+n);if(reader->numChannels==1)a.r=a.l;else a.r.assign(b.getReadPointer(1),b.getReadPointer(1)+n);return a;}
 void choose(bool isPad){chooser=std::make_unique<FileChooser>(isPad?"Select a reference pad":"Select FX audio",File{},"*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");Component::SafePointer<Editor> safe(this);chooser->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles,[safe,isPad](const FileChooser& fc){if(safe==nullptr)return;auto file=fc.getResult();if(!file.existsAsFile())return;try{auto a=safe->readAudio(file);if(isPad){safe->proc.pad=std::move(a);safe->proc.padName=file.getFileName();}else{safe->proc.source=std::move(a);safe->proc.sourceName=file.getFileName();}safe->refresh();safe->changed();if(isPad)safe->matchPad();else safe->status.setText("FX analyzed automatically. Choose target, then render or preview.",dontSendNotification);}catch(const std::exception& e){safe->status.setText(String(e.what()),dontSendNotification);}});}
 void finishCapture(){auto a=proc.finishCapture();capturing=false;capture.setButtonText("Capture input");if(a.empty()){status.setText("No host audio captured. Start playback first.",dontSendNotification);return;}proc.source=std::move(a);proc.sourceName="Captured host audio";refresh();changed();status.setText("Capture analyzed. Ready to render.",dontSendNotification);}
 void timerCallback() override {if(capturing){if(proc.captureReady.load()){finishCapture();return;}status.setText("Capturing host input: "+String(proc.captureCount.load()/proc.sr.load(),1)+" / 60 s",dontSendNotification);}}
 bool renderNow(){if(capturing){status.setText("Finish capture before rendering.",dontSendNotification);return false;}auto s=controls();if(s.mode==lz::Mode::Tune&&proc.source.empty()){status.setText("Load or capture an FX sample first.",dontSendNotification);return false;}proc.stop();try{rendered=lz::render(s,proc.source,proc.pad);dirty=false;repaint();status.setText("Rendered "+String(rendered.size()/rendered.rate,2)+" s  |  48 kHz stereo  |  ready to preview or export",dontSendNotification);return !rendered.empty();}catch(const std::exception& e){status.setText(String(e.what()),dontSendNotification);return false;}}
 bool ensureRendered(){return (!dirty&&!rendered.empty())||renderNow();}
 void exportWav(){if(!ensureRendered())return;chooser=std::make_unique<FileChooser>("Export 24-bit WAV",File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("LZ-Transition.wav"),"*.wav");Component::SafePointer<Editor> safe(this);chooser->launchAsync(FileBrowserComponent::saveMode|FileBrowserComponent::canSelectFiles|FileBrowserComponent::warnAboutOverwriting,[safe](const FileChooser& fc){if(safe==nullptr)return;auto f=fc.getResult();if(f==File{})return;try{f=f.withFileExtension("wav");lz::writeWav(safe->rendered,f.getFullPathName().toStdString());safe->status.setText("Saved: "+f.getFileName()+" - import into Resolve.",dontSendNotification);}catch(const std::exception& e){safe->status.setText(String(e.what()),dontSendNotification);}});}
};
AudioProcessorEditor* Processor::createEditor(){return new Editor(*this);}
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new Processor();}
