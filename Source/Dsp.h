#pragma once
#include <vector>
#include <array>
#include <string>
namespace lz {
struct Audio { double rate=48000; std::vector<float> l,r; size_t size() const { return l.size(); } bool empty() const {return l.empty();} };
struct Pitch { double hz=0, confidence=0, midi=0; bool tonal() const { return hz>0 && confidence>=.72; } };
struct Root { int note=-1; double confidence=0; };
enum class Mode { Tune, Riser, Swoosh, Pad, Transition };
struct Settings { Mode mode=Mode::Transition; int root=7, chord=1, octave=3; double duration=5, padSeconds=8, blend=1.1, tone=.65, air=.45, gain=.8; unsigned seed=42; };
Pitch endPitch(const Audio&); Root padRoot(const Audio&);
double correction(const Pitch&,int target); std::string noteName(double midi);
Audio resample(const Audio&,double rate); Audio shift(const Audio&,double semitones);
Audio generate(const Settings&,double rate=48000);
Audio render(const Settings&,const Audio& source={},const Audio& pad={},double rate=48000);
void writeWav(const Audio&,const std::string& path);
}
