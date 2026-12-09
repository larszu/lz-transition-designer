#pragma once
// Key, chord and tuning measurement, and the pad generator ("Tonerzeuger").
// Own implementations of published methods: key profiles (Krumhansl-Kessler 1982,
// Temperley 2007) correlated with a tuning-corrected chroma, and the PADsynth
// algorithm (Nasca Octavian Paul, public domain description).
#include "Dsp.h"
#include <array>
#include <string>
#include <vector>
namespace lz {

using Chroma = std::array<double, 12>;

// Reference tuning of the music in cents relative to A=440 Hz, -50..+50.
// confidence 0..1 from how tightly the spectral peaks agree.
struct Tuning { double cents = 0, confidence = 0; };
Tuning estimateTuning(const Audio&);

// Normalised (sum 1) pitch-class profile of the tonal peaks, 50-2000 Hz,
// corrected by the given tuning offset. Empty (all 0) for noise or silence.
Chroma chromaOf(const Audio&, double tuningCents = 0);

struct FrameChroma { double time = 0, rms = 0, flatness = 1; bool percussive = false; Chroma chroma{}; };
// Per-frame HPCP chroma (whitened, harmonic summation, percussive frames flagged).
std::vector<FrameChroma> frameChromas(const Audio&, double tuningCents = 0);
// Average of the usable frames between two times (seconds), normalised to sum 1.
Chroma averageChroma(const std::vector<FrameChroma>&, double from, double to);

struct KeyCandidate { int tonic = -1; bool minor = false; double score = 0; };
struct KeyEstimate {
  int tonic = -1; bool minor = false;
  double confidence = 0;            // distance to the best other key, 0..1
  std::vector<KeyCandidate> ranked; // best first, all 24 keys
  bool reliable() const { return tonic >= 0 && confidence >= .05; }
};
KeyEstimate estimateKey(const Chroma&);

// Key over time: windows of `window` seconds every `hop` seconds, smoothed with a Viterbi path so that
// a change needs to hold for a while. confidence = mean distance of the chosen key to the best other.
struct KeySegment { double start = 0, end = 0; int tonic = -1; bool minor = false; double confidence = 0; };
std::vector<KeySegment> trackKeys(const Audio&, double tuningCents = 0, double window = 8, double hop = 2);

enum class Quality { Major, Minor, Power, Sus2, Sus4, Major7, Minor7, Dominant7, Add9, Minor9 };
struct Chord { int root = 0; Quality quality = Quality::Major; };
struct ChordEstimate { int root = -1; Quality quality = Quality::Major; double confidence = 0; };
ChordEstimate estimateChord(const Chroma&);

// Semitones of the chord tones above the root.
std::vector<int> chordTones(Quality);
// "Gm", "Eb", "F#sus4", "Hm7" ...  German H is accepted when parsing.
std::string chordName(const Chord&);
std::string keyName(int tonic, bool minor);       // "G-Moll", "Es-Dur" ...
// Parses "Gm Eb Bb F", "Gm:4,Eb:2", or degrees relative to a key: "i VI III VII", "I V vi IV".
// Seconds after ':' are optional (0 = share the remaining time evenly). Throws on bad input.
struct ChordSpan { Chord chord; double seconds = 0; };
std::vector<ChordSpan> parseProgression(const std::string&, int keyTonic = 0, bool keyMinor = false);
int parseNote(const std::string&); // C, C#, Db, ... H, B (= H in German usage when followed by nothing? no: B = H)

// ------------------------------------------------------------------ pad generator
enum class PadPreset { Warm, Airy, Choir, Shimmer, Drone, Glass };
PadPreset padPresetFrom(const std::string&);
const char* padPresetName(PadPreset);

enum PadLayer { LayerBase = 1, LayerChord = 2, LayerShimmer = 4, LayerAll = 7 };

struct PadSettings {
  std::vector<ChordSpan> progression;   // at least one chord
  double seconds = 12;                  // total length
  PadPreset preset = PadPreset::Warm;
  int layers = LayerAll;                // which layers to render
  double tuningCents = 0;               // follow the music's tuning
  double fadeIn = 2, fadeOut = 3;       // seconds
  double crossfade = 1.5;               // between chords
  double gainDb = -14;                  // peak level of the mixed pad
  double movement = .5;                 // 0 static .. 1 lively (filter and level drift)
  int octave = 3;                       // octave of the chord layer's root
  unsigned seed = 1;
};

struct PadResult {
  Audio mix;                      // all requested layers
  Audio base, chord, shimmer;     // each layer alone (empty if not requested)
};
PadResult renderPad(const PadSettings&, double rate = 48000);

// Everything "Nur messen" shows, from one clip or one mix.
struct Measurement {
  Pitch landing; double landingCents = 0;   // deviation of the landing tone from the nearest note
  Tuning tuning; KeyEstimate key; ChordEstimate chord;
  double bpm = 0, bpmConfidence = 0, rmsDb = -120, peakDb = -120, brightness = 0, tonalness = 0, seconds = 0;
};
Measurement measure(const Audio&);
}
