#include "Dsp.h"
#include "Envelope.h"
#include "ContextCapture.h"
#include "Tonal.h"
#include <cmath>
#include <iostream>
#include <random>
#include <stdexcept>
using namespace lz;
double midi_of(double f){return 69+12*std::log2(f/440);}
void check(bool pass,const char* s){std::cout<<(pass?"PASS ":"FAIL ")<<s<<'\n';if(!pass)throw std::runtime_error(s);}
Audio sine(double f,double dur=1.5){Audio a;for(int i=0;i<int(a.rate*dur);i++){float v=.5f*std::sin(6.283185307179586*f*i/a.rate);a.l.push_back(v);a.r.push_back(v);}return a;}
int main(int argc,char** argv){
{
 Envelope env;
 Audio input{48000,std::vector<float>(881,.8f),std::vector<float>(881,-.4f)};
 check(env.apply(input).l==input.l,"flat pencil is transparent");
 env.stroke(880,2,0,0);
 auto shaped=env.apply(input);
 check(shaped.l.front()==0 && shaped.r.front()==0,"draw silence on both channels");
 check(std::abs(shaped.l[220]-.4f)<1e-5 && std::abs(shaped.r[220]+.2f)<1e-5,"backwards stroke interpolates both channels");
 check(shaped.l.back()>.97f && shaped.l.back()<1,"boost has a soft ceiling");
 check(shaped.size()==input.size() && shaped.rate==input.rate,"curve preserves duration");
 env.stroke(0,0,880,0);
 check(env.apply(sine(220)).l==std::vector<float>(72000,0),"envelope follows clip length");
 Settings moving;
 moving.mode=Mode::Swoosh;
 moving.duration=1;
 auto dry=render(moving);
 Settings sculpt=moving;
 sculpt.sweep={.3,.7,.25,.5};
 check(std::abs(sculpt.sweep.phase(.21)-.25)<1e-8 && std::abs(sculpt.sweep.phase(.475)-.75)<1e-8,"shoulders control sweep timing");
 check(hitOffset(sculpt,2)==.6 && sculpt.sweep.phase(.3)==.5,"swoosh hit moves with crest");
 auto shapedFx=render(sculpt);
 check(shapedFx.size()==dry.size() && shapedFx.l!=dry.l,"sweep changes without stretching clip");
 sculpt.sweep.colour=.1;
 check(render(sculpt).l!=shapedFx.l,"colour changes synthesis independently of volume");
 moving.motion=1;
 moving.space=.7;
 auto wet=render(moving);
 check(wet.size()==dry.size() && wet.l!=dry.l && wet.r!=dry.r,"motion and space preserve timing");
 check(wet.l==render(moving).l,"repeatable variations");
 Audio one{48000,{.1f},{.1f}},two{48000,{.2f},{.2f}};
 auto mix=audition(one,0,one,two);
 check(mix.size()==2 && mix.l[0]==.1f && mix.l[1]==.3f,"monitor aligned at hit");
 check(audition(one,-.5,one,two).size()==24002,"negative anchor");
}
auto a=sine(261.625565);auto p=endPitch(a);std::cout<<p.hz<<" Hz confidence "<<p.confidence<<"\n";check(p.tonal()&&std::abs(p.hz-261.625565)<1,"C4 detection");auto sem=correction(p,7);check(std::abs(sem+5)<.05,"C to G, nearest octave");auto b=shift(a,sem);auto q=endPitch(b);std::cout<<"Shifted: "<<q.hz<<" Hz\n";check(b.size()==a.size(),"same duration");check(q.tonal()&&std::abs(q.hz-195.9977)<2,"pitch shifted to G3");auto noise=sine(100);std::mt19937 rng(1);std::uniform_real_distribution<float>d(-.5,.5);for(size_t i=0;i<noise.size();i++)noise.l[i]=noise.r[i]=d(rng);check(!endPitch(noise).tonal(),"white noise rejected");auto sweep=sine(110,2);double phase=0;for(size_t i=0;i<sweep.size();i++){double f=110*std::exp2(double(i)/(sweep.size()-1));phase+=6.283185307179586*f/sweep.rate;sweep.l[i]=sweep.r[i]=float(.5*std::sin(phase));}auto end=endPitch(sweep);std::cout<<"Sweep end estimate "<<end.hz<<" Hz\n";check(end.tonal()&&std::abs(end.hz-220)<5,"rising glissando end detection");Settings s;s.mode=Mode::Pad;s.root=7;s.chord=1;s.padSeconds=4;auto pad=generate(s);auto r=padRoot(pad);std::cout<<"Pad root "<<r.note<<" confidence "<<r.confidence<<"\n";check(r.note==7,"G minor synthesized pad root");s.mode=Mode::Transition;s.duration=3;s.blend=.7;auto tr=render(s);check(tr.size()==size_t((3+4-.7)*48000),"crossfade duration");for(float x:tr.l)if(!std::isfinite(x)||std::abs(x)>1)throw std::runtime_error("invalid sample");check(true,"finite, no clipping");s.mode=Mode::Riser;auto rise=generate(s);check(rise.size()==144000,"riser duration");auto tuned=render(Settings{Mode::Tune,7},a);check(tuned.size()==a.size(),"import tuning duration");auto before=analyzeContext(sine(261.625565)),after=analyzeContext(sine(195.9977));
check(before.tonal()&&before.root==0,"before context C");
check(after.tonal()&&after.root==7,"after context G");
check(!analyzeContext(noise).tonal(),"context rejects white noise");
auto matched=matchContext(Settings{},before,after);
check(matched.root==7&&matched.startRoot==0,"C to G context");
ContextCapture cap;cap.arm(48000,48000,1.);
auto cTone=sine(261.625565,1),gTone=sine(195.9977,1);
cap.ingest(0,cTone.l.data(),cTone.r.data(),cTone.size());
cap.ingest(0,cTone.l.data(),cTone.r.data(),cTone.size());
check(!cap.complete()&&std::abs(cap.progress()-.5)<.001,"duplicate playback does not inflate coverage");
cap.ingest(48000,gTone.l.data(),gTone.r.data(),gTone.size());
check(cap.complete()&&cap.usable(),"capture exact before and after");
auto pair=cap.split();check(analyzeContext(pair.first).root==0&&analyzeContext(pair.second).root==7,"capture split at host cut");
for(auto mode:{Mode::Downer,Mode::Impact,Mode::SubDrop,Mode::Swell,Mode::Braam,Mode::ReverseImpact}){Settings fx;fx.mode=mode;fx.duration=1;auto sample=generate(fx);check(sample.size()==48000,"new transition type duration");for(auto v:sample.l)if(!std::isfinite(v))throw std::runtime_error("invalid effect");}
{Audio clicks;clicks.l.assign(size_t(48000*6),0.f);std::mt19937 g2(3);std::uniform_real_distribution<float> n2(-1,1);
 for(int beat=0;beat<12;++beat){size_t at=size_t(beat*.5*48000);for(size_t i=0;i<2400&&at+i<clicks.l.size();++i)clicks.l[at+i]=float(.7*std::exp(-double(i)/300.)*n2(g2));}
 clicks.r=clicks.l;auto t=estimateTempo(clicks);std::cout<<"Tempo "<<t.first<<" conf "<<t.second<<"\n";
 check(std::abs(t.first-120)<3&&t.second>=.3,"120 BPM click tempo");
 Audio quiet;quiet.l.assign(48000*5,0.f);quiet.r=quiet.l;check(estimateTempo(quiet).first==0,"silence has no tempo");check(estimateTempo(sine(261.625565,5)).first==0,"steady tone has no tempo");
 check(std::abs(snapToBeats(2.5,120)-2)<1e-9&&std::abs(snapToBeats(3,120)-4)<1e-9,"snap to whole beats");
 ContextAnalysis beat;beat.bpm=120;beat.bpmConfidence=.8;Settings sn;sn.duration=2.5;sn.snapBeats=true;
 check(std::abs(matchContext(sn,beat,{}).duration-2)<1e-9,"riser length follows tempo before cut");
 Settings h;h.mode=Mode::Riser;check(hitOffset(h,3)==3,"riser hit at end");h.mode=Mode::Impact;check(hitOffset(h,3)==0,"impact hit at start");h.mode=Mode::Swoosh;check(hitOffset(h,3)==1.5,"swoosh hit centred");h.mode=Mode::Transition;h.transitionType=Mode::Swoosh;h.duration=3;check(hitOffset(h,8)==1.5,"swoosh+pad hit in swoosh centre");h.transitionType=Mode::Riser;check(hitOffset(h,8)==3,"riser+pad hit at riser end");}
{Audio land=sine(46.25,2);std::mt19937 g3(5);std::uniform_real_distribution<float> n3(-.3f,.3f);for(size_t i=0;i<land.size();++i){float v=land.l[i]+n3(g3)*.4f;land.l[i]=land.r[i]=v;}
 auto lp=landingPitch(land);std::cout<<"Landing "<<lp.hz<<" Hz conf "<<lp.confidence<<"\n";check(lp.hz>0&&std::abs(lp.midi-midi_of(46.25))<.1,"landing tone of noisy sub (F#1)");
 Audio decay=sine(440,4);for(size_t i=size_t(48000*3);i<decay.size();++i)decay.l[i]=decay.r[i]=0;check(std::abs(landingPitch(decay).hz-440)<1,"landing tone before silence");}
{auto v=varispeed(sine(220,1),2,48000);check(std::abs(endPitch(v).hz-220*std::exp2(2/12.))<1.5&&std::abs(double(v.size())-48000/std::exp2(2/12.))<2,"varispeed raises pitch, shortens");}
{ // key, chord, tuning, progression, pad generator
 auto chordAudio=[](std::vector<std::vector<int>> seq,double each,double cents){Audio a;size_t n=size_t(each*a.rate);for(auto& notes:seq)for(size_t i=0;i<n;i++){double v=0;for(int m:notes)for(int h=1;h<=4;h++)v+=.12/h*std::sin(6.283185307179586*440*std::exp2((m-69+cents/100.)/12.)*h*i/a.rate);a.l.push_back(float(v));a.r.push_back(float(v));}return a;};
 // G minor: Gm Cm D Gm, C major: C F G C (bass + triad)
 auto gm=chordAudio({{43,55,58,62},{48,60,63,67},{50,62,66,69},{43,55,58,62}},1.5,0);
 auto k=estimateKey(chromaOf(gm));std::cout<<"Key "<<keyName(k.tonic,k.minor)<<" conf "<<k.confidence<<"\n";check(k.tonic==7&&k.minor,"G minor cadence key");
 auto cm=chordAudio({{48,60,64,67},{41,57,60,65},{43,55,59,62},{48,60,64,67}},1.5,0);
 auto k2=estimateKey(chromaOf(cm));std::cout<<"Key "<<keyName(k2.tonic,k2.minor)<<" conf "<<k2.confidence<<"\n";check(k2.tonic==0&&!k2.minor,"C major cadence key");
 auto eb=chordAudio({{39,51,55,58}},3,0);auto ch=estimateChord(chromaOf(eb));std::cout<<"Chord "<<chordName({ch.root,ch.quality})<<"\n";check(ch.root==3&&ch.quality==Quality::Major,"Eb major chord");
 auto sharp=chordAudio({{43,55,58,62}},3,22);auto tu=estimateTuning(sharp);std::cout<<"Tuning "<<tu.cents<<" conf "<<tu.confidence<<"\n";check(std::abs(tu.cents-22)<4&&tu.confidence>.5,"tuning +22 cents");
 auto pr=parseProgression("i VI III VII",7,true);check(pr.size()==4&&chordName(pr[0].chord)=="Gm"&&chordName(pr[1].chord)=="Eb"&&chordName(pr[2].chord)=="Bb"&&chordName(pr[3].chord)=="F","i VI III VII in G minor");
 auto pr2=parseProgression("Gm:4, Es:2 Hm7 Fsus4",0,false);check(pr2.size()==4&&pr2[0].seconds==4&&pr2[1].chord.root==3&&chordName(pr2[2].chord)=="Hm7"&&chordName(pr2[3].chord)=="Fsus4","chord names with seconds");
 bool threw=false;try{parseProgression("Xq");}catch(const std::exception&){threw=true;}check(threw,"bad chord rejected");
 PadSettings ps;ps.progression=parseProgression("Gm Eb");ps.seconds=8;ps.gainDb=-12;ps.preset=PadPreset::Warm;
 auto pad2=renderPad(ps);check(pad2.mix.size()==size_t(8*48000)&&!pad2.base.empty()&&!pad2.chord.empty()&&!pad2.shimmer.empty(),"pad length and stems");
 double peak=0,err=0;for(size_t i=0;i<pad2.mix.size();i++){peak=std::max({peak,double(std::abs(pad2.mix.l[i])),double(std::abs(pad2.mix.r[i]))});err=std::max(err,double(std::abs(pad2.mix.l[i]-pad2.base.l[i]-pad2.chord.l[i]-pad2.shimmer.l[i])));}
 check(std::abs(20*std::log10(peak)+12)<.2,"pad peak at -12 dBFS");check(err<1e-5,"stems add up to the mix");
 PadSettings one;one.progression=parseProgression("Gm");one.seconds=6;one.tuningCents=30;auto pg=renderPad(one).mix;
 auto mg=measure(pg);std::cout<<"Pad measure: key "<<keyName(mg.key.tonic,mg.key.minor)<<" chord "<<chordName({mg.chord.root,mg.chord.quality})<<" tuning "<<mg.tuning.cents<<"\n";
 check(mg.chord.root==7&&mg.chord.quality==Quality::Minor,"generated Gm pad measures as Gm");check(std::abs(mg.tuning.cents-30)<6,"pad follows tuning");
 for(auto pre:{PadPreset::Airy,PadPreset::Choir,PadPreset::Shimmer,PadPreset::Drone,PadPreset::Glass}){PadSettings q=one;q.preset=pre;q.tuningCents=0;auto r=renderPad(q).mix;for(auto v:r.l)if(!std::isfinite(v)||std::abs(v)>1)throw std::runtime_error("pad preset invalid");}
 check(true,"all pad presets finite");
 Audio silence;silence.l.assign(48000,0.f);silence.r=silence.l;check(measure(silence).key.tonic<0,"silence has no key");
}
{ // dense mix: saw-like chords, bass, loud drums; and key over time
 auto saw=[](std::vector<std::vector<int>> seq,double each,int reps){Audio a;size_t n=size_t(each*a.rate);std::mt19937 rng(3);std::uniform_real_distribution<float> nz(-1,1);size_t total=n*seq.size()*reps;a.l.resize(total);a.r.resize(total);
  for(size_t i=0;i<total;i++){auto& notes=seq[(i/n)%seq.size()];double v=0;for(int m:notes){double f=440*std::exp2((m-69)/12.);for(int h=1;h<=12;h++)v+=.07/h*std::sin(6.283185307179586*f*h*i/a.rate+h);}
   double tb=std::fmod(i/a.rate,.5);double kick=.9*std::exp(-tb*18)*std::sin(6.283185307179586*55*tb*(1-tb));double snare=(std::fmod(i/a.rate+.25,.5)<.12)?.5*nz(rng)*std::exp(-std::fmod(i/a.rate+.25,.5)*25):0;double hat=.15*nz(rng)*std::exp(-std::fmod(i/a.rate,.125)*60);
   a.l[i]=a.r[i]=float(.4*(v+kick+snare+hat));}return a;};
 auto dense=saw({{43,55,58,62},{48,60,63,67},{50,62,66,69},{43,55,58,62}},2,2); // Gm Cm D Gm with drums
 auto kd=estimateKey(chromaOf(dense));std::cout<<"Dense key "<<keyName(kd.tonic,kd.minor)<<" conf "<<kd.confidence<<"\n";check(kd.tonic==7&&kd.minor,"dense mix with drums: G minor");
 auto first=saw({{48,60,64,67},{41,57,60,65},{43,55,59,62},{48,60,64,67}},2,2),second=saw({{42,54,57,61},{47,59,62,66},{49,61,65,68},{42,54,57,61}},2,2); // C major, then F# minor
 Audio both=first;both.l.insert(both.l.end(),second.l.begin(),second.l.end());both.r.insert(both.r.end(),second.r.begin(),second.r.end());
 auto segs=trackKeys(both);for(auto& g:segs)std::cout<<"  "<<g.start<<"-"<<g.end<<" "<<keyName(g.tonic,g.minor)<<" "<<g.confidence<<"\n";
 check(segs.size()==2&&segs[0].tonic==0&&!segs[0].minor&&segs[1].tonic==6&&segs[1].minor&&std::abs(segs[0].end-16)<3,"key change C major -> F# minor at 16 s");
 auto steady=trackKeys(dense);check(steady.size()==1,"no key change in a steady piece");
}
if(argc>1){writeWav(tr,std::string(argv[1])+"/G-minor-transition.wav");writeWav(pad,std::string(argv[1])+"/G-minor-pad.wav");writeWav(b,std::string(argv[1])+"/C-to-G-test.wav");writeWav(a,std::string(argv[1])+"/C-original-test.wav");} }
