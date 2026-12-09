#include "Dsp.h"
#include "ContextCapture.h"
#include <cmath>
#include <iostream>
#include <random>
#include <stdexcept>
using namespace lz;
double midi_of(double f){return 69+12*std::log2(f/440);}
void check(bool pass,const char* s){std::cout<<(pass?"PASS ":"FAIL ")<<s<<'\n';if(!pass)throw std::runtime_error(s);}
Audio sine(double f,double dur=1.5){Audio a;for(int i=0;i<int(a.rate*dur);i++){float v=.5f*std::sin(6.283185307179586*f*i/a.rate);a.l.push_back(v);a.r.push_back(v);}return a;}
int main(int argc,char** argv){auto a=sine(261.625565);auto p=endPitch(a);std::cout<<p.hz<<" Hz confidence "<<p.confidence<<"\n";check(p.tonal()&&std::abs(p.hz-261.625565)<1,"C4 detection");auto sem=correction(p,7);check(std::abs(sem+5)<.05,"C to G, nearest octave");auto b=shift(a,sem);auto q=endPitch(b);std::cout<<"Shifted: "<<q.hz<<" Hz\n";check(b.size()==a.size(),"same duration");check(q.tonal()&&std::abs(q.hz-195.9977)<2,"pitch shifted to G3");auto noise=sine(100);std::mt19937 rng(1);std::uniform_real_distribution<float>d(-.5,.5);for(size_t i=0;i<noise.size();i++)noise.l[i]=noise.r[i]=d(rng);check(!endPitch(noise).tonal(),"white noise rejected");auto sweep=sine(110,2);double phase=0;for(size_t i=0;i<sweep.size();i++){double f=110*std::exp2(double(i)/(sweep.size()-1));phase+=6.283185307179586*f/sweep.rate;sweep.l[i]=sweep.r[i]=float(.5*std::sin(phase));}auto end=endPitch(sweep);std::cout<<"Sweep end estimate "<<end.hz<<" Hz\n";check(end.tonal()&&std::abs(end.hz-220)<5,"rising glissando end detection");Settings s;s.mode=Mode::Pad;s.root=7;s.chord=1;s.padSeconds=4;auto pad=generate(s);auto r=padRoot(pad);std::cout<<"Pad root "<<r.note<<" confidence "<<r.confidence<<"\n";check(r.note==7,"G minor synthesized pad root");s.mode=Mode::Transition;s.duration=3;s.blend=.7;auto tr=render(s);check(tr.size()==size_t((3+4-.7)*48000),"crossfade duration");for(float x:tr.l)if(!std::isfinite(x)||std::abs(x)>1)throw std::runtime_error("invalid sample");check(true,"finite, no clipping");s.mode=Mode::Riser;auto rise=generate(s);check(rise.size()==144000,"riser duration");auto tuned=render(Settings{Mode::Tune,7},a);check(tuned.size()==a.size(),"import tuning duration");auto before=analyzeContext(sine(261.625565)),after=analyzeContext(sine(195.9977));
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
if(argc>1){writeWav(tr,std::string(argv[1])+"/G-minor-transition.wav");writeWav(pad,std::string(argv[1])+"/G-minor-pad.wav");writeWav(b,std::string(argv[1])+"/C-to-G-test.wav");writeWav(a,std::string(argv[1])+"/C-original-test.wav");} }
