#pragma once
#include "Dsp.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace lz {
// One horizontal coordinate per display pixel, independent of sample rate or length.
// Values are linear gains. Untouched samples stay bit-identical.
struct Envelope {
  static constexpr int last = 880;
  std::array<float, last + 1> points;
  Envelope() { points.fill(1); }

  void stroke(int begin, float a, int end, float b) {
    if (begin > end) {
      std::swap(begin, end);
      std::swap(a, b);
    }
    for (int i = begin; i <= end; ++i)
      points[size_t(i)] = begin == end ? b : a + (b - a) * float(i - begin) / float(end - begin);
  }

  // Feather the edges of a pencil stroke over a few pixels.
  Envelope smooth() const {
    Envelope out = *this;
    for (int i = 1; i < last; ++i) {
      float sum = 0;
      for (int j = -4; j <= 4; ++j)
        sum += points[size_t(std::clamp(i + j, 0, last))] * float(5 - std::abs(j));
      out.points[size_t(i)] = sum / 25;
    }
    return out;
  }

  float gain(size_t i, size_t count) const {
    double x = count > 1 ? double(i) * last / double(count - 1) : 0.;
    size_t k = std::min(size_t(x), size_t(last - 1));
    return points[k] + float(x - double(k)) * (points[k + 1] - points[k]);
  }

  static float scale(float sample, float multiplier) {
    float x = sample * multiplier;
    if (std::abs(x) <= .97f)
      return x;
    return std::copysign(.97f + .029f * std::tanh((std::abs(x) - .97f) / .029f), x);
  }

  Audio apply(Audio a) const {
    auto curve = smooth();
    for (size_t i = 0; i < a.size(); ++i) {
      float g = curve.gain(i, a.size());
      a.l[i] = scale(a.l[i], g);
      if (!a.r.empty())
        a.r[i] = scale(a.r[i], g);
    }
    return a;
  }
};
} // namespace lz
