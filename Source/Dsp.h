#pragma once
#include <vector>
#include <array>
#include <string>
namespace lz {
struct Audio { double rate=48000; std::vector<float> l,r; size_t size() const { return l.size(); } bool empty() const {return l.empty();} };
struct Pitch { double hz=0, confidence=0, midi=0; bool tonal() const { return hz>0 && confidence>=.72; } };
struct Root { int note=-1; double confidence=0; };
enum class Mode { Tune, Riser, Swoosh, Pad, Transition, Downer, Impact, SubDrop, Swell, Braam, ReverseImpact };
struct Settings { Mode mode=Mode::Transition; int root=7, chord=1, octave=3; double duration=5, padSeconds=8, blend=1.1, tone=.65, air=.45, gain=.8; unsigned seed=42; int startRoot=-1; Mode transitionType=Mode::Riser; };
struct ContextAnalysis { int root=-1, chord=0; double confidence=0, rms=0, brightness=0; bool tonal() const { return root>=0 && confidence>=.12; } };
ContextAnalysis analyzeContext(const Audio&);
Settings matchContext(Settings, const ContextAnalysis& before, const ContextAnalysis& after);
Pitch endPitch(const Audio&); Root padRoot(const Audio&);
double correction(const Pitch&,int target); std::string noteName(double midi);
Audio resample(const Audio&,double rate); Audio shift(const Audio&,double semitones);
Audio generate(const Settings&,double rate=48000);
Audio render(const Settings&,const Audio& source={},const Audio& pad={},double rate=48000);
void writeWav(const Audio&,const std::string& path);
}
