#include "Dsp.h"
#include "ContextCapture.h"
#include <cmath>
#include <iostream>
#include <random>
#include <stdexcept>
using namespace lz;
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
if(argc>1){writeWav(tr,std::string(argv[1])+"/G-minor-transition.wav");writeWav(pad,std::string(argv[1])+"/G-minor-pad.wav");writeWav(b,std::string(argv[1])+"/C-to-G-test.wav");writeWav(a,std::string(argv[1])+"/C-original-test.wav");} }
