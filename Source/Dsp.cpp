#include "Dsp.h"
#include "Tonal.h"
#include "signalsmith-stretch.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <fstream>
#include <filesystem>
#include <numeric>
#include <random>
#include <stdexcept>
namespace lz {
double Sweep::phase(double time) const {
 if(peak==.5 && attack==.5 && release==.5)return time;
 const double mid=std::clamp(peak,.08,.92);
 const bool first=time<mid;
 const double x=first?time/mid:(time-mid)/(1-mid);
 // A rational curve maps the two draggable shoulder positions to 25% / 75%.
 const double k=std::clamp(first?attack:release,.1,.9);
 const double progress=x*(1-k)/(x*(1-k)+(1-x)*k);
 return (first?0.:.5)+.5*progress;
}

namespace {
constexpr double pi=3.14159265358979323846;
using C=std::complex<double>;
int pc(int n){return (n%12+12)%12;}
double midi(double f){return 69+12*std::log2(f/440);}
double hz(double n){return 440*std::exp2((n-69)/12);}
double smooth(double x){x=std::clamp(x,0.,1.);return x*x*(3-2*x);}
float at(const std::vector<float>& a,long long i){return i>=0 && (size_t)i<a.size()?a[(size_t)i]:0;}
void fft(std::vector<C>& a,bool inv=false){size_t n=a.size(); for(size_t i=1,j=0;i<n;++i){size_t b=n>>1;for(;j&b;b>>=1)j^=b;j^=b;if(i<j)std::swap(a[i],a[j]);}for(size_t m=2;m<=n;m*=2){C w=std::polar(1.,(inv?2:-2)*pi/m);for(size_t i=0;i<n;i+=m){C z=1;for(size_t j=0;j<m/2;++j){auto u=a[i+j],v=a[i+j+m/2]*z;a[i+j]=u+v;a[i+j+m/2]=u-v;z*=w;}}}if(inv)for(auto& x:a)x/=n;}
std::vector<float> monoDown(const Audio& a,int stride){std::vector<float> x(a.size()/stride);for(size_t i=0;i<x.size();++i){double v=0;for(int j=0;j<stride;j++){size_t k=i*stride+j;v+=(a.l[k]+(a.r.size()==a.size()?a.r[k]:a.l[k]))*.5;}x[i]=float(v/stride);}return x;}
Pitch yin(const std::vector<float>& x,size_t start,size_t n,double sr){Pitch p; if(start+n>x.size()||n<256)return p;double rms=0;for(size_t j=0;j<n;++j)rms+=x[start+j]*x[start+j];if(rms/n<1e-8)return p;int minLag=std::max(2,int(sr/1800)),maxLag=std::min(int(sr/45),int(n/2));if(maxLag<=minLag)return p;std::vector<double> d(maxLag+1,1.);double sum=0;for(int t=1;t<=maxLag;t++){double z=0;for(size_t i=0;i<n-maxLag;i++){double v=x[start+i]-x[start+i+t];z+=v*v;}sum+=z;d[t]=sum>1e-12?z*t/sum:1.;}int best=0;for(int t=minLag;t<maxLag;t++){if(d[t]<.20){while(t+1<=maxLag&&d[t+1]<d[t])++t;best=t;break;}}if(!best){best=int(std::min_element(d.begin()+minLag,d.end())-d.begin());}p.confidence=std::clamp(1-d[best],0.,1.);if(p.confidence<.72)return p;double lag=best;if(best>minLag&&best<maxLag){double a=d[best-1],b=d[best],c=d[best+1],den=a-2*b+c;if(std::abs(den)>1e-12)lag+=std::clamp(.5*(a-c)/den,-.5,.5);}p.hz=sr/lag;p.midi=midi(p.hz);return p;}
float sample(const std::vector<float>& x,double t,double cutoff=1.){ // short windowed-sinc interpolation
 if(x.empty())return 0;long long k=(long long)std::floor(t);double v=0,w=0;for(int i=-7;i<=8;i++){double u=t-(k+i);if(std::abs(u)>=8)continue;double a=pi*u*cutoff;double s=(std::abs(a)<1e-10?1:std::sin(a)/a)*cutoff*(.5+.5*std::cos(pi*u/8));v+=s*at(x,k+i);w+=s;}return float(w? v/w:0);}
std::vector<float> stretchChannel(const std::vector<float>& input,double ratio){constexpr int N=2048,H=256;size_t len=input.size();std::vector<float> out(size_t(std::ceil((len+N*2)*ratio))+N+4),norm(out.size());std::vector<C> frame(N);std::vector<double> win(N),prev(N/2+1),ph(N/2+1);for(int i=0;i<N;i++)win[i]=.5-.5*std::cos(2*pi*i/N);long long last=0;for(size_t f=0;f*H<len+N;f++){long long inPos=(long long)(f*H)-N/2,op=llround(f*H*ratio);int hs=int(op-last);last=op;for(int i=0;i<N;i++)frame[i]=at(input,inPos+i)*win[i];fft(frame);for(int k=0;k<=N/2;k++){double a=std::arg(frame[k]);double expected=2*pi*k*H/N;double delta=std::remainder(a-prev[k]-expected,2*pi);if(!f)ph[k]=a;else ph[k]+=(expected+delta)*hs/H;prev[k]=a;frame[k]=std::polar(std::abs(frame[k]),ph[k]);if(k==0||k==N/2)frame[k]=C(frame[k].real(),0);else frame[N-k]=std::conj(frame[k]);}fft(frame,true);for(int i=0;i<N;i++){size_t j=size_t(op+i);if(j<out.size()){out[j]+=float(frame[i].real()*win[i]);norm[j]+=float(win[i]*win[i]);}}}for(size_t i=0;i<out.size();i++)out[i]=norm[i]>1e-6?out[i]/norm[i]:0;std::vector<float> result(len);for(size_t i=0;i<len;i++)result[i]=sample(out,N/2+i*ratio,std::min(1.,1/ratio));return result;}
void limit(Audio& a,double gain){double peak=0;for(auto v:a.l)peak=std::max(peak,std::abs(double(v)));for(auto v:a.r)peak=std::max(peak,std::abs(double(v)));double g=std::min(std::clamp(gain,0.,1.5),peak>0?.97/peak:1.5);for(auto& v:a.l)v=float(v*g);for(auto& v:a.r)v=float(v*g);}
Audio padVoice(const Settings& s,double sr){ // pads use the PADsynth engine of the pad generator
 PadSettings p;p.progression={{Chord{pc(s.root),s.chord==0?Quality::Power:s.chord==2?Quality::Major:Quality::Minor},0}};
 p.seconds=std::clamp(s.padSeconds,.5,60.);p.fadeIn=std::min(.8,p.seconds/4);p.fadeOut=std::min(.8,p.seconds/4);p.octave=s.octave;p.seed=s.seed;p.gainDb=-3;
 return renderPad(p,sr).mix;}
Audio synth(const Settings& s,double sr){if(s.mode==Mode::Pad)return padVoice(s,sr);Audio a;a.rate=sr;double duration=s.mode==Mode::Pad?s.padSeconds:s.duration;size_t n=size_t(std::clamp(duration,.25,60.)*sr);a.l.resize(n);a.r.resize(n);double root=hz((s.octave+1)*12+pc(s.root));std::mt19937 rng(s.seed);std::uniform_real_distribution<double> rnd(-1,1);double phase=0,phase2=0,lp[2]={},lpSlow[2]={};std::array<double,5> notes={0.,s.chord==2?4.:3.,7.,12.,19.};int count=s.chord==0?1:5;for(size_t i=0;i<n;i++){double t=i/sr,u=s.sweep.phase(double(i)/std::max<size_t>(1,n-1)),env=0;double cut=0; if(s.mode==Mode::Pad){env=smooth(t/.8)*smooth((duration-t)/.8);cut=1300;}else if(s.mode==Mode::Riser){env=std::pow(u,1.6)*smooth((1-u)/.022);cut=180+9500*std::pow(u,2.4);}else{env=std::pow(std::sin(pi*u),1.25);cut=250+8500*std::pow(std::sin(pi*u),1.6);}// The generated riser begins on the previous musical root and lands on the next.
 double startSemi=s.startRoot<0?-24.:-24.+std::remainder(double(pc(s.startRoot)-pc(s.root)),12.);
 double glide=0;
 switch(s.mode){
 case Mode::Riser: glide=startSemi*(1-u)/12.;break;
 case Mode::Swoosh: glide=1.5-3*u;break;
 case Mode::Downer: env=std::pow(1-u,1.6)*smooth(u/.015);cut=180+8500*std::pow(1-u,2);glide=2*(1-u);break;
 case Mode::Impact: env=smooth(u/.008)*std::exp(-8*u);cut=250+6000*std::exp(-9*u);glide=.8*std::exp(-10*u);break;
 case Mode::SubDrop: env=smooth(u/.01)*std::pow(1-u,2);cut=170;glide=-2-2*u;break;
 case Mode::Swell: env=std::pow(std::sin(pi*u),2);cut=500+2500*std::sin(pi*u);glide=.25*std::sin(pi*u);break;
 case Mode::Braam: env=smooth(u/.07)*std::pow(1-u,.8);cut=700+1600*std::pow(1-u,2);glide=-1;break;
 case Mode::ReverseImpact: env=std::exp(-9*(1-u))*smooth((1-u)/.008);cut=250+7000*std::pow(u,3);glide=-1.5*(1-u);break;
 default:break;
 }
 // The vertical handle changes spectral brightness and pitch excursion.
 const double colour=std::clamp(s.sweep.colour,0.,1.)-.5;
 cut=std::min(sr*.45,cut*std::exp2(colour*3));
 if(s.mode==Mode::Swoosh)glide*=std::exp2(colour*2);
 double f=root*std::exp2(glide);phase+=2*pi*f/sr;phase2+=2*pi*f*1.003/sr;for(int c=0;c<2;c++){double x=rnd(rng);lp[c]+=(1-std::exp(-2*pi*cut/sr))*(x-lp[c]);lpSlow[c]+=.025*(x-lpSlow[c]);double noise=lp[c]-.75*lpSlow[c];double tonal=0;if(s.mode==Mode::Pad){for(int j=0;j<count;j++){double fj=root*std::exp2(notes[j]/12.);double dt=c==0?.9985:1.0015;double p=2*pi*fj*t*dt+j*1.1;double mod=.74+.26*std::sin(2*pi*(.10+j*.047)*t+c*.8+j);tonal+=mod*(std::sin(p)+.24*std::sin(2*p+.6)+.08*std::sin(3*p))/std::sqrt(double(count));}tonal*=.32;}else tonal=.56*std::sin(c?phase2:phase)+.17*std::sin(2*phase+c*.2);if(s.mode==Mode::SubDrop)tonal=.82*std::sin(c?phase2:phase);
 else if(s.mode==Mode::Braam)tonal=.44*std::sin(phase)+.27*std::sin(2*phase)+.14*std::sin(3*phase)+.08*std::sin(5*phase);
 double tone=s.mode==Mode::Swoosh?s.tone*.14:s.tone;
 if(s.mode==Mode::SubDrop)noise*=.03;float val=float(env*(tone*tonal+s.air*noise*(s.mode==Mode::Pad?.06:.75)));(c?a.r:a.l)[i]=val;}}return a;}
}
Pitch endPitch(const Audio& a){if(a.empty()||a.rate<8000)return {};int stride=std::max(1,int(a.rate/12000));auto x=monoDown(a,stride);double sr=a.rate/stride;size_t n=std::min(x.size(),size_t(sr*.085));if(n<256)return {};size_t step=std::max<size_t>(1,size_t(sr*.015));double peak=0;for(auto v:x)peak=std::max(peak,std::abs(double(v)));if(peak<1e-5)return {};size_t earliest=x.size()>n?size_t((x.size()-n)*.60):0;for(size_t st=x.size()-n;;){double e=0;for(size_t j=0;j<n;j++)e+=x[st+j]*x[st+j];if(std::sqrt(e/n)>peak*.035){auto p=yin(x,st,n,sr);if(p.tonal()){
    // YIN measures inside a window, not at its final sample. For consistent
    // glissandi, extrapolate a short, bounded distance to the audible end.
    if(st>=2*step){auto prev=yin(x,st-step,n,sr),prev2=yin(x,st-2*step,n,sr);if(prev.tonal()&&prev2.tonal()){
      double d1=p.midi-prev.midi,d2=prev.midi-prev2.midi;
      if(d1*d2>0&&std::abs(d1-d2)<.15&&std::abs(d1)>.015&&std::abs(d1)<.45){
        double ahead=std::min(double(n)*.55, sr*.045);
        p.midi+=std::clamp((d1+d2)*.5*ahead/step,-.8,.8);p.hz=hz(p.midi);
      }
    }}return p;}}if(st<earliest+step)break;st-=step;}return {};}
Pitch landingPitch(const Audio& a){
 Pitch p;if(a.empty()||a.rate<8000)return p;auto x=monoDown(a,1);
 const size_t win=size_t(a.rate*.5);if(x.size()<win/2)return p;
 auto rmsAt=[&](size_t end){size_t st=end>win?end-win:0;double e=0;for(size_t i=st;i<end;++i)e+=double(x[i])*x[i];return std::sqrt(e/std::max<size_t>(1,end-st));};
 double loud=0;for(size_t e=std::min(win,x.size());e<=x.size();e+=win/4)loud=std::max(loud,rmsAt(e));loud=std::max(loud,rmsAt(x.size()));
 if(loud<1e-4)return p;
 size_t end=x.size();while(end>win&&rmsAt(end)<loud*.1)end-=win/4;
 size_t st=end>win?end-win:0,n=end-st;size_t N=1;while(N<n*32)N<<=1; // fine frequency grid
 std::vector<C> f(N);for(size_t i=0;i<n;++i)f[i]=x[st+i]*(.5-.5*std::cos(2*pi*i/(n-1)));fft(f);
 size_t lo=size_t(30.*N/a.rate),hi=size_t(1000.*N/a.rate);std::vector<double> mag;double best=0;size_t bk=0;
 for(size_t k=lo;k<=hi;++k){double m=std::abs(f[k]);mag.push_back(m);if(m>best){best=m;bk=k;}}
 if(!bk)return p;std::nth_element(mag.begin(),mag.begin()+mag.size()/2,mag.end());double med=mag[mag.size()/2]+1e-12;
 double a0=std::abs(f[bk-1]),b0=best,c0=std::abs(f[bk+1]),den=a0-2*b0+c0;double kf=bk+(std::abs(den)>1e-12?std::clamp(.5*(a0-c0)/den,-.5,.5):0.);
 p.hz=kf*a.rate/N;p.midi=midi(p.hz);p.confidence=std::clamp(1-med*8/best,0.,1.);
 if(p.confidence<.5){p.hz=0;}return p;
}
Root padRoot(const Audio& a){if(a.empty())return {};constexpr size_t N=8192;auto x=monoDown(a,1);std::array<double,12> score{},bass{};std::vector<C> f(N);size_t spans=std::min<size_t>(32,std::max<size_t>(1,x.size()/N));for(size_t q=0;q<spans;q++){size_t st=x.size()>N?(x.size()-N)*(q+1)/(spans+1):0;for(size_t i=0;i<N;i++)f[i]=at(x,st+i)*(.5-.5*std::cos(2*pi*i/N));fft(f);double max=0;for(size_t k=2;k<N/2;k++)max=std::max(max,std::abs(f[k]));if(max<1e-4)continue;for(size_t k=2;k<N/2-1;k++){double a0=std::abs(f[k-1]),b=std::abs(f[k]),c=std::abs(f[k+1]);if(b<a0||b<c||b<max*.055)continue;double den=a0-2*b+c;double kf=k+(std::abs(den)>1e-10?std::clamp(.5*(a0-c)/den,-.5,.5):0.);double freq=kf*a.rate/N;if(freq<45||freq>2200)continue;double m=midi(freq);int note=pc(int(std::lround(m)));double w=b/max;score[note]+=w;if(freq<320)bass[note]+=w*(1.5-freq/400);}}std::array<double,12> final{};for(int i=0;i<12;i++)final[i]=score[i]+2.5*bass[i]+.23*score[(i+7)%12]+.12*std::max(score[(i+3)%12],score[(i+4)%12]);auto b=std::max_element(final.begin(),final.end());if(*b<1e-8)return {};double second=0;for(int i=0;i<12;i++)if(i!=b-final.begin())second=std::max(second,final[i]);return {int(b-final.begin()),std::clamp((*b-second)/(*b),0.,1.)};}
ContextAnalysis analyzeContext(const Audio& a){
 ContextAnalysis out;if(a.empty()||a.rate<8000)return out;
 auto x=monoDown(a,1);if(x.empty())return out;
 double sum=0;for(float v:x)sum+=double(v)*v;out.rms=std::sqrt(sum/x.size());
 if(out.rms<.0005)return out;
 constexpr size_t N=8192;std::vector<C> f(N);std::array<double,12> chroma{};
 double totalFlat=0,totalBright=0,weight=0;
 size_t spans=std::min<size_t>(16,std::max<size_t>(1,x.size()/N));
 for(size_t q=0;q<spans;q++){
  size_t st=x.size()>N?(x.size()-N)*(q+1)/(spans+1):0;
  for(size_t i=0;i<N;i++)f[i]=at(x,st+i)*(.5-.5*std::cos(2*pi*i/N));fft(f);
  double energy=0,bright=0,logsum=0;size_t bins=0;
  for(size_t k=2;k<N/2;k++){
   double freq=k*a.rate/N,power=std::norm(f[k]);if(freq<45||freq>4000)continue;
   energy+=power; if(freq>1400)bright+=power; logsum+=std::log(power+1e-18);++bins;
  }
  if(energy<1e-8||!bins)continue;
  double flat=std::exp(logsum/bins)/(energy/bins+1e-18);
  totalFlat+=flat;totalBright+=bright/energy;++weight;
  for(size_t k=2;k<N/2-1;k++){
   double freq=k*a.rate/N;if(freq<45||freq>2200)continue;
   double v=std::abs(f[k]),l=std::abs(f[k-1]),r=std::abs(f[k+1]);if(v<l||v<r||v*v<energy*.004)continue;
   double den=l-2*v+r;double bin=k+(std::abs(den)>1e-10?std::clamp(.5*(l-r)/den,-.5,.5):0.);
   chroma[pc(int(std::lround(midi(bin*a.rate/N))))]+=v/std::sqrt(energy);
  }
 }
 if(!weight)return out;out.brightness=std::clamp(totalBright/weight,0.,1.);
 {auto t=estimateTempo(a);out.bpm=t.first;out.bpmConfidence=t.second;}
 auto guess=padRoot(a);double sumChroma=std::accumulate(chroma.begin(),chroma.end(),0.);
 if(guess.note<0||guess.confidence<.12||totalFlat/weight>.40||sumChroma<.1)return out;
 auto sorted=chroma;std::sort(sorted.begin(),sorted.end(),std::greater<double>());
 if((sorted[0]+sorted[1]+sorted[2])/sumChroma<.38)return out;
 out.root=guess.note;out.confidence=guess.confidence;
 double minor=chroma[pc(out.root+3)],major=chroma[pc(out.root+4)],base=std::max(chroma[out.root],sorted[0]*.5);
 if(std::max(minor,major)>base*.16&&std::abs(minor-major)>base*.08)out.chord=minor>major?1:2;
 return out;
}
std::pair<double,double> estimateTempo(const Audio& a){
 if(a.empty()||a.rate<8000)return {0,0};
 const size_t hop=size_t(std::lround(a.rate*.01)),win=hop*2; // 100 frames per second
 auto x=monoDown(a,1);if(x.size()<win*50)return {0,0};
 // Band-split onset strength: rectified log-energy rise in low and high bands.
 std::vector<double> onset;double lowPrev=0,highPrev=0,lp=0;
 std::vector<double> low(x.size()),high(x.size());double k=1-std::exp(-2*pi*200/a.rate);
 for(size_t i=0;i<x.size();++i){lp+=k*(x[i]-lp);low[i]=lp;high[i]=x[i]-lp;}
 for(size_t f=0;f+win<=x.size();f+=hop){double el=0,eh=0;for(size_t j=0;j<win;++j){el+=low[f+j]*low[f+j];eh+=high[f+j]*high[f+j];}
  el=std::log(1e-9+el/win);eh=std::log(1e-9+eh/win);
  onset.push_back(f?std::max(0.,el-lowPrev)+std::max(0.,eh-highPrev):0.);lowPrev=el;highPrev=eh;}
 double mean=std::accumulate(onset.begin(),onset.end(),0.)/onset.size();
 // Steady tones and drones have almost no energy rises: no pulse to follow.
 double peak=*std::max_element(onset.begin(),onset.end());if(mean<.03||peak<.5)return {0,0};
 for(auto& v:onset)v=std::max(0.,v-mean);
 double zero=0;for(auto v:onset)zero+=v*v;if(zero<1e-9)return {0,0};
 const double fps=a.rate/hop;int minLag=int(std::floor(fps*60/180)),maxLag=int(std::ceil(fps*60/70));
 if(size_t(maxLag*2)>=onset.size())return {0,0};
 auto ac=[&](int lag){double v=0;for(size_t i=lag;i<onset.size();++i)v+=onset[i]*onset[i-lag];return v/(onset.size()-lag);};
 std::vector<double> r(maxLag*2+2,0.);for(int l=minLag/2;l<=maxLag*2&&size_t(l)<onset.size()/2;++l)r[l]=ac(l);
 int best=0;double bestScore=0;
 for(int l=minLag;l<=maxLag;++l){double sc=r[l]+.5*r[std::min<int>(l*2,int(r.size())-1)]+.25*r[l/2];if(sc>bestScore){bestScore=sc;best=l;}}
 if(!best)return {0,0};
 double lag=best;if(best>minLag&&best<maxLag){double y0=r[best-1],y1=r[best],y2=r[best+1],den=y0-2*y1+y2;if(std::abs(den)>1e-12)lag+=std::clamp(.5*(y0-y2)/den,-.5,.5);}
 double conf=std::clamp(r[best]/(zero/onset.size()),0.,1.);
 return {60*fps/lag,conf};
}
double snapToBeats(double seconds,double bpm){
 if(bpm<=0)return seconds;double beat=60/bpm,best=seconds,err=1e9;
 for(int n:{1,2,4,8,16}){double d=n*beat;if(d<.25||d>30)continue;double e=std::abs(std::log(d/seconds));if(e<err){err=e;best=d;}}
 return best;
}
double hitOffset(const Settings& s,double d,double sourceSeconds){
 switch(s.mode){
 case Mode::Pad:case Mode::Impact:case Mode::SubDrop:case Mode::Braam:case Mode::Downer:return 0.;
 case Mode::Swoosh:case Mode::Swell:return d*(sourceSeconds>0?.5:std::clamp(s.sweep.peak,.08,.92));
 case Mode::Transition:{Settings fx=s;fx.mode=s.transitionType;
  if(fx.mode==Mode::Tune||fx.mode==Mode::Pad||fx.mode==Mode::Transition)fx.mode=Mode::Riser;
  double len=sourceSeconds>0?sourceSeconds:s.duration;return std::min(d,hitOffset(fx,len,sourceSeconds));}
 default:return d;
 }
}
Settings matchContext(Settings s,const ContextAnalysis& before,const ContextAnalysis& after){
 s.startRoot=before.tonal()?before.root:-1;
 // The FX leads into the cut, so the tempo of the music before it decides the length.
 const ContextAnalysis& pulse=before.rhythmic()?before:after;
 if(s.snapBeats&&pulse.rhythmic())s.duration=snapToBeats(s.duration,pulse.bpm);
 // Bright music gets more air; dark music gets more tone.
 double bright=std::max(before.brightness,after.brightness);
 if(bright>0){s.air=std::clamp(.25+bright*1.6,.2,.85);}
 if(after.tonal()){s.root=after.root;if(after.chord)s.chord=after.chord;}
 else if(before.tonal()){s.root=before.root;if(before.chord)s.chord=before.chord;}
 // Reference level informs the FX gain; never normalize silence into a loud effect.
 double level=std::max(before.rms,after.rms);
 if(level>.0005)s.gain=std::clamp(.30+1.5*level,.30,.90);
 return s;
}
double correction(const Pitch& p,int target){return p.tonal()?std::remainder(double(pc(target))-p.midi,12.):0.;}
std::string noteName(double m){static const char* names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};int n=int(std::lround(m));return std::string(names[pc(n)])+std::to_string(int(std::floor(n/12.))-1);}
Audio resample(const Audio& a,double rate){if(a.empty())return {rate,{},{}};if(std::abs(rate-a.rate)<.01)return a;Audio o;o.rate=rate;size_t n=size_t(std::llround(a.size()*rate/a.rate));o.l.resize(n);o.r.resize(n);double ratio=a.rate/rate;for(size_t i=0;i<n;i++){o.l[i]=sample(a.l,i*ratio,std::min(1.,1/ratio));o.r[i]=sample(a.r.empty()?a.l:a.r,i*ratio,std::min(1.,1/ratio));}return o;}
Audio varispeed(const Audio& a,double semi,double rate){Audio t=a;t.rate=a.rate*std::exp2(std::clamp(semi,-12.,12.)/12);return resample(t,rate);}
Audio shiftVocoder(const Audio& a,double semi){Audio o;o.rate=a.rate;double ratio=std::exp2(std::clamp(semi,-12.,12.)/12);o.l=stretchChannel(a.l,ratio);o.r=a.r.empty()?o.l:stretchChannel(a.r,ratio);return o;}
// Polyphonic pitch shift with Signalsmith Stretch (MIT): chords, pads and sub tones move together,
// the length stays exactly the same. Very short clips fall back to the phase vocoder.
Audio shift(const Audio& a,double semi){
 if(a.empty()||std::abs(semi)<.005)return a;
 semi=std::clamp(semi,-12.,12.);
 signalsmith::stretch::SignalsmithStretch<float> st;// 0.5 s blocks: within 5 cent down to 46 Hz (0.12 s: up to 42 cent off)
 st.configure(2,int(a.rate*.5),int(a.rate*.125));st.setTransposeSemitones(float(semi));
 const int n=int(a.size());
 if(n<st.outputSeekLength(1.f)+st.outputLatency())return shiftVocoder(a,semi);
 Audio o;o.rate=a.rate;o.l.assign(a.size(),0.f);o.r.assign(a.size(),0.f);
 const std::vector<float>& right=a.r.size()==a.size()?a.r:a.l;
 std::vector<const float*> in{a.l.data(),right.data()};std::vector<float*> out{o.l.data(),o.r.data()};
 if(!st.exact(in,n,out,n))return shiftVocoder(a,semi);
 return o;}
// Keep the dry duration and sync point, including for retuned samples.
// Short asymmetric reflections taper inside the clip instead of adding a tail.
static void finish(Audio& a, const Settings& s){
 const double wet=std::clamp(s.space,0.,1.), pan=std::clamp(s.motion,-1.,1.);
 if(wet>0 || pan!=0){
  const auto left=size_t(.037*a.rate), right=size_t(.053*a.rate);
  double lowL=0,lowR=0;
  for(size_t i=0;i<a.size();++i){
   const double u=double(i)/std::max<size_t>(1,a.size()-1);
   const double balance=pan*std::sin(pi*(u-.5));
   const double fade=wet*smooth((a.size()-1-i)/(.035*a.rate));
   lowL+=.38*((i>=left?a.r[i-left]:0)-lowL);
   lowR+=.38*((i>=right?a.l[i-right]:0)-lowR);
   a.l[i]=float(a.l[i]*std::sqrt(1-balance)+.56*fade*lowL);
   a.r[i]=float(a.r[i]*std::sqrt(1+balance)+.56*fade*lowR);
  }
 }
 limit(a,s.gain);
}

// Monitor only. The reference cut and the FX anchor share one sample clock.
Audio audition(const Audio& fx,double anchor,const Audio& before,const Audio& after){
 auto pre=resample(before,fx.rate),post=resample(after,fx.rate);
 auto cut=std::llround(anchor*fx.rate);
 auto start=std::min(0LL,cut-(long long)pre.size());
 auto end=std::max((long long)fx.size(),cut+(long long)post.size());
 Audio mix;
 mix.rate=fx.rate;
 mix.l.resize(size_t(end-start));
 mix.r.resize(mix.size());
 auto add=[&](const Audio& a,long long offset){
  for(size_t i=0;i<a.size();++i){
   size_t j=size_t(offset-start)+i;
   mix.l[j]+=a.l[i];
   mix.r[j]+=a.r.empty()?a.l[i]:a.r[i];
  }
 };
 add(pre,cut-(long long)pre.size());
 add(post,cut);
 add(fx,0);
 limit(mix,1);
 return mix;
}
Audio generate(const Settings& s,double rate){auto a=synth(s,rate);finish(a,s);return a;}
Audio render(const Settings& s,const Audio& source,const Audio& pad,double rate){if(s.mode==Mode::Tune){auto a=shift(resample(source,rate),correction(endPitch(source),s.root));finish(a,s);return a;}if(s.mode!=Mode::Transition)return generate(s,rate);Settings r=s;r.mode=s.transitionType; if(r.mode==Mode::Tune||r.mode==Mode::Pad||r.mode==Mode::Transition)r.mode=Mode::Riser;Audio a=source.empty()?synth(r,rate):shift(resample(source,rate),correction(endPitch(source),s.root));Settings p=s;p.mode=Mode::Pad;Audio b=pad.empty()?synth(p,rate):resample(pad,rate);if(a.empty()||b.empty())return a; // overlap transition with pad
 size_t overlap=std::min({a.size()/2,b.size()/2,size_t(std::max(0.,s.blend)*rate)});size_t start=a.size()-overlap;Audio o;o.rate=rate;o.l.resize(start+b.size());o.r.resize(o.l.size());for(size_t i=0;i<o.size();i++){double u=overlap?std::clamp(double(i)-start,0.,double(overlap))/overlap:1.;double ga=i<start?1:std::cos(pi*.5*u),gb=i<start?0:std::sin(pi*.5*u);size_t j=i>=start?i-start:0;for(int c=0;c<2;c++){auto& x=c?a.r:a.l;auto& y=c?b.r:b.l;auto& z=c?o.r:o.l;z[i]=float((i<x.size()?ga*x[i]:0)+(i>=start&&j<y.size()?gb*y[j]:0));}}finish(o,s);return o;}
void writeWav(const Audio& a,const std::string& path){std::ofstream f(std::filesystem::u8path(path),std::ios::binary);if(!f)throw std::runtime_error("Cannot write WAV");auto w=[&](uint32_t x,int n){for(int i=0;i<n;i++)f.put(char((x>>(8*i))&255));};uint32_t bytes=uint32_t(a.size()*6);f.write("RIFF",4);w(36+bytes,4);f.write("WAVEfmt ",8);w(16,4);w(1,2);w(2,2);w(uint32_t(a.rate),4);w(uint32_t(a.rate)*6,4);w(6,2);w(24,2);f.write("data",4);w(bytes,4);for(size_t i=0;i<a.size();i++)for(int c=0;c<2;c++){double x=c&&!a.r.empty()?a.r[i]:a.l[i];int32_t q=int32_t(std::llround(std::clamp(x,-1.,1.)*8388607));w(uint32_t(q),3);}f.close();if(!f)throw std::runtime_error("Incomplete WAV write");}
}
