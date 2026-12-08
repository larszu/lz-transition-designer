#pragma once
#include "Dsp.h"
#include <algorithm>
#include <cstdint>
#include <cmath>
#include <utility>
namespace lz {
// One fixed window on either side of an absolute host sample position.
// Allocation/reset/extraction happen on the control thread, ingestion on the audio thread.
class ContextCapture {
public:
 void arm(double rate,std::int64_t hit,double seconds=4){
  half=size_t(std::llround(rate*std::clamp(seconds,.75,12.)));
  first=hit-std::int64_t(half); audio={rate,std::vector<float>(half*2),std::vector<float>(half*2)};
  seen.assign(half*2,0); beforeCount=afterCount=0;
 }
 void ingest(std::int64_t block,const float* l,const float* r,size_t count) noexcept {
  if(!half||!l)return;
  auto lo=std::max(block,first),hi=std::min(block+std::int64_t(count),first+std::int64_t(half*2));
  for(auto p=lo;p<hi;++p){auto i=size_t(p-first),j=size_t(p-block);
   audio.l[i]=l[j];audio.r[i]=r?r[j]:l[j];
   if(!seen[i]){seen[i]=1;if(i<half)++beforeCount;else ++afterCount;}
  }
 }
 bool complete()const{return half&&beforeCount==half&&afterCount==half;}
 bool usable()const{return half&&beforeCount>=half*3/4&&afterCount>=half*3/4;}
 double progress()const{return half?double(beforeCount+afterCount)/(half*2):0;}
 std::pair<Audio,Audio> split()const{
  if(!usable())return {};
  auto make=[&](size_t start){Audio a;a.rate=audio.rate;
   a.l.assign(audio.l.begin()+start,audio.l.begin()+start+half);
   a.r.assign(audio.r.begin()+start,audio.r.begin()+start+half);return a;};
  return {make(0),make(half)};
 }
private:
 Audio audio;std::vector<unsigned char> seen;size_t half=0,beforeCount=0,afterCount=0;std::int64_t first=0;
};
}
