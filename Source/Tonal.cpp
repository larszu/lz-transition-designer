#include "Tonal.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <complex>
#include <cstring>
#include <numeric>
#include <random>
#include <sstream>
#include <stdexcept>

namespace lz {
namespace {
constexpr double kPi = 3.14159265358979323846;
using Cx = std::complex<double>;

int pcOf(int n) { return (n % 12 + 12) % 12; }
double midiOf(double f) { return 69 + 12 * std::log2(f / 440); }
double hzOf(double m) { return 440 * std::exp2((m - 69) / 12); }

void fftInPlace(std::vector<Cx>& a, bool inverse) {
  const size_t n = a.size();
  for (size_t i = 1, j = 0; i < n; ++i) {
    size_t bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(a[i], a[j]);
  }
  for (size_t len = 2; len <= n; len <<= 1) {
    const double ang = (inverse ? 2 : -2) * kPi / double(len);
    const Cx wl(std::cos(ang), std::sin(ang));
    for (size_t i = 0; i < n; i += len) {
      Cx w(1, 0);
      for (size_t j = 0; j < len / 2; ++j) {
        const Cx u = a[i + j], v = a[i + j + len / 2] * w;
        a[i + j] = u + v;
        a[i + j + len / 2] = u - v;
        w *= wl;
      }
    }
  }
  if (inverse)
    for (auto& x : a) x /= double(n);
}

std::vector<float> mono(const Audio& a) {
  std::vector<float> x(a.size());
  for (size_t i = 0; i < x.size(); ++i) x[i] = .5f * (a.l[i] + (a.r.size() == a.size() ? a.r[i] : a.l[i]));
  return x;
}

// Interpolated spectral peaks of evenly spread analysis frames.
struct Peak { double hz, mag; size_t frame; };
struct Frames { std::vector<Peak> peaks; std::vector<double> frameWeight; double flatness = 1, brightness = 0; };

Frames spectralPeaks(const Audio& a, double loHz, double hiHz) {
  Frames out;
  if (a.empty() || a.rate < 8000) return out;
  const auto x = mono(a);
  constexpr size_t N = 8192;
  const size_t spans = std::min<size_t>(48, std::max<size_t>(1, x.size() / (N / 2)));
  std::vector<Cx> f(N);
  double flatSum = 0, brightSum = 0, used = 0;
  for (size_t q = 0; q < spans; ++q) {
    const size_t st = x.size() > N ? (x.size() - N) * q / std::max<size_t>(1, spans - 1) : 0;
    double e = 0;
    for (size_t i = 0; i < N; ++i) {
      const double v = st + i < x.size() ? x[st + i] : 0.0;
      f[i] = v * (.5 - .5 * std::cos(2 * kPi * i / N));
      e += v * v;
    }
    out.frameWeight.push_back(std::sqrt(e / N));
    if (e / N < 1e-9) continue;
    fftInPlace(f, false);
    double maxMag = 0, energy = 0, bright = 0, logSum = 0;
    size_t bins = 0;
    for (size_t k = 2; k < N / 2; ++k) {
      const double hz = k * a.rate / N, p = std::norm(f[k]);
      if (hz < 45 || hz > 8000) continue;
      energy += p;
      if (hz > 1400) bright += p;
      logSum += std::log(p + 1e-18);
      ++bins;
      if (hz >= loHz && hz <= hiHz) maxMag = std::max(maxMag, std::abs(f[k]));
    }
    if (energy <= 0 || !bins) continue;
    flatSum += std::exp(logSum / bins) / (energy / bins + 1e-18);
    brightSum += bright / energy;
    ++used;
    for (size_t k = 2; k + 1 < N / 2; ++k) {
      const double hz = k * a.rate / N;
      if (hz < loHz || hz > hiHz) continue;
      const double l = std::abs(f[k - 1]), m = std::abs(f[k]), r = std::abs(f[k + 1]);
      if (m < l || m < r || m < maxMag * .04) continue;
      const double den = l - 2 * m + r;
      const double kf = k + (std::abs(den) > 1e-12 ? std::clamp(.5 * (l - r) / den, -.5, .5) : 0.0);
      out.peaks.push_back({kf * a.rate / N, m / maxMag, q});
    }
  }
  if (used) {
    out.flatness = flatSum / used;
    out.brightness = brightSum / used;
  }
  return out;
}

// Key profiles. Krumhansl & Kessler (1982) probe-tone ratings and Temperley (2007,
// Kostka-Payne corpus) relative frequencies; both are correlated and averaged.
constexpr double kKKMajor[12] = {6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88};
constexpr double kKKMinor[12] = {6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17};
constexpr double kTMajor[12] = {.748, .060, .488, .082, .670, .460, .096, .715, .104, .366, .057, .400};
constexpr double kTMinor[12] = {.712, .084, .474, .618, .049, .460, .105, .747, .404, .067, .133, .330};

double pearson(const Chroma& c, const double* profile, int tonic) {
  double mc = 0, mp = 0;
  for (int i = 0; i < 12; ++i) { mc += c[i]; mp += profile[i]; }
  mc /= 12; mp /= 12;
  double num = 0, dc = 0, dp = 0;
  for (int i = 0; i < 12; ++i) {
    const double a = c[pcOf(i + tonic)] - mc, b = profile[i] - mp;
    num += a * b; dc += a * a; dp += b * b;
  }
  return dc > 0 && dp > 0 ? num / std::sqrt(dc * dp) : 0;
}

const char* kNoteEn[12] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "H"};
const char* kNoteDe[12] = {"C", "Cis", "D", "Es", "E", "F", "Fis", "G", "As", "A", "B", "H"};

std::string lower(std::string s) {
  for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

Quality qualityFrom(const std::string& suffix, bool minorDefault) {
  const std::string s = suffix;
  if (s.empty()) return minorDefault ? Quality::Minor : Quality::Major;
  if (s == "m" || s == "min" || s == "-") return Quality::Minor;
  if (s == "5") return Quality::Power;
  if (s == "sus2") return Quality::Sus2;
  if (s == "sus4" || s == "sus") return Quality::Sus4;
  if (s == "maj7" || s == "j7") return Quality::Major7;
  if (s == "m7" || s == "min7") return Quality::Minor7;
  if (s == "7") return minorDefault ? Quality::Minor7 : Quality::Dominant7;
  if (s == "add9") return Quality::Add9;
  if (s == "m9" || s == "madd9") return Quality::Minor9;
  throw std::runtime_error("Unbekannte Akkordart: " + suffix);
}

// Pad timbre per preset and layer.
struct Timbre {
  double tilt;      // harmonic amplitude 1/h^tilt
  double lowpass;   // Hz, soft roll-off
  double bwCents;   // PADsynth bandwidth of the fundamental
  double bwScale;   // bandwidth growth with harmonic number
  bool formants;    // vocal "ah" formants
  bool oddBoost;    // hollow, glassy
  double stretch;   // inharmonic stretch of partial h: h*(1+stretch*h^2)
};

Timbre timbreFor(PadPreset p, PadLayer layer) {
  if (layer == LayerBase) return {1.5, 650, 12, 1.0, false, false, 0};
  if (layer == LayerShimmer) {
    switch (p) {
      case PadPreset::Glass: return {1.2, 9000, 6, 1.0, false, true, .0004};
      case PadPreset::Drone: return {1.3, 3000, 20, 1.1, false, false, 0};
      default: return {1.0, 7000, 55, 1.25, false, false, 0};
    }
  }
  switch (p) {
    case PadPreset::Warm: return {1.15, 1800, 30, 1.0, false, false, 0};
    case PadPreset::Airy: return {.9, 5000, 60, 1.2, false, false, 0};
    case PadPreset::Choir: return {.7, 4000, 38, 1.1, true, false, 0};
    case PadPreset::Shimmer: return {.8, 7000, 18, 1.1, false, true, 0};
    case PadPreset::Drone: return {1.4, 900, 15, 1.0, false, false, 0};
    case PadPreset::Glass: return {1.1, 8000, 8, 1.0, false, true, .0003};
  }
  return {1.15, 1800, 30, 1.0, false, false, 0};
}

// Level of each layer in dB: base, chord, shimmer.
std::array<double, 3> layerLevels(PadPreset p) {
  switch (p) {
    case PadPreset::Warm: return {-6, 0, -13};
    case PadPreset::Airy: return {-10, -2, -5};
    case PadPreset::Choir: return {-8, 0, -12};
    case PadPreset::Shimmer: return {-11, -3, -2};
    case PadPreset::Drone: return {-1, -4, -18};
    case PadPreset::Glass: return {-11, -4, -3};
  }
  return {-6, 0, -12};
}

double formantGain(double hz) {
  const double f[3] = {700, 1220, 2600}, bw[3] = {130, 150, 250}, g[3] = {1, .55, .3};
  double v = .08;
  for (int i = 0; i < 3; ++i) v += g[i] * std::exp(-std::pow((hz - f[i]) / bw[i], 2));
  return v;
}

// Frequencies (Hz) of the notes one layer plays for a chord.
std::vector<double> voicing(const Chord& c, PadLayer layer, PadPreset preset, int octave, double cents) {
  auto tones = chordTones(c.quality);
  std::vector<double> midi;
  const double root = (octave + 1) * 12 + c.root;
  if (layer == LayerBase) {
    midi = {root - 12};
    if (preset != PadPreset::Glass) midi.push_back(root - 5);  // fifth below the chord root
  } else if (layer == LayerChord) {
    if (preset == PadPreset::Drone) {
      midi = {root, root + 7, root + 12};
    } else {
      // Open voicing: root and fifth low, the colour tones an octave up, root doubled on top.
      midi.push_back(root);
      for (int t : tones) {
        if (t == 0) continue;
        if (t == 7) midi.push_back(root + 7);
        else midi.push_back(root + 12 + (t % 12));
      }
      midi.push_back(root + 12);
      if (preset == PadPreset::Shimmer || preset == PadPreset::Glass)
        for (auto& m : midi) m += 12;
    }
  } else {
    midi = {root + 24, root + 31};
    for (int t : tones)
      if (t % 12 != 0 && t % 12 != 7) midi.push_back(root + 24 + (t % 12));
  }
  std::vector<double> hz;
  for (double m : midi) hz.push_back(hzOf(m + cents / 100));
  return hz;
}

constexpr size_t kTable = 1u << 18;  // 5.46 s at 48 kHz, loops seamlessly

// PADsynth: every partial is a Gaussian band with random phases; one inverse FFT
// gives a perfectly looping, naturally chorused wavetable.
std::array<std::vector<float>, 2> padTable(const std::vector<double>& notes, const Timbre& t, double rate, unsigned seed) {
  std::vector<double> amp(kTable / 2, 0.0);
  const double binHz = rate / kTable;
  for (double f0 : notes) {
    for (int h = 1; h <= 64; ++h) {
      const double fh = f0 * h * (1 + t.stretch * h * h);
      if (fh > std::min(16000.0, rate * .45)) break;
      double a = 1 / std::pow(double(h), t.tilt);
      a /= 1 + std::pow(fh / t.lowpass, 2);
      if (t.formants) a *= formantGain(fh);
      if (t.oddBoost && h % 2 == 0) a *= .35;
      const double bwHz = (std::exp2(t.bwCents / 1200) - 1) * f0 * std::pow(double(h), t.bwScale);
      const double sigma = std::max(bwHz / binHz, .75);  // in bins
      const double centre = fh / binHz;
      const long lo = std::max(1L, long(centre - 3 * sigma)), hi = std::min(long(kTable / 2 - 1), long(centre + 3 * sigma));
      for (long k = lo; k <= hi; ++k) {
        const double x = (k - centre) / sigma;
        amp[size_t(k)] += a * std::exp(-x * x) / sigma;
      }
    }
  }
  std::array<std::vector<float>, 2> out;
  std::mt19937 rng(seed);
  std::uniform_real_distribution<double> phase(0, 2 * kPi);
  for (int ch = 0; ch < 2; ++ch) {
    std::vector<Cx> s(kTable);
    for (size_t k = 1; k < kTable / 2; ++k) {
      s[k] = std::polar(amp[k], phase(rng));
      s[kTable - k] = std::conj(s[k]);
    }
    fftInPlace(s, true);
    double peak = 0;
    for (auto& v : s) peak = std::max(peak, std::abs(v.real()));
    out[ch].resize(kTable);
    for (size_t i = 0; i < kTable; ++i) out[ch][i] = float(peak > 0 ? s[i].real() / peak : 0);
  }
  return out;
}

double equalPowerIn(double u) { u = std::clamp(u, 0.0, 1.0); return std::sin(.5 * kPi * u); }
}  // namespace

// ------------------------------------------------------------------ measurement
Tuning estimateTuning(const Audio& a) {
  const auto fr = spectralPeaks(a, 80, 2000);
  double sx = 0, sy = 0, w = 0;
  for (const auto& p : fr.peaks) {
    const double m = midiOf(p.hz), dev = m - std::round(m);  // -0.5..0.5 semitones
    const double weight = p.mag * p.mag;
    sx += weight * std::cos(2 * kPi * dev);
    sy += weight * std::sin(2 * kPi * dev);
    w += weight;
  }
  if (w <= 0) return {};
  return {std::atan2(sy, sx) / (2 * kPi) * 100, std::clamp(std::hypot(sx, sy) / w, 0.0, 1.0)};
}

// HPCP-style frame chroma for dense mixes:
//  - spectral whitening against the local level (1/3 octave) so loud bass and drums do not dominate,
//  - only peaks that stand out from their neighbourhood, weighted by closeness to a semitone,
//  - harmonic summation: a peak also counts for the notes it can be the 2nd..6th harmonic of (0.6^(h-1)),
//  - noisy or percussive frames (high flatness, sudden spectral flux) are left out or count less,
//  - per frame normalised and square-root compressed before averaging.
std::vector<FrameChroma> frameChromas(const Audio& a, double tuningCents) {
  std::vector<FrameChroma> out;
  if (a.empty() || a.rate < 8000) return out;
  const auto x = mono(a);
  constexpr size_t N = 8192;
  const size_t hop = std::max<size_t>(N / 2, x.size() / 4000 + 1);
  std::vector<Cx> f(N);
  std::vector<double> mag(N / 2), prefix(N / 2 + 1), prevLog(N / 2, 0.0);
  std::vector<double> fluxes;
  for (size_t st = 0; st + N / 4 < x.size() || st == 0; st += hop) {
    double e = 0;
    for (size_t i = 0; i < N; ++i) {
      const double v = st + i < x.size() ? x[st + i] : 0.0;
      f[i] = v * (.5 - .5 * std::cos(2 * kPi * i / N));
      e += v * v;
    }
    FrameChroma fc;
    fc.time = (st + N / 2.0) / a.rate;
    fc.rms = std::sqrt(e / N);
    if (fc.rms < 1e-4) { out.push_back(fc); fluxes.push_back(0); if (st + hop >= x.size()) break; continue; }
    fftInPlace(f, false);
    double energy = 0, logSum = 0, flux = 0;
    size_t bins = 0;
    for (size_t k = 0; k < N / 2; ++k) {
      mag[k] = std::abs(f[k]);
      prefix[k + 1] = prefix[k] + mag[k];
      const double hz = k * a.rate / N;
      if (hz >= 45 && hz <= 8000) {
        const double p = mag[k] * mag[k];
        energy += p; logSum += std::log(p + 1e-18); ++bins;
        const double lg = std::log(mag[k] + 1e-9);
        flux += std::max(0.0, lg - prevLog[k]);
        prevLog[k] = lg;
      }
    }
    fc.flatness = bins ? std::exp(logSum / bins) / (energy / bins + 1e-18) : 1;
    fluxes.push_back(bins ? flux / bins : 0);
    if (fc.flatness > .35) { out.push_back(fc); if (st + hop >= x.size()) break; continue; }
    const double frameMax = *std::max_element(mag.begin() + 2, mag.end());
    for (size_t k = 2; k + 1 < N / 2; ++k) {
      const double hz = k * a.rate / N;
      if (hz < 40 || hz > 5000) continue;
      if (mag[k] < mag[k - 1] || mag[k] < mag[k + 1] || mag[k] < frameMax * .005) continue;
      // local level over +-1/6 octave
      const size_t lo = size_t(k / 1.1225), hi = std::min(N / 2 - 1, size_t(k * 1.1225) + 1);
      const double local = (prefix[hi + 1] - prefix[lo]) / double(hi + 1 - lo);
      const double white = mag[k] / (local + 1e-12);
      if (white < 2.0) continue;
      const double l = mag[k - 1], m = mag[k], r = mag[k + 1], den = l - 2 * m + r;
      const double kf = k + (std::abs(den) > 1e-12 ? std::clamp(.5 * (l - r) / den, -.5, .5) : 0.0);
      const double fp = kf * a.rate / N;
      const double strength = std::min(white, 12.0) * std::sqrt(m / frameMax);
      for (int h = 1; h <= 6; ++h) {
        const double f0 = fp / h;
        if (f0 < 40) break;
        const double mm = midiOf(f0) - tuningCents / 100, dev = mm - std::round(mm);
        const double near = std::pow(std::cos(kPi * dev), 2);
        const double bass = f0 < 250 ? 1.3 : 1.0;
        fc.chroma[size_t(pcOf(int(std::lround(mm))))] += strength * near * bass * std::pow(.6, h - 1);
      }
    }
    const double mx = *std::max_element(fc.chroma.begin(), fc.chroma.end());
    if (mx > 0)
      for (auto& v : fc.chroma) v = std::sqrt(v / mx);
    out.push_back(fc);
    if (st + hop >= x.size()) break;
  }
  // Percussive frames: spectral flux far above the typical value.
  if (!fluxes.empty()) {
    auto sorted = fluxes;
    std::sort(sorted.begin(), sorted.end());
    const double med = sorted[sorted.size() / 2];
    for (size_t i = 0; i < out.size(); ++i)
      out[i].percussive = med > 0 && fluxes[i] > 3 * med;
  }
  return out;
}

Chroma averageChroma(const std::vector<FrameChroma>& frames, double from, double to) {
  Chroma c{};
  for (const auto& f : frames) {
    if (f.time < from || f.time > to || f.flatness > .35) continue;
    const double w = std::sqrt(f.rms) * (f.percussive ? .3 : 1.0);
    for (int i = 0; i < 12; ++i) c[i] += w * f.chroma[i];
  }
  const double sum = std::accumulate(c.begin(), c.end(), 0.0);
  if (sum > 0)
    for (auto& v : c) v /= sum;
  return c;
}

Chroma chromaOf(const Audio& a, double tuningCents) {
  return averageChroma(frameChromas(a, tuningCents), -1, 1e9);
}

std::vector<KeySegment> trackKeys(const Audio& a, double tuningCents, double window, double hop) {
  std::vector<KeySegment> segs;
  const auto frames = frameChromas(a, tuningCents);
  if (frames.empty()) return segs;
  const double total = a.size() / a.rate;
  window = std::clamp(window, 2.0, 60.0);
  hop = std::clamp(hop, .5, window);
  // Key scores for overlapping windows.
  std::vector<double> centres;
  std::vector<std::array<double, 24>> score;
  std::vector<bool> silent;
  for (double c = std::min(window / 2, total / 2); c <= total - std::min(window / 2, total / 2) + 1e-9; c += hop) {
    const auto ch = averageChroma(frames, c - window / 2, c + window / 2);
    std::array<double, 24> sc{};
    const bool empty = std::accumulate(ch.begin(), ch.end(), 0.0) <= 0;
    for (int t = 0; t < 12; ++t)
      for (int mi = 0; mi < 2; ++mi)
        sc[size_t(t * 2 + mi)] = empty ? 0 : .5 * pearson(ch, mi ? kKKMinor : kKKMajor, t) + .5 * pearson(ch, mi ? kTMinor : kTMajor, t);
    centres.push_back(c);
    score.push_back(sc);
    silent.push_back(empty);
    if (total <= window) break;
  }
  // Viterbi: a key change costs `penalty`, so short wobbles do not split the piece.
  const double penalty = .35;
  const size_t T = score.size();
  std::vector<std::array<double, 24>> acc(T);
  std::vector<std::array<int, 24>> from(T);
  acc[0] = score[0];
  for (size_t t = 1; t < T; ++t) {
    int bestPrev = 0;
    for (int k = 1; k < 24; ++k) if (acc[t - 1][k] > acc[t - 1][bestPrev]) bestPrev = k;
    for (int k = 0; k < 24; ++k) {
      const double stay = acc[t - 1][k], change = acc[t - 1][bestPrev] - penalty;
      from[t][k] = stay >= change ? k : bestPrev;
      acc[t][k] = std::max(stay, change) + score[t][k];
    }
  }
  std::vector<int> path(T);
  path[T - 1] = int(std::max_element(acc[T - 1].begin(), acc[T - 1].end()) - acc[T - 1].begin());
  for (size_t t = T - 1; t > 0; --t) path[t - 1] = from[t][path[t]];
  // Segments: boundaries halfway between window centres.
  for (size_t t = 0; t < T; ++t) {
    const double s0 = t == 0 ? 0 : .5 * (centres[t - 1] + centres[t]);
    const double s1 = t + 1 == T ? total : .5 * (centres[t] + centres[t + 1]);
    auto sorted = score[t];
    std::sort(sorted.begin(), sorted.end(), std::greater<double>());
    const double margin = score[t][size_t(path[t])] - (sorted[0] == score[t][size_t(path[t])] ? sorted[1] : sorted[0]);
    if (!segs.empty() && segs.back().tonic == path[t] / 2 && segs.back().minor == (path[t] % 2 == 1)) {
      auto& b = segs.back();
      b.confidence = (b.confidence * (b.end - b.start) + std::max(0.0, margin) * (s1 - s0)) / (s1 - b.start);
      b.end = s1;
    } else {
      segs.push_back({s0, s1, path[t] / 2, path[t] % 2 == 1, std::max(0.0, margin)});
    }
  }
  // Passing keys shorter than half a window are transitions, not keys: split them between the neighbours.
  const double minLen = std::max(4.0, window / 2);
  for (bool changed = true; changed && segs.size() > 1;) {
    changed = false;
    for (size_t i = 0; i < segs.size(); ++i) {
      if (segs[i].end - segs[i].start >= minLen) continue;
      const double midT = .5 * (segs[i].start + segs[i].end);
      if (i > 0 && i + 1 < segs.size()) { segs[i - 1].end = midT; segs[i + 1].start = midT; }
      else if (i > 0) segs[i - 1].end = segs[i].end;
      else segs[i + 1].start = segs[i].start;
      segs.erase(segs.begin() + long(i));
      for (size_t j = 1; j < segs.size(); ++j)
        if (segs[j].tonic == segs[j - 1].tonic && segs[j].minor == segs[j - 1].minor) {
          segs[j - 1].end = segs[j].end;
          segs.erase(segs.begin() + long(j));
          --j;
        }
      changed = true;
      break;
    }
  }
  return segs;
}

KeyEstimate estimateKey(const Chroma& c) {
  KeyEstimate k;
  if (std::accumulate(c.begin(), c.end(), 0.0) <= 0) return k;
  for (int t = 0; t < 12; ++t)
    for (int minor = 0; minor < 2; ++minor) {
      const double s = .5 * pearson(c, minor ? kKKMinor : kKKMajor, t) + .5 * pearson(c, minor ? kTMinor : kTMajor, t);
      k.ranked.push_back({t, minor == 1, s});
    }
  std::sort(k.ranked.begin(), k.ranked.end(), [](auto& a, auto& b) { return a.score > b.score; });
  k.tonic = k.ranked[0].tonic;
  k.minor = k.ranked[0].minor;
  k.confidence = std::clamp(k.ranked[0].score - k.ranked[1].score, 0.0, 1.0);
  if (k.ranked[0].score < .35) k.confidence = 0;  // nothing key-like at all
  return k;
}

std::vector<int> chordTones(Quality q) {
  switch (q) {
    case Quality::Major: return {0, 4, 7};
    case Quality::Minor: return {0, 3, 7};
    case Quality::Power: return {0, 7};
    case Quality::Sus2: return {0, 2, 7};
    case Quality::Sus4: return {0, 5, 7};
    case Quality::Major7: return {0, 4, 7, 11};
    case Quality::Minor7: return {0, 3, 7, 10};
    case Quality::Dominant7: return {0, 4, 7, 10};
    case Quality::Add9: return {0, 4, 7, 14};
    case Quality::Minor9: return {0, 3, 7, 14};
  }
  return {0, 4, 7};
}

ChordEstimate estimateChord(const Chroma& c) {
  ChordEstimate best;
  if (std::accumulate(c.begin(), c.end(), 0.0) <= 0) return best;
  const Quality qs[] = {Quality::Major, Quality::Minor, Quality::Sus4, Quality::Sus2, Quality::Major7, Quality::Minor7, Quality::Dominant7};
  double top = -1, second = -1;
  int topRoot = -1;
  for (int r = 0; r < 12; ++r)
    for (Quality q : qs) {
      std::array<double, 12> tpl{};
      for (int t : chordTones(q)) tpl[size_t(pcOf(r + t))] = 1;
      tpl[size_t(r)] = 1.3;
      double dot = 0, nt = 0, nc = 0;
      for (int i = 0; i < 12; ++i) { dot += tpl[i] * c[i]; nt += tpl[i] * tpl[i]; nc += c[i] * c[i]; }
      double s = dot / std::sqrt(nt * nc);
      if (chordTones(q).size() > 3) s -= .03;   // a triad wins unless the 7th is clearly there
      if (q == Quality::Sus2 || q == Quality::Sus4) s -= .02;
      if (s > top) {
        if (r != topRoot) second = top;
        top = s; topRoot = r; best.root = r; best.quality = q;
      } else if (r != topRoot && s > second) {
        second = s;
      }
    }
  best.confidence = std::clamp(top - std::max(0.0, second), 0.0, 1.0);
  return best;
}

std::string chordName(const Chord& c) {
  static const char* suffix[] = {"", "m", "5", "sus2", "sus4", "maj7", "m7", "7", "add9", "m9"};
  return std::string(kNoteEn[pcOf(c.root)]) + suffix[int(c.quality)];
}

std::string keyName(int tonic, bool minor) {
  if (tonic < 0) return "unsicher";
  return std::string(kNoteDe[pcOf(tonic)]) + (minor ? "-Moll" : "-Dur");
}

int parseNote(const std::string& in) {
  const std::string s = lower(in);
  static const std::pair<const char*, int> names[] = {
      {"c", 0}, {"c#", 1}, {"cis", 1}, {"db", 1}, {"des", 1}, {"d", 2}, {"d#", 3}, {"dis", 3}, {"eb", 3}, {"es", 3},
      {"e", 4}, {"f", 5}, {"f#", 6}, {"fis", 6}, {"gb", 6}, {"ges", 6}, {"g", 7}, {"g#", 8}, {"gis", 8}, {"ab", 8},
      {"as", 8}, {"a", 9}, {"a#", 10}, {"ais", 10}, {"bb", 10}, {"b", 11}, {"h", 11}, {"cb", 11}};
  for (auto& n : names)
    if (s == n.first) return n.second;
  throw std::runtime_error("Unbekannter Ton: " + in + " (C, C#/Cis, Eb/Es, ... H; Bb für B-Dur)");
}

std::vector<ChordSpan> parseProgression(const std::string& text, int keyTonic, bool keyMinor) {
  std::vector<ChordSpan> out;
  std::string norm = text;
  for (auto& c : norm)
    if (c == ',' || c == ';' || c == '|') c = ' ';
  std::istringstream in(norm);
  std::string tok;
  static const int majorScale[7] = {0, 2, 4, 5, 7, 9, 11}, minorScale[7] = {0, 2, 3, 5, 7, 8, 10};
  static const char* romans[7] = {"vii", "vi", "v", "iv", "iii", "ii", "i"};
  static const int romanDegree[7] = {6, 5, 4, 3, 2, 1, 0};
  while (in >> tok) {
    ChordSpan span;
    auto colon = tok.find(':');
    if (colon != std::string::npos) {
      span.seconds = std::stod(tok.substr(colon + 1));
      tok = tok.substr(0, colon);
    }
    if (tok.empty()) continue;
    // Roman numeral relative to the key?
    size_t pos = 0;
    int accidental = 0;
    if (tok[0] == 'b' && tok.size() > 1 && std::strchr("iIvV", tok[1])) { accidental = -1; pos = 1; }
    if (tok[0] == '#' && tok.size() > 1) { accidental = 1; pos = 1; }
    bool roman = false;
    for (int r = 0; r < 7; ++r) {
      const std::string rn = romans[r];
      const std::string head = lower(tok.substr(pos, rn.size()));
      if (head == rn && tok.size() >= pos + rn.size()) {
        const std::string rest = tok.substr(pos + rn.size());
        if (!rest.empty() && std::isalpha(static_cast<unsigned char>(rest[0])) && rest.rfind("sus", 0) != 0 && rest.rfind("maj", 0) != 0 && rest.rfind("add", 0) != 0)
          continue;  // e.g. "vim" is not a numeral
        const bool upper = std::isupper(static_cast<unsigned char>(tok[pos]));
        const int degree = romanDegree[r];
        const int semis = (keyMinor ? minorScale : majorScale)[degree] + accidental;
        span.chord.root = pcOf(keyTonic + semis);
        span.chord.quality = qualityFrom(rest, !upper);
        roman = true;
        break;
      }
    }
    if (!roman) {
      size_t n = 1;
      if (tok.size() > 1 && (tok[1] == '#' || tok[1] == 'b')) n = 2;
      else if (tok.size() > 2 && (lower(tok.substr(1, 2)) == "is" || lower(tok.substr(1, 2)) == "es")) n = 3;
      else if (tok.size() > 1 && lower(tok.substr(0, 2)) == "as") n = 2;
      else if (tok.size() > 1 && lower(tok.substr(0, 2)) == "es") n = 2;
      span.chord.root = parseNote(tok.substr(0, n));
      span.chord.quality = qualityFrom(tok.substr(n), false);
    }
    out.push_back(span);
  }
  if (out.empty()) throw std::runtime_error("Keine Akkorde angegeben");
  return out;
}

PadPreset padPresetFrom(const std::string& s) {
  const std::string n = lower(s);
  if (n == "warm") return PadPreset::Warm;
  if (n == "airy" || n == "luftig") return PadPreset::Airy;
  if (n == "choir" || n == "chor") return PadPreset::Choir;
  if (n == "shimmer" || n == "glanz") return PadPreset::Shimmer;
  if (n == "drone" || n == "grundton") return PadPreset::Drone;
  if (n == "glass" || n == "glas") return PadPreset::Glass;
  throw std::runtime_error("Unbekannter Klang: " + s + " (warm, airy, choir, shimmer, drone, glass)");
}

const char* padPresetName(PadPreset p) {
  static const char* n[] = {"warm", "airy", "choir", "shimmer", "drone", "glass"};
  return n[int(p)];
}

PadResult renderPad(const PadSettings& s, double rate) {
  if (s.progression.empty()) throw std::runtime_error("Pad ohne Akkord");
  if (!std::isfinite(s.seconds) || s.seconds < .5 || s.seconds > 600) throw std::runtime_error("Pad-Länge 0,5-600 s");
  const size_t n = size_t(std::llround(s.seconds * rate));
  // Chord boundaries: given seconds first, the rest shared evenly.
  double fixed = 0;
  int open = 0;
  for (auto& c : s.progression) {
    if (c.seconds > 0) fixed += c.seconds;
    else ++open;
  }
  const double share = open ? std::max(0.0, s.seconds - fixed) / open : 0;
  std::vector<double> bounds{0};
  for (auto& c : s.progression) bounds.push_back(bounds.back() + (c.seconds > 0 ? c.seconds : share));
  if (!open && bounds.back() < s.seconds) bounds.back() = s.seconds;  // last chord holds to the end
  const double xf = std::max(.01, std::min(s.crossfade, 4.0));

  PadResult res;
  const auto levels = layerLevels(s.preset);
  const PadLayer layers[3] = {LayerBase, LayerChord, LayerShimmer};
  Audio* targets[3] = {&res.base, &res.chord, &res.shimmer};
  for (int li = 0; li < 3; ++li) {
    if (!(s.layers & layers[li])) continue;
    Audio& out = *targets[li];
    out.rate = rate;
    out.l.assign(n, 0.f);
    out.r.assign(n, 0.f);
    const Timbre t = timbreFor(s.preset, layers[li]);
    const double level = std::pow(10, levels[li] / 20);
    for (size_t ci = 0; ci < s.progression.size(); ++ci) {
      const double a = bounds[ci], b = bounds[ci + 1];
      if (a >= s.seconds) break;
      const auto notes = voicing(s.progression[ci].chord, layers[li], s.preset, s.octave, s.tuningCents);
      const auto table = padTable(notes, t, rate, s.seed * 7919u + unsigned(ci) * 131u + unsigned(li) * 17u);
      const double startS = ci == 0 ? 0 : a - xf / 2, endS = ci + 1 == s.progression.size() ? s.seconds : b + xf / 2;
      const size_t i0 = size_t(std::max(0.0, startS) * rate), i1 = std::min(n, size_t(endS * rate));
      const size_t offset = size_t(ci * 48611u + li * 9973u) % kTable;
      for (size_t i = i0; i < i1; ++i) {
        const double tm = i / rate;
        double g = 1;
        if (ci > 0) g *= equalPowerIn((tm - (a - xf / 2)) / xf);
        if (ci + 1 < s.progression.size()) g *= equalPowerIn(((b + xf / 2) - tm) / xf);
        const size_t k = (i + offset) % kTable;
        out.l[i] += float(level * g * table[0][k]);
        out.r[i] += float(level * g * table[1][k]);
      }
    }
    // Slow movement: level drift and a breathing low-pass on the upper layers.
    double lpL = 0, lpR = 0;
    for (size_t i = 0; i < n; ++i) {
      const double tm = i / rate;
      const double drift = 1 + s.movement * .12 * std::sin(2 * kPi * (.043 + .011 * li) * tm + li * 1.7);
      double l = out.l[i] * drift, r = out.r[i] * drift;
      if (li > 0 && s.movement > 0) {
        const double cut = 1200 + 2600 * (.5 + .5 * std::sin(2 * kPi * .029 * tm + li));
        const double k = 1 - std::exp(-2 * kPi * cut / rate);
        lpL += k * (l - lpL);
        lpR += k * (r - lpR);
        const double mixLp = .45 * s.movement;
        l = (1 - mixLp) * l + mixLp * lpL;
        r = (1 - mixLp) * r + mixLp * lpR;
      }
      out.l[i] = float(l);
      out.r[i] = float(r);
    }
  }
  // Mix, envelope, and one common gain so that the stems add up to the mix.
  res.mix.rate = rate;
  res.mix.l.assign(n, 0.f);
  res.mix.r.assign(n, 0.f);
  for (Audio* t : targets)
    if (!t->empty())
      for (size_t i = 0; i < n; ++i) { res.mix.l[i] += t->l[i]; res.mix.r[i] += t->r[i]; }
  auto env = [&](size_t i) {
    const double tm = i / rate, rest = s.seconds - tm;
    double e = 1;
    if (s.fadeIn > 0) e *= std::pow(std::sin(.5 * kPi * std::clamp(tm / s.fadeIn, 0.0, 1.0)), 2);
    if (s.fadeOut > 0) e *= std::pow(std::sin(.5 * kPi * std::clamp(rest / s.fadeOut, 0.0, 1.0)), 2);
    return e;
  };
  for (Audio* t : {&res.mix, &res.base, &res.chord, &res.shimmer})
    if (!t->empty())
      for (size_t i = 0; i < n; ++i) {
        const double e = env(i);
        t->l[i] = float(t->l[i] * e);
        t->r[i] = float(t->r[i] * e);
      }
  double peak = 0;
  for (size_t i = 0; i < n; ++i) peak = std::max({peak, std::abs(double(res.mix.l[i])), std::abs(double(res.mix.r[i]))});
  const double gain = peak > 0 ? std::pow(10, std::min(s.gainDb, -.3) / 20) / peak : 0;
  for (Audio* t : {&res.mix, &res.base, &res.chord, &res.shimmer})
    for (auto* ch : {&t->l, &t->r})
      for (auto& v : *ch) v = float(v * gain);
  return res;
}

Measurement measure(const Audio& a) {
  Measurement m;
  if (a.empty()) return m;
  m.seconds = a.size() / a.rate;
  double sum = 0, peak = 0;
  for (size_t i = 0; i < a.size(); ++i) {
    const double l = a.l[i], r = a.r.size() == a.size() ? a.r[i] : l;
    sum += .5 * (l * l + r * r);
    peak = std::max({peak, std::abs(l), std::abs(r)});
  }
  m.rmsDb = 20 * std::log10(std::sqrt(sum / a.size()) + 1e-6);
  m.peakDb = 20 * std::log10(peak + 1e-6);
  if (peak < 1e-4) return m;
  m.landing = landingPitch(a);
  if (m.landing.hz > 0) m.landingCents = 100 * (m.landing.midi - std::round(m.landing.midi));
  m.tuning = estimateTuning(a);
  const double cents = m.tuning.confidence >= .3 ? m.tuning.cents : 0;
  const auto chroma = chromaOf(a, cents);
  m.key = estimateKey(chroma);
  m.chord = estimateChord(chroma);
  const auto fr = spectralPeaks(a, 50, 2000);
  m.brightness = fr.brightness;
  m.tonalness = std::clamp(1 - fr.flatness * 2, 0.0, 1.0);
  const auto t = estimateTempo(a);
  m.bpm = t.first;
  m.bpmConfidence = t.second;
  return m;
}
}  // namespace lz
