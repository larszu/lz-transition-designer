#pragma once
#include <vector>
#include <array>
#include <string>
#include <utility>
namespace lz {
struct Audio { double rate=48000; std::vector<float> l,r; size_t size() const { return l.size(); } bool empty() const {return l.empty();} };
struct Pitch { double hz=0, confidence=0, midi=0; bool tonal() const { return hz>0 && confidence>=.72; } };
struct Root { int note=-1; double confidence=0; };
enum class Mode { Tune, Riser, Swoosh, Pad, Transition, Downer, Impact, SubDrop, Swell, Braam, ReverseImpact };
// Position and curvature of the synthesized sweep, independent of output gain.
struct Sweep {
 double peak=.5, attack=.5, release=.5, colour=.5;
 double phase(double time) const;
};
struct Settings { Mode mode=Mode::Transition; int root=7, chord=1, octave=3; double duration=5, padSeconds=8, blend=1.1, tone=.65, air=.45, gain=.8; unsigned seed=42; int startRoot=-1; Mode transitionType=Mode::Riser; bool snapBeats=false; double motion=0, space=0; Sweep sweep; };
struct ContextAnalysis { int root=-1, chord=0; double confidence=0, rms=0, brightness=0, bpm=0, bpmConfidence=0;
 bool tonal() const { return root>=0 && confidence>=.12; }
 bool rhythmic() const { return bpm>0 && bpmConfidence>=.40; } };
// Tempo from an onset-strength autocorrelation, 70-180 BPM. bpm=0 when no clear pulse.
std::pair<double,double> estimateTempo(const Audio&);
// Length of a whole number of beats (1,2,4,8,16) closest to the requested seconds.
double snapToBeats(double seconds,double bpm);
// Position of the musical hit inside a rendered effect, in seconds from its start.
// A riser ends on the hit; an impact starts on it; a swoosh peaks in the middle.
double hitOffset(const Settings&,double renderedSeconds,double sourceSeconds=0);
ContextAnalysis analyzeContext(const Audio&);
Settings matchContext(Settings, const ContextAnalysis& before, const ContextAnalysis& after);
Pitch endPitch(const Audio&); Root padRoot(const Audio&);
// The tone a clip lands on: strongest spectral peak (30-1000 Hz) in the last half second that is
// still at least 10% of the clip's loudest level. Works for noisy risers and decaying chords.
// confidence = peak prominence over the band median, 0..1.
Pitch landingPitch(const Audio&);
double correction(const Pitch&,int target); std::string noteName(double midi);
Audio resample(const Audio&,double rate); Audio shift(const Audio&,double semitones);
// Tape-style pitch change: every frequency moves, length changes by the same factor.
Audio varispeed(const Audio&,double semitones,double rate);
Audio generate(const Settings&,double rate=48000);
Audio render(const Settings&,const Audio& source={},const Audio& pad={},double rate=48000);
Audio audition(const Audio& fx, double anchor, const Audio& before, const Audio& after);
void writeWav(const Audio&,const std::string& path);
}
