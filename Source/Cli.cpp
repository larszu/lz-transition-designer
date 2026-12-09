#include "Dsp.h"
#include "Tonal.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace lz;
namespace {
uint32_t le(const unsigned char* b,int n){uint32_t v=0;for(int i=0;i<n;i++)v|=uint32_t(b[i])<<(8*i);return v;}
Audio readWav(const std::string& path){std::ifstream f(std::filesystem::u8path(path),std::ios::binary);unsigned char h[12]{};f.read((char*)h,12);if(!f||std::memcmp(h,"RIFF",4)||std::memcmp(h+8,"WAVE",4))throw std::runtime_error("Expected a little-endian RIFF WAV");uint32_t rate=0,channels=0,bits=0,format=0,bytes=0,align=0;std::streampos data=-1;unsigned char hdr[8];while(f.read((char*)hdr,8)){uint32_t n=le(hdr+4,4);auto st=f.tellg();if(!std::memcmp(hdr,"fmt ",4)){if(n<16||n>65536)throw std::runtime_error("Invalid WAV fmt");std::vector<unsigned char>b(n);f.read((char*)b.data(),n);if(!f)throw std::runtime_error("Incomplete WAV format");format=le(b.data(),2);channels=le(b.data()+2,2);rate=le(b.data()+4,4);align=le(b.data()+12,2);bits=le(b.data()+14,2);if(format==65534&&n>=40)format=le(b.data()+24,2);}else if(!std::memcmp(hdr,"data",4)){data=st;bytes=n;}f.seekg(st+std::streamoff(n)+std::streamoff(n&1));if(format&&data>=0)break;}if(!rate||rate<8000||rate>192000||channels<1||channels>2||data<0||!align||align!=channels*(bits/8)||!((format==1&&(bits==16||bits==24||bits==32))||(format==3&&bits==32)))throw std::runtime_error("WAV must be mono/stereo PCM 16/24/32-bit or float32, 8-192 kHz");size_t n=bytes/align;if(n==0||n>rate*300ull)throw std::runtime_error("WAV must be at most 300 seconds");Audio a;a.rate=rate;a.l.resize(n);a.r.resize(n);f.clear();f.seekg(data);unsigned char b[8];for(size_t i=0;i<n;i++){f.read((char*)b,align);if(!f)throw std::runtime_error("Truncated WAV data");for(uint32_t c=0;c<channels;c++){uint32_t u=le(b+c*(bits/8),bits/8);float x=0;if(format==3){std::memcpy(&x,&u,4);if(!std::isfinite(x))x=0;}else{int64_t signedValue=u;if(u&(1ull<<(bits-1)))signedValue-=1ull<<bits;x=float(signedValue/double(1ull<<(bits-1)));}(c?a.r:a.l)[i]=x;}if(channels==1)a.r[i]=a.l[i];}return a;}
int note(std::string s){const std::string names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};if(s=="H")return 11;if(s=="Bb"||s=="B-flat")return 10;for(int i=0;i<12;i++)if(s==names[i])return i;throw std::runtime_error("Root must be C, C#, D, ... G, ... B (German H)");}
void usage(){std::cout<<"LZ Transition Designer - offline WAV CLI\n  analyze input.wav\n  landing clip.wav [G]   (tone the clip lands on and the shift to the target, JSON)\n  measure clip.wav [G]   (measure only: landing tone, key, chord, tuning, tempo, level; JSON)\n  keys music.wav [--window 8] [--hop 2]   (key over time as segments; JSON)\n  pad --chords \"Gm Eb Bb F\" | --key G --minor  --seconds 12 [--preset warm|airy|choir|shimmer|drone|glass]\n      [--layers base,chord,shimmer] [--stems] [--cents 0] [--fade-in 2] [--fade-out 3] [--crossfade 1.5]\n      [--gain -14] [--movement .5] [--octave 3] [--seed 1] [--cuts 4.2,8.0] --out pad.wav   (JSON)\n  retune in.wav semitones out.wav [--varispeed] [--fps 25]\n  auto --before a.wav --after b.wav --type riser [--duration 3] [--pad] [--snap] [--seed 42] [--fx sample.wav] --out fx.wav   (prints JSON)\n  tune input.wav G output.wav\n  transition fx.wav pad.wav output.wav\n  generate riser|swoosh|pad|transition G minor|major|root seconds output.wav\n";}
const char* modeNames[]={"tune","riser","swoosh","pad","transition","downer","impact","subdrop","swell","braam","reverse"};
Mode modeFrom(const std::string& m){for(int i=1;i<11;i++)if(m==modeNames[i])return Mode(i);throw std::runtime_error("Unknown type: "+m);}
std::string esc(const std::string& x){std::string o;for(char c:x){if(c=='"'||c=='\\')o+='\\';o+=c;}return o;}
std::string ctxJson(const ContextAnalysis& c){std::ostringstream o;o<<"{\"root\":"<<c.root<<",\"chord\":"<<c.chord<<",\"confidence\":"<<c.confidence<<",\"rms\":"<<c.rms<<",\"brightness\":"<<c.brightness<<",\"bpm\":"<<c.bpm<<",\"bpmConfidence\":"<<c.bpmConfidence<<"}";return o.str();}

std::string num(double v){std::ostringstream o;o<<v;std::string s=o.str();return s=="nan"||s=="inf"||s=="-inf"?"0":s;}
std::string segJson(const std::vector<KeySegment>& v){std::ostringstream o;o<<"[";for(size_t i=0;i<v.size();++i)o<<(i?",":"")<<"{\"start\":"<<num(v[i].start)<<",\"end\":"<<num(v[i].end)<<",\"tonic\":"<<v[i].tonic<<",\"minor\":"<<(v[i].minor?"true":"false")<<",\"name\":\""<<keyName(v[i].tonic,v[i].minor)<<"\",\"confidence\":"<<num(v[i].confidence)<<"}";o<<"]";return o.str();}
int runMeasure(const std::string& path,int target){
 auto a=readWav(path);auto m=measure(a);std::ostringstream o;
 o<<"{\"ok\":true,\"seconds\":"<<num(m.seconds)<<",\"rmsDb\":"<<num(m.rmsDb)<<",\"peakDb\":"<<num(m.peakDb)<<",\"brightness\":"<<num(m.brightness)<<",\"tonalness\":"<<num(m.tonalness);
 o<<",\"landing\":";if(m.landing.hz>0)o<<"{\"note\":\""<<noteName(m.landing.midi)<<"\",\"hz\":"<<num(m.landing.hz)<<",\"cents\":"<<num(m.landingCents)<<",\"confidence\":"<<num(m.landing.confidence)<<",\"shift\":"<<num(std::remainder(double(target)-m.landing.midi,12.))<<"}";else o<<"null";
 o<<",\"tuning\":{\"cents\":"<<num(m.tuning.cents)<<",\"confidence\":"<<num(m.tuning.confidence)<<"}";
 o<<",\"key\":";if(m.key.tonic>=0){o<<"{\"tonic\":"<<m.key.tonic<<",\"minor\":"<<(m.key.minor?"true":"false")<<",\"name\":\""<<keyName(m.key.tonic,m.key.minor)<<"\",\"confidence\":"<<num(m.key.confidence)<<",\"reliable\":"<<(m.key.reliable()?"true":"false")<<",\"candidates\":[";for(size_t i=0;i<3&&i<m.key.ranked.size();++i)o<<(i?",":"")<<"{\"name\":\""<<keyName(m.key.ranked[i].tonic,m.key.ranked[i].minor)<<"\",\"score\":"<<num(m.key.ranked[i].score)<<"}";o<<"]}";}else o<<"null";
 o<<",\"chord\":";if(m.chord.root>=0)o<<"{\"name\":\""<<chordName({m.chord.root,m.chord.quality})<<"\",\"root\":"<<m.chord.root<<",\"confidence\":"<<num(m.chord.confidence)<<"}";else o<<"null";
 o<<",\"bpm\":"<<num(m.bpmConfidence>=.4?m.bpm:0)<<",\"bpmConfidence\":"<<num(m.bpmConfidence);
 if(m.seconds>=20)o<<",\"segments\":"<<segJson(trackKeys(a,m.tuning.confidence>=.3?m.tuning.cents:0));
 o<<"}";
 std::cout<<o.str()<<"\n";return 0;}
int runPad(int argc,char** argv){
 PadSettings p;std::string chords,out,layers="base,chord,shimmer",cuts;int key=-1;bool minor=false,stems=false;
 for(int i=2;i<argc;i++){std::string a=argv[i];auto next=[&]()->std::string{if(i+1>=argc)throw std::runtime_error("Missing value for "+a);return argv[++i];};
  if(a=="--chords")chords=next();else if(a=="--key")key=parseNote(next());else if(a=="--minor")minor=true;else if(a=="--major")minor=false;
  else if(a=="--seconds")p.seconds=std::stod(next());else if(a=="--preset")p.preset=padPresetFrom(next());else if(a=="--layers")layers=next();
  else if(a=="--stems")stems=true;else if(a=="--cents")p.tuningCents=std::stod(next());else if(a=="--fade-in")p.fadeIn=std::stod(next());
  else if(a=="--fade-out")p.fadeOut=std::stod(next());else if(a=="--crossfade")p.crossfade=std::stod(next());else if(a=="--gain")p.gainDb=std::stod(next());
  else if(a=="--movement")p.movement=std::clamp(std::stod(next()),0.,1.);else if(a=="--octave")p.octave=std::clamp(std::stoi(next()),1,5);
  else if(a=="--seed")p.seed=unsigned(std::stoul(next()));else if(a=="--cuts")cuts=next();else if(a=="--out")out=next();else throw std::runtime_error("Unknown option "+a);}
 if(out.empty())throw std::runtime_error("--out is required");
 if(!chords.empty())p.progression=parseProgression(chords,key<0?0:key,minor);
 else if(key>=0)p.progression={{Chord{key,minor?Quality::Minor:Quality::Major},0}};
 else throw std::runtime_error("--chords or --key is required");
 if(!cuts.empty()){ // chord changes on given times (seconds from pad start); chords repeat if there are more sections
  std::vector<double> t{0};std::string c;std::istringstream in(cuts);while(std::getline(in,c,','))if(!c.empty())t.push_back(std::stod(c));t.push_back(p.seconds);
  std::vector<ChordSpan> seq;for(size_t i=0;i+1<t.size();++i)if(t[i+1]>t[i])seq.push_back({p.progression[i%p.progression.size()].chord,t[i+1]-t[i]});p.progression=seq;}
 p.layers=0;std::string l;std::istringstream li(layers);while(std::getline(li,l,',')){if(l=="base"||l=="grund")p.layers|=LayerBase;else if(l=="chord"||l=="akkord")p.layers|=LayerChord;else if(l=="shimmer"||l=="glanz")p.layers|=LayerShimmer;else if(l=="all")p.layers|=LayerAll;else throw std::runtime_error("Unknown layer "+l);}
 if(!p.layers)throw std::runtime_error("No layer selected");
 auto r=renderPad(p);writeWav(r.mix,out);
 std::ostringstream o;o<<"{\"ok\":true,\"out\":\""<<esc(out)<<"\",\"seconds\":"<<num(r.mix.size()/r.mix.rate)<<",\"preset\":\""<<padPresetName(p.preset)<<"\",\"chords\":[";
 for(size_t i=0;i<p.progression.size();++i)o<<(i?",":"")<<"{\"name\":\""<<chordName(p.progression[i].chord)<<"\",\"seconds\":"<<num(p.progression[i].seconds)<<"}";o<<"]";
 if(stems){std::string base=out.size()>4&&out.substr(out.size()-4)==".wav"?out.substr(0,out.size()-4):out;o<<",\"stems\":{";bool first=true;
  for(auto pr:{std::make_pair("base",&r.base),std::make_pair("chord",&r.chord),std::make_pair("shimmer",&r.shimmer)}){if(pr.second->empty())continue;std::string f=base+"_"+pr.first+".wav";writeWav(*pr.second,f);o<<(first?"":",")<<"\""<<pr.first<<"\":\""<<esc(f)<<"\"";first=false;}o<<"}";}
 std::cout<<o.str()<<"}\n";return 0;}
int runKeys(int argc,char** argv){double window=8,hop=2;for(int i=3;i<argc;i++){std::string a=argv[i];if(a=="--window"&&i+1<argc)window=std::stod(argv[++i]);else if(a=="--hop"&&i+1<argc)hop=std::stod(argv[++i]);else throw std::runtime_error("Unknown option "+a);}
 auto a=readWav(argv[2]);auto t=estimateTuning(a);double cents=t.confidence>=.3?t.cents:0;
 std::cout<<"{\"ok\":true,\"seconds\":"<<num(a.size()/a.rate)<<",\"tuning\":"<<num(cents)<<",\"segments\":"<<segJson(trackKeys(a,cents,window,hop))<<"}\n";return 0;}
int runLanding(const std::string& path,int target){
 auto p=landingPitch(readWav(path));
 std::cout<<"{\"ok\":"<<(p.hz>0?"true":"false")<<",\"hz\":"<<p.hz<<",\"midi\":"<<p.midi<<",\"confidence\":"<<p.confidence;
 if(p.hz>0){double shift=std::remainder(double(target)-p.midi,12.);std::cout<<",\"note\":\""<<noteName(p.midi)<<"\",\"shift\":"<<shift;}
 std::cout<<"}\n";return p.hz>0?0:3;}
int runRetune(int argc,char** argv){ // retune in.wav semitones out.wav [--varispeed] [--fps 25]
 Audio a=readWav(argv[2]);double semi=std::stod(argv[3]),fps=0;bool tape=false;
 for(int i=5;i<argc;i++){std::string o=argv[i];if(o=="--varispeed")tape=true;else if(o=="--fps"&&i+1<argc)fps=std::stod(argv[++i]);else throw std::runtime_error("Unknown option "+o);}
 Audio o=tape?varispeed(a,semi,48000):shift(resample(a,48000),semi);
 if(fps>0){ // lead silence so the clip is whole frames long and its end stays exact
  double frames=std::ceil(o.size()/o.rate*fps-1e-9);size_t lead=size_t(std::llround(frames/fps*o.rate))-o.size();
  o.l.insert(o.l.begin(),lead,0.f);o.r.insert(o.r.begin(),lead,0.f);}
 for(auto* ch:{&o.l,&o.r})for(auto& v:*ch)v=std::clamp(v,-1.f,1.f);
 writeWav(o,argv[4]);std::cout<<"{\"ok\":true,\"seconds\":"<<double(o.size())/o.rate<<",\"sourceSeconds\":"<<double(a.size())/a.rate<<"}\n";return 0;}
int runAuto(int argc,char** argv){
 std::string before,after,out,fx,type="riser";double duration=3,fps=0;bool pad=false,snap=false;unsigned seed=42;
 for(int i=2;i<argc;i++){std::string a=argv[i];auto next=[&]()->std::string{if(i+1>=argc)throw std::runtime_error("Missing value for "+a);return argv[++i];};
  if(a=="--before")before=next();else if(a=="--after")after=next();else if(a=="--out")out=next();else if(a=="--fx")fx=next();
  else if(a=="--type")type=next();else if(a=="--duration")duration=std::stod(next());else if(a=="--fps")fps=std::stod(next());else if(a=="--seed")seed=unsigned(std::stoul(next()));
  else if(a=="--pad")pad=true;else if(a=="--snap")snap=true;else throw std::runtime_error("Unknown option "+a);}
 if(out.empty())throw std::runtime_error("--out is required");
 if(!std::isfinite(duration)||duration<.25||duration>30)throw std::runtime_error("Duration must be 0.25-30 s");
 ContextAnalysis b,a;if(!before.empty())b=analyzeContext(readWav(before));if(!after.empty())a=analyzeContext(readWav(after));
 Settings s;s.duration=duration;s.padSeconds=std::max(4.,duration*2);s.seed=seed;s.snapBeats=snap;
 Mode t=modeFrom(type);if(pad&&t!=Mode::Pad){s.mode=Mode::Transition;s.transitionType=t;}else s.mode=t;
 s=matchContext(s,b,a);
 Audio source;if(!fx.empty()){source=readWav(fx);if(s.mode!=Mode::Transition){s.transitionType=s.mode==Mode::Pad?Mode::Riser:s.mode;s.mode=Mode::Tune;}}
 Audio r=render(s,source);if(r.empty())throw std::runtime_error("Render produced no audio");
 double hit=hitOffset(s.mode==Mode::Tune?Settings{s.transitionType}:s,double(r.size())/r.rate,source.empty()?0:double(source.size())/source.rate);
 long long hitFrames=0;
 if(fps>0){ // Prepend silence so the hit falls exactly on a frame boundary of the timeline.
  hitFrames=(long long)std::ceil(hit*fps-1e-9);size_t lead=size_t(std::llround((hitFrames/fps-hit)*r.rate));
  r.l.insert(r.l.begin(),lead,0.f);r.r.insert(r.r.begin(),lead,0.f);hit+=double(lead)/r.rate;}
 writeWav(r,out);double secs=double(r.size())/r.rate;
 std::cout<<"{\"ok\":true,\"out\":\""<<out<<"\",\"seconds\":"<<secs<<",\"hit\":"<<hit<<",\"hitFrames\":"<<hitFrames<<",\"root\":"<<s.root<<",\"chord\":"<<s.chord<<",\"startRoot\":"<<s.startRoot
  <<",\"duration\":"<<s.duration<<",\"gain\":"<<s.gain<<",\"before\":"<<ctxJson(b)<<",\"after\":"<<ctxJson(a)<<"}\n";
 return 0;}
}
int main(int argc,char** argv){try{if(argc<2){usage();return 1;}std::string cmd=argv[1];if(cmd=="auto")return runAuto(argc,argv);if(cmd=="pad")return runPad(argc,argv);if(cmd=="keys"&&argc>=3)return runKeys(argc,argv);if(cmd=="measure"&&(argc==3||argc==4))return runMeasure(argv[2],argc==4?parseNote(argv[3]):7);if(cmd=="retune"&&argc>=5)return runRetune(argc,argv);if(cmd=="landing"&&(argc==3||argc==4))return runLanding(argv[2],argc==4?note(argv[3]):7);Settings s;if(cmd=="analyze"&&argc==3){auto a=readWav(argv[2]);auto p=endPitch(a);auto r=padRoot(a);if(p.tonal())std::cout<<"End: "<<noteName(p.midi)<<" / "<<p.hz<<" Hz / confidence "<<p.confidence<<"\n";else std::cout<<"No reliable tonal end\n";if(r.note>=0&&r.confidence>=.12)std::cout<<"Pad root candidate: "<<noteName(60+r.note)<<" / margin "<<r.confidence<<"\n";else std::cout<<"Pad root uncertain\n";return 0;}if(cmd=="tune"&&argc==5){auto a=readWav(argv[2]);s.mode=Mode::Tune;s.root=note(argv[3]);s.gain=1;auto p=endPitch(a);if(p.tonal())std::cout<<"Detected "<<noteName(p.midi)<<"; shift "<<correction(p,s.root)<<" semitones\n";else std::cout<<"No reliable tonal end: not pitch shifted\n";writeWav(render(s,a),argv[4]);return 0;}if(cmd=="transition"&&argc==5){auto a=readWav(argv[2]),b=readWav(argv[3]);auto r=padRoot(b);if(r.note<0||r.confidence<.12)throw std::runtime_error("Pad root uncertain: no automatic match applied");s.root=r.note;s.mode=Mode::Transition;std::cout<<"Pad root candidate: "<<noteName(60+r.note)<<"\n";writeWav(render(s,a,b),argv[4]);return 0;}if(cmd=="generate"&&argc==7){std::string mode=argv[2],chord=argv[4];if(mode=="riser")s.mode=Mode::Riser;else if(mode=="swoosh")s.mode=Mode::Swoosh;else if(mode=="pad")s.mode=Mode::Pad;else if(mode=="transition")s.mode=Mode::Transition;else throw std::runtime_error("Unknown generator mode");s.root=note(argv[3]);if(chord=="minor")s.chord=1;else if(chord=="major")s.chord=2;else if(chord=="root")s.chord=0;else throw std::runtime_error("Unknown chord");s.duration=s.padSeconds=std::stod(argv[5]);if(!std::isfinite(s.duration)||s.duration<.25||s.duration>60)throw std::runtime_error("Duration must be 0.25-60 s");writeWav(render(s),argv[6]);return 0;}usage();return 1;}catch(const std::exception& e){std::cerr<<"Error: "<<e.what()<<"\n";std::cout<<"{\"ok\":false}\n";return 2;}}
