#include "ContextCapture.h"
#include "Dsp.h"
#include "Envelope.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <future>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <memory>
#include <stdexcept>

namespace {
using namespace juce;
const Colour bg(0xff10151d), panel(0xff1b2330), ink(0xffe6edf6), muted(0xffacbacb), accent(0xff66e2c5);
const StringArray keys{"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B / H"};
class Processor final : public AudioProcessor {
public:
  explicit Processor(bool standalone = JUCEApplicationBase::isStandaloneApp())
      : AudioProcessor(standalone ? BusesProperties().withOutput("Output", AudioChannelSet::stereo(), true)
                                  : BusesProperties()
                                        .withInput("Input", AudioChannelSet::stereo(), true)
                                        .withInput("Music Reference", AudioChannelSet::stereo(), false)
                                        .withOutput("Output", AudioChannelSet::stereo(), true)) {}
  const String getName() const override { return "LZ Transition Designer"; }
  bool acceptsMidi() const override { return false; }
  bool producesMidi() const override { return false; }
  bool isMidiEffect() const override { return false; }
  double getTailLengthSeconds() const override { return 0; }
  int getNumPrograms() override { return 1; }
  int getCurrentProgram() override { return 0; }
  void setCurrentProgram(int) override {}
  const String getProgramName(int) override { return {}; }
  void changeProgramName(int, const String &) override {}
  bool hasEditor() const override { return true; }
  AudioProcessorEditor *createEditor() override;
  bool isBusesLayoutSupported(const BusesLayout &b) const override {
    auto o = b.getMainOutputChannelSet();
    if (getBusCount(true) == 0)
      return o == AudioChannelSet::stereo() || o == AudioChannelSet::mono();
    auto i = b.getMainInputChannelSet();
    auto sc = b.getChannelSet(true, 1);
    return (o == AudioChannelSet::mono() || o == AudioChannelSet::stereo()) && i == o &&
           (sc.isDisabled() || sc == AudioChannelSet::mono() || sc == AudioChannelSet::stereo());
  }
  void prepareToPlay(double rate, int) override {
    auto oldRate = sr.exchange(rate);
    const SpinLock::ScopedLockType guard(audioLock);
    playing = paused = false;
    capturing = false;
    captureReady = false;
    learning = false;
    contextReady = false;
    hostValid = false;
    if (std::abs(oldRate - rate) > .01)
      timelineArmed = false;
  }
  void releaseResources() override {
    const SpinLock::ScopedLockType guard(audioLock);
    playing = paused = false;
    capturing = false;
    learning = false;
    hostValid = false;
  }
  void processBlock(AudioBuffer<float> &b, MidiBuffer &) override {
    ScopedNoDenormals noDenormals;
    bool timed = false, transportPlaying = false;
    std::int64_t blockTime = 0;
    if (auto *ph = getPlayHead())
      if (auto p = ph->getPosition()) {
        transportPlaying = p->getIsPlaying() || isNonRealtime();
        if (auto t = p->getTimeInSamples()) {
          blockTime = *t;
          timed = true;
        } else if (auto t = p->getTimeInSeconds()) {
          blockTime = std::int64_t(std::llround(*t * sr.load()));
          timed = true;
        }
      }
    if (timed)
      hostSample.store(blockTime);
    hostValid.store(timed);
    const SpinLock::ScopedTryLockType guard(audioLock);
    if (!guard.isLocked())
      return;
    bool app = getBusCount(true) == 0;
    if (app)
      b.clear();
    auto main = getBusBuffer(b, !app, 0);
    auto out = getBusBuffer(b, false, 0);
    bool hasSide = !app && getChannelCountOfBus(true, 1) > 0;
    sidechainAvailable.store(hasSide);
    if (capturing && main.getNumChannels() > 0) {
      size_t n = std::min(size_t(main.getNumSamples()), capture.size() - captured);
      auto *l = main.getReadPointer(0);
      auto *r = main.getReadPointer(main.getNumChannels() > 1 ? 1 : 0);
      for (size_t i = 0; i < n; ++i) {
        capture.l[captured + i] = l[i];
        capture.r[captured + i] = r[i];
      }
      captured += n;
      captureCount.store(captured);
      if (captured == capture.size()) {
        capturing = false;
        captureReady = true;
      }
    }
    if (learning && timed && transportPlaying && (!useReferenceBus || hasSide)) {
      auto ingest = [&](const AudioBuffer<float> &input) {
        if (input.getNumChannels() > 0)
          context.ingest(blockTime, input.getReadPointer(0),
                         input.getReadPointer(input.getNumChannels() > 1 ? 1 : 0),
                         size_t(input.getNumSamples()));
      };
      if (useReferenceBus) {
        auto side = getBusBuffer(b, true, 1);
        ingest(side);
      } else
        ingest(main);
      contextProgress.store(context.progress());
      if (context.complete()) {
        learning = false;
        contextReady = true;
      }
    }
    // The reference bus is never copied to the output. The FX overlays main audio.
    if (playing) {
      const bool loop = loopPreview.load();
      for (int i = 0; i < out.getNumSamples(); ++i) {
        auto gain = useLiveLine ? liveLine.gain(pos, preview.size()) : 1.f;
        for (int c = 0; c < out.getNumChannels(); ++c) {
          auto x = c == 0 ? preview.l[pos] : preview.r[pos];
          out.addSample(c, i, useLiveLine ? lz::Envelope::scale(x, gain) : x);
        }
        if (++pos == preview.size()) {
          pos = 0;
          if (!loop) {
            playing = false;
            break;
          }
        }
      }
    } else if (timelineArmed && timed && transportPlaying) {
      for (int i = 0; i < out.getNumSamples(); ++i) {
        auto j = blockTime + std::int64_t(i) - timelineStart;
        if (j < 0 || std::uint64_t(j) >= timelineAudio.size())
          continue;
        for (int c = 0; c < out.getNumChannels(); ++c)
          out.addSample(c, i, c == 0 ? timelineAudio.l[size_t(j)] : timelineAudio.r[size_t(j)]);
      }
    }
  }
  void beginContext(double hitSeconds, bool side) {
    lz::ContextCapture fresh;
    auto rate = sr.load();
    fresh.arm(rate, std::int64_t(std::llround(hitSeconds * rate)), 4.);
    {
      const SpinLock::ScopedLockType guard(audioLock);
      std::swap(fresh, context);
      learning = true;
      contextReady = false;
      contextProgress = 0;
      useReferenceBus = side;
      playing = paused = false;
      timelineArmed = false;
    }
  }
  std::pair<lz::Audio, lz::Audio> finishContext() {
    lz::ContextCapture old;
    {
      const SpinLock::ScopedLockType guard(audioLock);
      learning = false;
      contextReady = false;
      std::swap(old, context);
    }
    return old.split();
  }
  void armTimeline(const lz::Audio &a, double hit, double anchor) {
    auto next = lz::resample(a, sr.load());
    lz::Audio old;
    {
      const SpinLock::ScopedLockType guard(audioLock);
      old = std::move(timelineAudio);
      timelineAudio = std::move(next);
      timelineStart = std::int64_t(std::llround((hit - anchor) * sr.load()));
      playing = paused = false;
      timelineArmed = !timelineAudio.empty();
    }
  }
  void disarmTimeline() {
    const SpinLock::ScopedLockType guard(audioLock);
    timelineArmed = false;
  }
  std::atomic<bool> hostValid{false}, sidechainAvailable{false}, contextReady{false}, timelineArmed{false};
  std::atomic<std::int64_t> hostSample{0};
  std::atomic<double> contextProgress{0};
  lz::Envelope getLine() {
    const ScopedLock guard(stateLock);
    return storedLine;
  }
  void previewLine(const lz::Envelope &line) {
    auto smooth = line.smooth();
    const SpinLock::ScopedLockType guard(audioLock);
    if (useLiveLine)
      liveLine = smooth;
    else
      playing = paused = false;
    timelineArmed = false;
  }
  void setLine(const lz::Envelope &line) {
    {
      const ScopedLock guard(stateLock);
      storedLine = line;
    }
    previewLine(line);
  }
  void play(const lz::Audio &a, const lz::Envelope *line = nullptr, bool startPaused = false,
            double at = 0.) {
    auto smooth = line ? line->smooth() : lz::Envelope{};
    auto next = lz::resample(a, sr.load());
    lz::Audio old;
    {
      const SpinLock::ScopedLockType guard(audioLock);
      if (capturing || captureReady || learning)
        return;
      timelineArmed = false;
      old = std::move(preview);
      preview = std::move(next);
      liveLine = smooth;
      useLiveLine = line != nullptr;
      pos = preview.empty() ? 0 : size_t(jlimit(0., double(preview.size() - 1), at * preview.rate));
      paused = startPaused && !preview.empty();
      playing = !paused && !preview.empty();
    }
  }
  std::atomic<bool> loopPreview{false};
  struct Transport {
    bool active = false, paused = false;
    double time = 0;
  };
  Transport transport() {
    const SpinLock::ScopedLockType guard(audioLock);
    return {playing || paused, paused, playing || paused ? double(pos) / preview.rate : 0.};
  }
  bool togglePause() {
    const SpinLock::ScopedLockType guard(audioLock);
    if (!playing && !paused)
      return false;
    std::swap(playing, paused);
    return true;
  }
  void seekTo(double time) {
    const SpinLock::ScopedLockType guard(audioLock);
    if (playing || paused)
      pos = size_t(jlimit(0., double(preview.size() - 1), time * preview.rate));
  }
  void seek(double delta) {
    const SpinLock::ScopedLockType guard(audioLock);
    if (playing || paused)
      pos = size_t(jlimit(0., double(preview.size() - 1), double(pos) + delta * preview.rate));
  }
  void stop() {
    const SpinLock::ScopedLockType guard(audioLock);
    playing = paused = false;
    pos = 0;
  }
  void beginCapture() {
    lz::Audio a;
    a.rate = sr.load();
    size_t n = size_t(a.rate * 60);
    a.l.resize(n);
    a.r.resize(n);
    lz::Audio old;
    {
      const SpinLock::ScopedLockType guard(audioLock);
      old = std::move(capture);
      capture = std::move(a);
      captured = 0;
      captureCount.store(0);
      playing = paused = false;
      captureReady = false;
      capturing = true;
    }
  }
  lz::Audio finishCapture() {
    lz::Audio a;
    size_t n = 0;
    {
      const SpinLock::ScopedLockType guard(audioLock);
      capturing = false;
      captureReady = false;
      n = captured;
      a = std::move(capture);
      captured = 0;
      captureCount.store(0);
    }
    a.l.resize(n);
    a.r.resize(n);
    return a;
  }
  std::atomic<double> sr{48000};
  std::atomic<size_t> captureCount{0};
  std::atomic<bool> captureReady{false};
  lz::Audio source, pad;
  String sourceName, padName; // editor/message thread only
  lz::Settings getSettings() {
    const ScopedLock guard(stateLock);
    return settings;
  }
  void putSettings(lz::Settings s) {
    const ScopedLock guard(stateLock);
    settings = s;
  }
  void getStateInformation(MemoryBlock &dest) override {
    auto s = getSettings();
    XmlElement e("LZTransitionDesigner");
    auto line = getLine();
    e.setAttribute("volumeLine", Base64::toBase64(line.points.data(), sizeof(line.points)));
    e.setAttribute("sweep_peak", s.sweep.peak);
    e.setAttribute("sweep_attack", s.sweep.attack);
    e.setAttribute("sweep_release", s.sweep.release);
    e.setAttribute("sweep_colour", s.sweep.colour);
    e.setAttribute("motion", s.motion);
    e.setAttribute("space", s.space);
    e.setAttribute("mode", int(s.mode));
    e.setAttribute("root", s.root);
    e.setAttribute("chord", s.chord);
    e.setAttribute("octave", s.octave);
    e.setAttribute("duration", s.duration);
    e.setAttribute("padSeconds", s.padSeconds);
    e.setAttribute("blend", s.blend);
    e.setAttribute("tone", s.tone);
    e.setAttribute("air", s.air);
    e.setAttribute("gain", s.gain);
    e.setAttribute("seed", int(s.seed));
    e.setAttribute("startRoot", s.startRoot);
    e.setAttribute("transitionType", int(s.transitionType));
    copyXmlToBinary(e, dest);
  }
  void setStateInformation(const void *data, int size) override {
    auto e = getXmlFromBinary(data, size);
    if (!e || !e->hasTagName("LZTransitionDesigner"))
      return;
    lz::Settings s;
    lz::Envelope line;
    MemoryOutputStream bytes;
    if (Base64::convertFromBase64(bytes, e->getStringAttribute("volumeLine")) &&
        bytes.getDataSize() == sizeof(line.points)) {
      std::memcpy(line.points.data(), bytes.getData(), sizeof(line.points));
      for (auto &v : line.points)
        if (!std::isfinite(v) || v < 0 || v > 2)
          v = 1;
    }
    setLine(line);
    s.sweep.peak = jlimit(.08, .92, e->getDoubleAttribute("sweep_peak", .5));
    s.sweep.attack = jlimit(0., 1., e->getDoubleAttribute("sweep_attack", .5));
    s.sweep.release = jlimit(0., 1., e->getDoubleAttribute("sweep_release", .5));
    s.sweep.colour = jlimit(0., 1., e->getDoubleAttribute("sweep_colour", .5));
    s.motion = jlimit(-1., 1., e->getDoubleAttribute("motion", 0));
    s.space = jlimit(0., 1., e->getDoubleAttribute("space", 0));
    s.mode = lz::Mode(jlimit(0, 10, e->getIntAttribute("mode", 4)));
    s.root = jlimit(0, 11, e->getIntAttribute("root", 7));
    s.chord = jlimit(0, 2, e->getIntAttribute("chord", 1));
    s.octave = jlimit(2, 5, e->getIntAttribute("octave", 3));
    s.duration = jlimit(.25, 30., e->getDoubleAttribute("duration", 5));
    s.padSeconds = jlimit(1., 60., e->getDoubleAttribute("padSeconds", 8));
    s.blend = jlimit(0., 5., e->getDoubleAttribute("blend", 1.1));
    s.tone = jlimit(0., 1., e->getDoubleAttribute("tone", .65));
    s.air = jlimit(0., 1., e->getDoubleAttribute("air", .45));
    s.gain = jlimit(0., 1., e->getDoubleAttribute("gain", .8));
    s.seed = unsigned(e->getIntAttribute("seed", 42));
    s.startRoot = jlimit(-1, 11, e->getIntAttribute("startRoot", -1));
    s.transitionType = lz::Mode(jlimit(1, 10, e->getIntAttribute("transitionType", 1)));
    putSettings(s);
    disarmTimeline();
  }

private:
  SpinLock audioLock;
  CriticalSection stateLock;
  lz::Settings settings;
  lz::Envelope storedLine, liveLine;
  bool useLiveLine = false;
  lz::Audio preview, capture;
  size_t pos = 0, captured = 0;
  bool paused = false;
  bool playing = false, capturing = false, learning = false, useReferenceBus = false;
  lz::ContextCapture context;
  lz::Audio timelineAudio;
  std::int64_t timelineStart = 0;
};
class Editor final : public AudioProcessorEditor,
                     private Timer,
                     public FileDragAndDropTarget,
                     private KeyListener {
public:
  explicit Editor(Processor &p) : AudioProcessorEditor(p), proc(p) {
    setOpaque(true);
    setWantsKeyboardFocus(true);
    formats.registerBasicFormats();
    setupCurve();
    setupButton(load, "Load FX", [this] { choose(false); });
    setupButton(loadPad, "Load pad", [this] { choose(true); });
    setupButton(clearFx, "Clear FX", [this] {
      proc.source = {};
      proc.sourceName.clear();
      refresh();
      changed();
    });
    setupButton(clearPad, "Clear pad", [this] {
      proc.pad = {};
      proc.padName.clear();
      refresh();
      changed();
    });
    setupButton(match, "Match pad root", [this] { matchPad(); });
    setupButton(capture, "Capture input", [this] {
      if (!capturing) {
        if (learningContext) {
          status.setText("Finish context learning first.", dontSendNotification);
          return;
        }
        proc.beginCapture();
        capturing = true;
        capture.setButtonText("Finish capture");
        status.setText("Play the FX clip in Fairlight, then finish capture.", dontSendNotification);
      } else
        finishCapture();
    });
    setupButton(playBtn, "Play  /  Space", [this] { togglePlayback(); });
    setupButton(stopBtn, "Stop", [this] { stopPlayback(); });
    setupButton(loopBtn, "Loop", [this] { proc.loopPreview = loopBtn.getToggleState(); });
    loopBtn.setClickingTogglesState(true);
    loopBtn.setToggleState(proc.loopPreview.load(), dontSendNotification);
    loopBtn.setColour(TextButton::buttonOnColourId, accent);
    loopBtn.setColour(TextButton::textColourOnId, bg);
    addAndMakeVisible(clockLabel);
    clockLabel.setJustificationType(Justification::centred);
    clockLabel.setColour(Label::textColourId, ink);
    clockLabel.setText("0.000 s", dontSendNotification);
    setupButton(exportBtn, "Export WAV", [this] { exportWav(); });
    setupButton(variation, "New variation", [this] {
      ++seed;
      Random rng(seed);
      tone.setValue(jlimit(.08, .98, tone.getValue() + rng.nextDouble() * .44 - .22), dontSendNotification);
      air.setValue(jlimit(.04, 1., air.getValue() + rng.nextDouble() * .5 - .25), dontSendNotification);
      motion.setValue(rng.nextDouble() * 1.6 - .8, dontSendNotification);
      space.setValue(rng.nextDouble() * .7, dontSendNotification);
      changed();
      listen(false);
    });
    setupButton(storeA, "Store A", [this] {
      saved = controls();
      savedLine = line;
      savedBeats = beats.getSelectedId();
      savedTempo = bpm.getValue();
      savedAnchor = anchor;
      savedManual = anchorManual;
      compare.setEnabled(true);
      message("A stored. Change the sound, then swap between A and B.");
    });
    setupButton(compare, "Swap A/B", [this] {
      auto current = controls();
      auto lengthMode = beats.getSelectedId();
      auto tempo = bpm.getValue();
      beats.setSelectedId(savedBeats, dontSendNotification);
      bpm.setValue(savedTempo, dontSendNotification);
      savedBeats = lengthMode;
      savedTempo = tempo;
      std::swap(anchor, savedAnchor);
      std::swap(anchorManual, savedManual);
      std::swap(savedLine, line);
      commitLine();
      apply(saved);
      saved = current;
      listen(false);
    });
    compare.setEnabled(false);
    setupButton(resetHit, "Auto hit", [this] {
      anchorManual = false;
      align();
      repaint();
      proc.disarmTimeline();
      syncBtn.setButtonText("Place at cut");
    });
    setupButton(music, "Open music", [this] { chooseMusic(); });
    setupButton(analyseBtn, "Match at cut", [this] { matchMusic(); });
    setupButton(mixBtn, "With music", [this] { listen(true); });
    mixBtn.setEnabled(false);
    setupButton(drag, "Drag WAV out", [this] {
      if (!lastDrag.existsAsFile())
        message("Drag this button into your timeline. Files stay in Music / LZ Transitions.");
      else
        lastDrag.revealToUser();
    });
    drag.addMouseListener(this, false);
    drag.setMouseCursor(MouseCursor::DraggingHandCursor);
    drag.setTriggeredOnMouseDown(false);
    presets.addItemList({"Fast swipe", "Soft dissolve", "Trailer rise", "Deep impact", "Reverse hit",
                         "Bass drop", "Wide braam", "Dream transition", "Warm pad"},
                        1);
    presets.setTextWhenNothingSelected("Quick presets");
    presets.onChange = [this] { preset(presets.getSelectedId()); };
    addAndMakeVisible(presets);
    setupSlider(motion, -1, 1, .01, "");
    setupSlider(space, 0, 1, .01, "");
    setupSlider(bpm, 40, 240, .1, " BPM");
    bpm.setValue(120, dontSendNotification);
    beats.addItemList({"Free time", "1 beat", "2 beats", "4 beats", "8 beats", "16 beats"}, 1);
    beats.setSelectedId(1, dontSendNotification);
    addAndMakeVisible(beats);
    beats.onChange = bpm.onValueChange = [this] { syncLength(); };
    addAndMakeVisible(musicCut);
    musicCut.setSliderStyle(Slider::LinearHorizontal);
    musicCut.setTextBoxStyle(Slider::TextBoxRight, false, 95, 24);
    musicCut.setTextValueSuffix(" s");
    musicCut.setColour(Slider::thumbColourId, accent);
    musicCut.setEnabled(false);
    analyseBtn.setEnabled(false);
    musicCut.onValueChange = [this] { invalidateMusic(); };
    const StringArray modes{"Tune sample", "Riser",    "Swoosh", "Pad",   "FX + Pad transition", "Downer",
                            "Impact",      "Sub drop", "Swell",  "Braam", "Reverse impact"};
    for (int i = 0; i < modes.size(); ++i)
      mode.addItem(modes[i], i + 1);
    for (int i : {1, 2, 5, 6, 7, 8, 9, 10})
      shape.addItem(modes[i], i + 1);
    reference.addItem("Main input", 1);
    reference.addItem("Music sidechain", 2);
    reference.setSelectedId(1, dontSendNotification);
    addAndMakeVisible(reference);
    addAndMakeVisible(cutField);
    cutField.setText("0.000");
    cutField.setInputRestrictions(16, "0123456789.-");
    cutField.onTextChange = [this] {
      proc.disarmTimeline();
      syncBtn.setButtonText("Place at cut");
    };
    setupButton(markCut, "Mark playhead", [this] {
      if (!proc.hostValid.load()) {
        status.setText("No host position yet. Play briefly, or enter host timeline seconds.",
                       dontSendNotification);
        return;
      }
      cutField.setText(String(double(proc.hostSample.load()) / proc.sr.load(), 3));
      status.setText("Last host position marked. Verify cut seconds before learning.", dontSendNotification);
    });
    setupButton(learn, "Learn +/- 4s", [this] {
      if (learningContext) {
        finishLearning();
        return;
      }
      if (capturing) {
        status.setText("Finish source capture first.", dontSendNotification);
        return;
      }
      if (!validCut()) {
        status.setText("Enter a valid host cut position first.", dontSendNotification);
        return;
      }
      if (reference.getSelectedId() == 2 && !proc.sidechainAvailable.load()) {
        status.setText("Enable the Music Reference sidechain in Fairlight first.", dontSendNotification);
        return;
      }
      proc.beginContext(cutField.getText().getDoubleValue(), reference.getSelectedId() == 2);
      learningContext = true;
      learn.setButtonText("Finish learn");
      status.setText("Play across the cut, starting at least 4 seconds before it.", dontSendNotification);
    });
    setupButton(syncBtn, "Place at cut", [this] {
      if (proc.timelineArmed.load()) {
        proc.disarmTimeline();
        syncBtn.setButtonText("Place at cut");
        return;
      }
      if (!validCut() || !proc.hostValid.load()) {
        status.setText("A valid host transport position and cut are required.", dontSendNotification);
        return;
      }
      if (!dirty && !rendered.empty()) {
        proc.armTimeline(line.apply(rendered), cutField.getText().getDoubleValue(), anchor);
        syncBtn.setButtonText("Disarm placement");
        status.setText(
            "Armed: playback and bounce use host sample position. Save WAV for persistent placement.",
            dontSendNotification);
      }
    });
    addAndMakeVisible(contextInfo);
    contextInfo.setColour(Label::textColourId, accent);
    contextInfo.setFont(Font(13.f));
    contextInfo.setText("Before: not learned     |     After: not learned", dontSendNotification);
    for (int i = 0; i < keys.size(); i++)
      root.addItem(keys[i], i + 1);
    chord.addItem("Root only", 1);
    chord.addItem("Minor", 2);
    chord.addItem("Major", 3);
    for (int i = 2; i <= 5; i++)
      octave.addItem(String(i), i - 1);
    for (auto *c : {&mode, &root, &chord, &octave, &shape}) {
      addAndMakeVisible(*c);
      c->onChange = [this] {
        changed();
        refreshPitch();
      };
      c->setColour(ComboBox::backgroundColourId, panel);
      c->setColour(ComboBox::textColourId, ink);
      c->setColour(ComboBox::outlineColourId, Colour(0xff435163));
    }
    setupSlider(duration, .25, 30, .001, " s");
    setupSlider(padSeconds, 1, 60, .1, " s");
    setupSlider(blend, 0, 5, .05, " s");
    setupSlider(tone, 0, 1, .01, "");
    setupSlider(air, 0, 1, .01, "");
    setupSlider(gain, 0, 1, .01, "");
    for (auto *l : {&sourceInfo, &padInfo, &pitchInfo, &status}) {
      addAndMakeVisible(*l);
      l->setColour(Label::textColourId, ink);
      l->setFont(Font(13.0f));
      l->setJustificationType(Justification::centredLeft);
      l->setMinimumHorizontalScale(.75f);
    }
    initialise();
  }
  void apply(const lz::Settings &s) {
    sweep = s.sweep;
    motion.setValue(s.motion, dontSendNotification);
    space.setValue(s.space, dontSendNotification);
    mode.setSelectedId(int(s.mode) + 1, dontSendNotification);
    root.setSelectedId(s.root + 1, dontSendNotification);
    chord.setSelectedId(s.chord + 1, dontSendNotification);
    octave.setSelectedId(s.octave - 1, dontSendNotification);
    duration.setValue(s.duration, dontSendNotification);
    padSeconds.setValue(s.padSeconds, dontSendNotification);
    blend.setValue(s.blend, dontSendNotification);
    tone.setValue(s.tone, dontSendNotification);
    air.setValue(s.air, dontSendNotification);
    gain.setValue(s.gain, dontSendNotification);
    seed = s.seed;
    startRoot = s.startRoot;
    shape.setSelectedId(int(s.transitionType) + 1, dontSendNotification);
    refreshPitch();
    changed();
  }
  ~Editor() override {
    if (keyWindow)
      keyWindow->removeKeyListener(this);
    stopTimer();
    if (capturing)
      proc.finishCapture();
    if (learningContext)
      proc.finishContext();
    proc.stop();
  }
  void paint(Graphics &g) override {
    g.fillAll(bg);
    g.setColour(accent);
    g.setFont(Font(24.f, Font::bold));
    g.drawText("LZ", 22, 11, 45, 34, Justification::centredLeft);
    g.setColour(ink);
    g.setFont(Font(22.f, Font::bold));
    g.drawText("Transition Designer", 65, 11, 250, 34, Justification::centredLeft);
    tag(g, app ? "STANDALONE" : "FAIRLIGHT", 299, 20);
    g.setColour(panel);
    for (auto r :
         {Rectangle<int>(16, 56, 908, 147), {16, 211, 908, 166}, {16, 385, 908, 93}, {16, 486, 908, 94}})
      g.fillRoundedRectangle(r.toFloat(), 10);

    if (!dirty && !rendered.empty()) {
      g.setColour(ink);
      g.setFont(13.f);
      g.drawText(String(rendered.size() / rendered.rate, 3) + " s     /     Start " + String(-anchor, 3) +
                     " s from cut",
                 545, 64, 250, 20, Justification::centredRight);
    }
    paintRuler(g);
    auto wave = waveBounds();
    g.setColour(bg);
    g.fillRoundedRectangle(wave.toFloat(), 6);
    g.setColour(Colour(0xff3d4c58));
    g.drawHorizontalLine(wave.getCentreY(), float(wave.getX()), float(wave.getRight()));
    if (!dirty && !rendered.empty()) {
      paintWave(g, wave);
    } else {
      g.setColour(muted);
      g.drawText(needsSource() ? "Drop an FX sample below to start" : "Building waveform...", wave,
                 Justification::centred);
    }
    tag(g, "SOUND", 30, 220);
    tag(g, "FX SHAPE", 215, 220);
    tag(g, "KEY", 359, 220);
    tag(g, "CHORD", 452, 220);
    tag(g, "OCTAVE", 565, 220);
    tag(g, "LENGTH", 645, 220);
    tag(g, "TEMPO", 770, 220);
    int x = 30;
    for (auto name : {"FX TIME", "PAD TIME", "BLEND", "TONE", "AIR", "PAN L / R", "SPACE", "GAIN"}) {
      tag(g, name, x, 286);
      x += 111;
    }
    tag(g, "SAMPLES    /    DROP ON ROW", 30, 392);
    tag(g, app ? "MUSIC    /    DROP SONG HERE" : "HOST    /    CUT IN SECONDS", 30, 494);
  }
  void resized() override {
    presets.setBounds(408, 13, 185, 31);
    storeA.setBounds(603, 13, 85, 31);
    compare.setBounds(696, 13, 96, 31);
    variation.setBounds(800, 13, 124, 31);
    pencil.setBounds(30, 61, 103, 26);
    sculpt.setBounds(138, 61, 76, 26);
    moveWave.setBounds(219, 61, 83, 26);
    undoLine.setBounds(315, 61, 55, 26);
    redoLine.setBounds(375, 61, 55, 26);
    clearLine.setBounds(435, 61, 105, 26);
    resetHit.setBounds(806, 61, 103, 26);
    mode.setBounds(30, 242, 176, 32);
    shape.setBounds(215, 242, 135, 32);
    root.setBounds(359, 242, 84, 32);
    chord.setBounds(452, 242, 104, 32);
    octave.setBounds(565, 242, 71, 32);
    beats.setBounds(645, 242, 116, 32);
    bpm.setBounds(770, 240, 140, 43);
    int x = 30;
    for (auto *s : {&duration, &padSeconds, &blend, &tone, &air, &motion, &space, &gain}) {
      s->setBounds(x, 307, 102, 53);
      x += 111;
    }
    pitchInfo.setBounds(270, 389, 640, 23);
    load.setBounds(30, 415, 105, 27);
    clearFx.setBounds(142, 415, 82, 27);
    capture.setBounds(231, 415, 140, 27);
    sourceInfo.setBounds(app ? 231 : 380, 415, app ? 679 : 530, 27);
    loadPad.setBounds(30, 446, 105, 27);
    clearPad.setBounds(142, 446, 82, 27);
    match.setBounds(231, 446, 140, 27);
    padInfo.setBounds(380, 446, 530, 27);
    contextInfo.setBounds(260, 490, 650, 26);
    if (app) {
      music.setBounds(30, 528, 130, 33);
      musicCut.setBounds(170, 528, 567, 33);
      analyseBtn.setBounds(751, 528, 159, 33);
    } else {
      reference.setBounds(30, 528, 170, 33);
      cutField.setBounds(210, 528, 108, 33);
      markCut.setBounds(328, 528, 132, 33);
      learn.setBounds(470, 528, 145, 33);
      syncBtn.setBounds(625, 528, 285, 33);
    }
    playBtn.setBounds(16, 594, 148, 38);
    stopBtn.setBounds(172, 594, 77, 38);
    mixBtn.setBounds(257, 594, 136, 38);
    loopBtn.setBounds(401, 594, 83, 38);
    clockLabel.setBounds(490, 594, 108, 38);
    drag.setBounds(607, 594, 150, 38);
    exportBtn.setBounds(765, 594, 159, 38);
    status.setBounds(18, 640, 904, 24);
  }
  Component::SafePointer<Component> keyWindow;
  bool keyPressed(const KeyPress &key, Component *) override { return keyPressed(key); }
  bool keyPressed(const KeyPress &key) override {
    if (dynamic_cast<TextEditor *>(Component::getCurrentlyFocusedComponent()))
      return false;
    if (fullWidth() && key.getModifiers().isCommandDown() && key.getKeyCode() == 'Z') {
      history(key.getModifiers().isShiftDown());
      return true;
    }
    if (key.getKeyCode() == KeyPress::spaceKey) {
      if (!spaceHeld)
        togglePlayback();
      spaceHeld = true;
      return true;
    }
    if (key == KeyPress::escapeKey) {
      stopPlayback();
      return true;
    }
    if (key == KeyPress::leftKey || key == KeyPress::rightKey) {
      proc.seek(key == KeyPress::leftKey ? -1. : 1.);
      return true;
    }
    if (key == KeyPress::homeKey) {
      proc.seek(-1000);
      return true;
    }
    return false;
  }
  bool keyStateChanged(bool down) override {
    if (!down || !KeyPress::isKeyCurrentlyDown(KeyPress::spaceKey))
      spaceHeld = false;
    return false;
  }
  void focusLost(FocusChangeType) override { spaceHeld = false; }
  void stopPlayback() {
    pendingPlay = 0;
    proc.stop();
    message("Stopped. Space starts playback. Use the arrow keys to skip 1 second.");
  }
  void togglePlayback() {
    if (pendingPlay) {
      stopPlayback();
      return;
    }
    if (!proc.togglePause())
      listen(false);
    else
      message(proc.transport().paused ? "Paused. Space resumes here. Stop returns to the start."
                                      : "Playing. Space pauses. Esc stops.");
  }
  void mouseDown(const MouseEvent &e) override {
    draggingFile = false;
    if (e.eventComponent == this && !dirty && !rendered.empty() && ruler().contains(e.getPosition())) {
      seeking = true;
      grabKeyboardFocus();
      seekTo(e.x);
      return;
    }
    if (e.eventComponent == this && !dirty && !rendered.empty() && waveBounds().contains(e.getPosition())) {
      grabKeyboardFocus();
      if (sculpting()) {
        startShape(e);
        return;
      }
      if (drawMode()) {
        if (e.getNumberOfClicks() == 2) {
          if (!undoStack.empty() && lastWasClick)
            history(false);
          resetLine();
          lastWasClick = false;
          return;
        }
        originalLine = line;
        drawing = true;
        straight = e.mods.isShiftDown();
        erase = e.mods.isRightButtonDown();
        drawTo(e, true);
        return;
      }
      dragSpan = waveSpan();
      dragWave = true;
      dragAnchor = anchor;
      dragX = e.x;
    }
  }
  void mouseDrag(const MouseEvent &e) override {
    if (seeking) {
      seekTo(e.x);
      return;
    }
    if (handle >= 0) {
      moveShape(e);
      return;
    }
    if (e.eventComponent == &drag && !draggingFile && e.getDistanceFromDragStart() > 5 && !dirty &&
        !rendered.empty()) {
      draggingFile = true;
      try {
        auto dir = File::getSpecialLocation(File::userMusicDirectory).getChildFile("LZ Transitions");
        if (dir.createDirectory().failed())
          throw std::runtime_error("Cannot create Music / LZ Transitions");
        lastDrag = dir.getNonexistentChildFile(filename(), ".wav");
        lz::writeWav(line.apply(rendered), lastDrag.getFullPathName().toStdString());
        if (!DragAndDropContainer::performExternalDragDropOfFiles({lastDrag.getFullPathName()}, false, &drag))
          message("Drag unavailable. Click Drag WAV out to show the file.");
        else
          message("WAV saved in Music / LZ Transitions. Keep this file with your project.");
      } catch (const std::exception &ex) {
        message(ex.what());
      }
      return;
    }
    if (drawing) {
      drawTo(e, false);
      return;
    }
    if (!dragWave)
      return;
    anchor = jlimit(-5., rendered.size() / rendered.rate + 5.,
                    dragAnchor - (e.x - dragX) * dragSpan / waveBounds().getWidth());
    anchorManual = true;
    proc.disarmTimeline();
    syncBtn.setButtonText("Place at cut");
    repaint();
  }
  void mouseUp(const MouseEvent &e) override {
    if (seeking) {
      seekTo(e.x);
      seeking = false;
      return;
    }
    if (handle >= 0) {
      handle = -1;
      message("Shape applied. Drag the white marker to seek. Space plays or pauses.");
      storeSweep();
      return;
    }
    if (drawing) {
      drawTo(e, false);
      drawing = false;
      lastWasClick = e.getDistanceFromDragStart() < 3 && originalLine.points != line.points;
      saveStroke(originalLine);
      message("Volume applied. Space to listen    /    Shift for straight lines    /    Right drag to erase");
      return;
    }
    if (dragWave) {
      dragWave = false;
      repaint();
    }
  }

private:
  TextButton sculpt;
  lz::Sweep sweep, oldSweep;
  std::vector<lz::Sweep> past, future;
  int handle = -1;
  bool seeking = false;
  double resumeAt = 0;
  bool sculpting() const { return sculpt.getToggleState(); }
  bool fullWidth() const { return drawMode() || sculpting(); }
  Rectangle<int> ruler() const { return {30, 92, 880, 19}; }
  double seconds() const { return double(rendered.size()) / rendered.rate; }
  double timeAt(int x) const {
    auto w = waveBounds();
    return jlimit(0., seconds(),
                  fullWidth() ? seconds() * double(x - w.getX()) / w.getWidth()
                              : anchor + (x - w.getCentreX()) * waveSpan() / w.getWidth());
  }
  void seekTo(int x) {
    auto t = proc.transport();
    if (!t.active) {
      leadIn = 0;
      proc.play(rendered, &line, true);
    }
    proc.seekTo(timeAt(x) + leadIn);
    cursorSeconds = timeAt(x);
    repaint();
  }
  void paintRuler(Graphics &g) {
    auto r = ruler();
    g.setColour(Colour(0xff303d50));
    g.fillRoundedRectangle(r.toFloat(), 4);
    if (dirty || rendered.empty())
      return;
    g.setColour(muted);
    g.setFont(11.f);
    for (int i = 1; i < 40; ++i) {
      int x = r.getX() + r.getWidth() * i / 40;
      g.drawVerticalLine(x, float(r.getBottom() - (i % 10 == 0 ? 6 : 3)), float(r.getBottom()));
      if (i % 10 == 0)
        g.drawText(String(timeAt(x), 2) + " s", x - 40, r.getY(), 80, 14, Justification::centred);
    }
    g.drawText("DRAG TO SEEK", r.getX() + 9, r.getY(), 110, 17, Justification::centredLeft);
    g.drawText(String(seconds(), 3) + " s", r.getRight() - 100, r.getY(), 92, 17,
               Justification::centredRight);
    double time = std::max(0., cursorSeconds);
    double px = fullWidth() ? time / seconds() : .5 + (time - anchor) / waveSpan();
    auto x = float(r.getX() + 4 + (r.getWidth()-8) * jlimit(0., 1., px));
    g.setColour(ink);
    g.fillRoundedRectangle(x - 4, float(r.getY() + 2), 8, 15, 3);
  }
  void updateTools() {
    bool shapeTool = sculpting();
    undoLine.setEnabled(shapeTool ? !past.empty() : !undoStack.empty());
    redoLine.setEnabled(shapeTool ? !future.empty() : !redoStack.empty());
    clearLine.setButtonText(shapeTool ? "Reset shape" : "Reset line");
  }
  void selectShape() {
    pencil.setToggleState(false, dontSendNotification);
    moveWave.setToggleState(false, dontSendNotification);
    sculpt.setToggleState(true, dontSendNotification);
    hoverX = -1;
    updateTools();
    message("Drag the middle point sideways for timing, up for brightness. Pull the side handles to shape "
            "the sweep.");
    repaint();
  }
  void shapeHistory(bool redo) {
    auto &from = redo ? future : past;
    auto &to = redo ? past : future;
    if (from.empty())
      return;
    to.push_back(sweep);
    sweep = from.back();
    from.pop_back();
    applySweep();
  }
  void storeSweep() {
    if (past.size() >= 64)
      past.erase(past.begin());
    past.push_back(oldSweep);
    future.clear();
    applySweep();
  }
  void applySweep() {
    auto t = proc.transport();
    double at = std::max(0., t.time - leadIn);
    changed();
    countdown = 1;
    if (t.active) {
      resumeAt = at;
      pendingPlay = t.paused ? 3 : 4;
    }
    updateTools();
  }
  double sweepWidth() const {
    return mode.getSelectedId() == 5 ? jmin(1., duration.getValue() / seconds()) : 1.;
  }
  double sweepHeight(double phase) const {
    return (.34 + .64 * sweep.colour) *
           std::pow(std::max(0., std::sin(MathConstants<double>::pi * phase)), 1.6);
  }
  Point<float> atPoint(double u, double height) const {
    auto w = waveBounds();
    return {float(w.getX() + u * w.getWidth() * sweepWidth()),
            float(w.getBottom() - 8 - height * (w.getHeight() - 18))};
  }
  Point<float> grip(int i) const {
    auto u = i == 0   ? sweep.peak * sweep.attack
             : i == 1 ? sweep.peak
                      : sweep.peak + (1 - sweep.peak) * sweep.release;
    return atPoint(u, sweepHeight(.25 * (i + 1)));
  }
  void paintSweep(Graphics &g) {
    Path p;
    for (int i = 0; i <= 880; i++) {
      double u = i / 880.;
      auto pt = atPoint(u, sweepHeight(sweep.phase(u)));
      if (i == 0)
        p.startNewSubPath(pt);
      else
        p.lineTo(pt);
    }
    g.setColour(bg.withAlpha(.9f));
    g.strokePath(p, PathStrokeType(4));
    g.setColour(gold);
    g.strokePath(p, PathStrokeType(2));
    for (int i = 0; i < 3; i++) {
      auto pt = grip(i);
      float r = handle == i ? 8.f : 6.f;
      g.setColour(bg);
      g.fillEllipse(pt.x - r - 2, pt.y - r - 2, 2 * r + 4, 2 * r + 4);
      g.setColour(i == 1 ? gold : ink);
      g.fillEllipse(pt.x - r, pt.y - r, 2 * r, 2 * r);
      String label = i == 0 ? "IN" : i == 2 ? "OUT" : String(seconds() * sweepWidth() * sweep.peak, 2) + " s";
      Rectangle<int> box(jlimit(30, 850, roundToInt(pt.x) - 30), roundToInt(pt.y) + (i == 1 ? 10 : -26), 60,
                         15);
      g.setColour(bg.withAlpha(.8f));
      g.fillRoundedRectangle(box.toFloat(), 4);
      g.setColour(ink);
      g.setFont(11.f);
      g.drawText(label, box, Justification::centred);
    }
  }
  void startShape(const MouseEvent &e) {
    oldSweep = sweep;
    handle = 1;
    float distance = 25;
    for (int i = 0; i < 3; i++) {
      auto d = grip(i).getDistanceFrom(e.position);
      if (d < distance) {
        handle = i;
        distance = d;
      }
    }
    if (distance == 25)
      moveShape(e);
  }
  void moveShape(const MouseEvent &e) {
    double x = (e.x - waveBounds().getX()) / (waveBounds().getWidth() * sweepWidth());
    if (handle == 0)
      sweep.attack = jlimit(.1, .9, x / sweep.peak);
    if (handle == 2)
      sweep.release = jlimit(.1, .9, (x - sweep.peak) / (1. - sweep.peak));
    if (handle == 1) {
      sweep.peak = jlimit(.08, .92, x);
      double height = double(waveBounds().getBottom() - 8 - e.y) / (waveBounds().getHeight() - 18);
      sweep.colour = jlimit(0., 1., (height - .34) / .64);
    }
    align();
    message("Sweep centre " + String(sweep.peak * 100, 0) + "%    /    Brightness " +
            String(sweep.colour * 100, 0) + "%    /    Release to update the sound");
    repaint();
  }
  TextButton loopBtn;
  Label clockLabel;
  bool spaceHeld = false;
  double cursorSeconds = -1, leadIn = 0;
  TextButton pencil, moveWave, undoLine, redoLine, clearLine;
  lz::Envelope line, originalLine, savedLine;
  std::vector<lz::Envelope> undoStack, redoStack;
  bool drawing = false, erase = false, straight = false;
  int previousX = 0, hoverX = -1;
  float previousGain = 1;
  const Colour gold{0xffffca76};
  bool drawMode() const { return pencil.getToggleState(); }
  void setTool(bool draw) {
    sculpt.setToggleState(false, dontSendNotification);
    updateTools();
    pencil.setToggleState(draw, dontSendNotification);
    moveWave.setToggleState(!draw, dontSendNotification);
    hoverX = -1;
    message(draw ? "Draw volume directly on the wave. Shift = straight line     /     Right drag = erase     "
                   "/     Double-click = reset"
                 : "Drag the waveform against CUT. Auto hit restores the original position.");
    repaint();
  }
  void setupCurve() {
    setupButton(sculpt, "Shape", [this] { selectShape(); });
    setupButton(pencil, "Draw volume", [this] { setTool(true); });
    setupButton(moveWave, "Align cut", [this] { setTool(false); });
    setupButton(undoLine, "Undo", [this] { history(false); });
    setupButton(redoLine, "Redo", [this] { history(true); });
    setupButton(clearLine, "Reset line", [this] { resetLine(); });
    for (auto *b : {&pencil, &moveWave, &sculpt}) {
      b->setColour(TextButton::buttonOnColourId, gold);
      b->setColour(TextButton::textColourOnId, bg);
    }
    pencil.setToggleState(true, dontSendNotification);
    undoLine.setEnabled(false);
    redoLine.setEnabled(false);
    line = proc.getLine();
  }
  void saveStroke(const lz::Envelope &old) {
    if (old.points == line.points)
      return;
    if (undoStack.size() >= 64)
      undoStack.erase(undoStack.begin());
    undoStack.push_back(old);
    redoStack.clear();
    commitLine();
  }
  void commitLine() {
    proc.setLine(line);
    proc.disarmTimeline();
    syncBtn.setButtonText("Place at cut");
    undoLine.setEnabled(!undoStack.empty());
    redoLine.setEnabled(!redoStack.empty());
    repaint();
  }
  void history(bool redo) {
    if (sculpting()) {
      shapeHistory(redo);
      return;
    }
    auto &from = redo ? redoStack : undoStack;
    auto &to = redo ? undoStack : redoStack;
    if (from.empty() || drawing)
      return;
    to.push_back(line);
    line = from.back();
    from.pop_back();
    commitLine();
  }
  void resetLine() {
    if (sculpting()) {
      oldSweep = sweep;
      sweep = {};
      storeSweep();
      return;
    }
    auto old = line;
    line = {};
    saveStroke(old);
    message("Volume line reset to 0 dB. Undo restores the previous shape.");
  }
  int lineX(int x) const { return jlimit(0, lz::Envelope::last, x - waveBounds().getX()); }
  float lineY(float gain) const {
    auto wave = waveBounds();
    return float(wave.getBottom() - 5) - float(wave.getHeight() - 10) * std::sqrt(gain * .5f);
  }
  float mouseGain(int y) const {
    if (std::abs(float(y) - lineY(1)) <= 2.f)
      return 1;
    auto wave = waveBounds();
    float v = jlimit(0.f, 1.f, float(wave.getBottom() - 5 - y) / float(wave.getHeight() - 10));
    return 2 * v * v;
  }
  void drawTo(const MouseEvent &e, bool begin) {
    int x = lineX(e.x);
    float gain = erase ? 1.f : mouseGain(e.y);
    if (begin) {
      previousX = x;
      previousGain = gain;
    }
    if (straight)
      line = originalLine;
    line.stroke(previousX, previousGain, x, gain);
    if (!straight) {
      previousX = x;
      previousGain = gain;
    }
    hoverX = x;
    proc.previewLine(line);
    repaint();
  }
  void mouseMove(const MouseEvent &e) override {
    bool over = waveBounds().contains(e.getPosition()) && !dirty;
    setMouseCursor(ruler().contains(e.getPosition()) ? MouseCursor::LeftRightResizeCursor
                   : over ? (drawMode() ? MouseCursor::CrosshairCursor : MouseCursor::DraggingHandCursor)
                          : MouseCursor::NormalCursor);
    int x = over && drawMode() ? lineX(e.x) : -1;
    if (x != hoverX) {
      hoverX = x;
      repaint();
    }
  }
  void mouseExit(const MouseEvent &) override {
    if (!drawing) {
      hoverX = -1;
      repaint();
    }
  }
  void paintWave(Graphics &g, Rectangle<int> wave) {
    Graphics::ScopedSaveState save(g);
    g.reduceClipRegion(wave);
    bool draw = fullWidth();
    double length = double(rendered.size()) / rendered.rate;
    double width = draw ? wave.getWidth() : wave.getWidth() * length / waveSpan();
    double left = draw ? wave.getX() : wave.getCentreX() - anchor * width / length;
    auto smooth = line.smooth();
    for (size_t i = 0; i < peaks.size(); ++i) {
      int x = int(left + double(i) * width / double(peaks.size()));
      if (!wave.contains(x, wave.getCentreY()))
        continue;
      auto bar = [&](float gain, Colour colour) {
        g.setColour(colour);
        float centre = float(wave.getCentreY());
        g.drawVerticalLine(x, centre - lz::Envelope::scale(peaks[i].second, gain) * 36 - .5f,
                           centre - lz::Envelope::scale(peaks[i].first, gain) * 36 + .5f);
      };
      if (draw)
        bar(1, Colour(0xff374555));
      bar(smooth.gain(i, peaks.size()), draw ? accent.withAlpha(.74f) : accent);
    }
    int hit = draw ? roundToInt(left + anchor * width / length) : wave.getCentreX();
    if (hit >= wave.getX() && hit <= wave.getRight()) {
      hit = jlimit(wave.getX() + 1, wave.getRight() - 2, hit);
      g.setColour(draw ? ink.withAlpha(.65f) : gold);
      g.drawVerticalLine(hit, float(wave.getY()), float(wave.getBottom()));
      g.setFont(11.f);
      g.drawText("CUT", hit > wave.getCentreX() ? hit - 30 : hit + 5, wave.getY() + 3, 28, 14,
                 Justification::centredLeft);
    }
    if (cursorSeconds >= 0 && cursorSeconds <= length) {
      int x = roundToInt(left + cursorSeconds * width / length);
      g.setColour(Colours::white);
      g.drawVerticalLine(x, float(wave.getY()), float(wave.getBottom()));
      g.fillEllipse(float(x - 3), float(wave.getY()), 7, 7);
    }
    if (sculpting()) {
      paintSweep(g);
      return;
    }
    if (!draw)
      return;
    const float zero = lineY(1);
    g.setColour(gold.withAlpha(.5f));
    for (int x = wave.getX(); x < wave.getRight(); x += 8)
      g.drawHorizontalLine(roundToInt(zero), float(x), float(x + 4));
    Path path;
    for (int i = 0; i <= lz::Envelope::last; ++i) {
      auto x = float(wave.getX() + i), y = lineY(line.points[size_t(i)]);
      if (i == 0)
        path.startNewSubPath(x, y);
      else
        path.lineTo(x, y);
    }
    g.setColour(bg.withAlpha(.9f));
    g.strokePath(path, PathStrokeType(4));
    g.setColour(gold);
    g.strokePath(path, PathStrokeType(2));
    if (hoverX >= 0) {
      float v = line.points[size_t(hoverX)];
      int x = wave.getX() + hoverX, y = roundToInt(lineY(v));
      g.fillEllipse(float(x - 4), float(y - 4), 8, 8);
      Rectangle<int> box(jlimit(wave.getX(), wave.getRight() - 143, x - 71), y < 150 ? y + 8 : y - 30, 143,
                         22);
      g.setColour(gold);
      g.fillRoundedRectangle(box.toFloat(), 5);
      g.setColour(bg);
      g.setFont(13.f);
      g.drawText(String(length * hoverX / lz::Envelope::last, 3) + " s   " +
                     (v == 0 ? String("Mute") : Decibels::toString(Decibels::gainToDecibels(v), 1)),
                 box, Justification::centred);
    } else {
      g.setColour(gold);
      g.setFont(11.f);
      g.drawText("0 dB", wave.getX() + 5, roundToInt(zero) - 17, 45, 15, Justification::centredLeft);
    }
  }
  bool lastWasClick = false;
  Rectangle<int> waveBounds() const { return {30, 112, 880, 80}; }
  double waveSpan() const {
    return dragWave
               ? dragSpan
               : 2.12 * std::max({.1, std::abs(anchor), std::abs(rendered.size() / rendered.rate - anchor)});
  }
  bool validCut() const {
    auto t = cutField.getText();
    return t.isNotEmpty() && t.containsAnyOf("0123456789") && std::isfinite(t.getDoubleValue()) &&
           std::abs(t.getDoubleValue()) < 864000.;
  }
  void makePeaks() {
    peaks.clear();
    if (rendered.empty())
      return;
    size_t n = std::min<size_t>(1000, rendered.size());
    peaks.resize(n);
    for (size_t i = 0; i < n; ++i) {
      float lo = 0, hi = 0;
      for (size_t j = i * rendered.size() / n; j < (i + 1) * rendered.size() / n; ++j) {
        lo = std::min({lo, rendered.l[j], rendered.r[j]});
        hi = std::max({hi, rendered.l[j], rendered.r[j]});
      }
      peaks[i] = {lo, hi};
    }
  }
  void finishLearning() {
    auto pair = proc.finishContext();
    learningContext = false;
    learn.setButtonText("Learn +/- 4s");
    if (pair.first.empty() || pair.second.empty()) {
      status.setText(
          "Insufficient coverage. Play across the full 8-second window; check routing and host time.",
          dontSendNotification);
      return;
    }
    analyse(std::move(pair));
  }
  Processor &proc;
  AudioFormatManager formats;
  std::unique_ptr<FileChooser> chooser;
  TextButton load, loadPad, clearFx, clearPad, match, capture, playBtn, stopBtn, exportBtn, variation;
  ComboBox mode, root, chord, octave, shape, reference;
  TextEditor cutField;
  TextButton markCut, learn, syncBtn;
  Label contextInfo;
  std::vector<std::pair<float, float>> peaks;
  int startRoot = -1, dragX = 0;
  double anchor = 0, dragAnchor = 0;
  bool anchorManual = false, dragWave = false, learningContext = false;
  Slider duration, padSeconds, blend, tone, air, gain;
  Label sourceInfo, padInfo, pitchInfo, status;
  lz::Audio rendered;
  lz::Pitch detected;
  lz::Root padDetected;
  unsigned seed = 42;
  bool dirty = true, capturing = false;
  void tag(Graphics &g, const String &s, int x, int y) {
    g.setColour(muted);
    g.setFont(Font(11.f, Font::bold));
    g.drawText(s, x, y, 300, 18, Justification::centredLeft);
  }
  void setupButton(TextButton &b, const String &t, std::function<void()> cb) {
    b.setButtonText(t);
    b.setColour(TextButton::buttonColourId, panel.brighter(.10f));
    b.setColour(TextButton::textColourOffId, ink);
    if (t == "Export WAV")
      b.setColour(TextButton::buttonColourId, Colour(0xff17766b));
    b.onClick = std::move(cb);
    addAndMakeVisible(b);
  }
  void setupSlider(Slider &s, double lo, double hi, double step, const String &suffix) {
    s.setRange(lo, hi, step);
    s.setColour(Slider::thumbColourId, accent);
    s.setSliderStyle(Slider::LinearHorizontal);
    s.setTextBoxStyle(Slider::TextBoxBelow, false, 90, 19);
    s.setTextValueSuffix(suffix);
    s.setColour(Slider::trackColourId, accent);
    s.setColour(Slider::textBoxTextColourId, ink);
    s.setColour(Slider::textBoxOutlineColourId, Colours::transparentBlack);
    s.onValueChange = [this] { changed(); };
    addAndMakeVisible(s);
  }
  lz::Settings controls() {
    lz::Settings s;
    s.mode = lz::Mode(jlimit(0, 10, mode.getSelectedId() - 1));
    s.transitionType = lz::Mode(jlimit(1, 10, shape.getSelectedId() - 1));
    s.startRoot = startRoot;
    s.root = jlimit(0, 11, root.getSelectedId() - 1);
    s.chord = jlimit(0, 2, chord.getSelectedId() - 1);
    s.octave = jlimit(2, 5, octave.getSelectedId() + 1);
    s.duration = duration.getValue();
    s.padSeconds = padSeconds.getValue();
    s.blend = blend.getValue();
    s.tone = tone.getValue();
    s.air = air.getValue();
    s.gain = gain.getValue();
    s.seed = seed;
    s.sweep = sweep;
    s.motion = motion.getValue();
    s.space = space.getValue();
    return s;
  }
  const bool app = proc.getBusCount(true) == 0;
  TextButton storeA, compare, resetHit, music, analyseBtn, mixBtn, drag;
  ComboBox presets, beats;
  Slider motion, space, bpm, musicCut;
  lz::Settings saved;
  int savedBeats = 1;
  double savedTempo = 120, savedAnchor = 0;
  bool savedManual = false;
  File song, lastDrag;
  lz::Audio before, after;
  bool draggingFile = false;
  double dragSpan = 0;
  int pendingPlay = 0, countdown = 0;
  unsigned generation = 0, running = 0;
  std::future<lz::Audio> task;
  void initialise() {
    for (auto *c : {static_cast<Component *>(&music), static_cast<Component *>(&musicCut),
                    static_cast<Component *>(&analyseBtn)})
      c->setVisible(app);
    for (Component *c :
         std::initializer_list<Component *>{&reference, &cutField, &markCut, &learn, &syncBtn, &capture})
      c->setVisible(!app);
    if (app)
      contextInfo.setText("Optional: open a song, set the cut in seconds and match.", dontSendNotification);
    duration.onValueChange = [this] {
      beats.setSelectedId(1, dontSendNotification);
      changed();
    };
    playBtn.setColour(TextButton::buttonColourId, accent);
    playBtn.setColour(TextButton::textColourOffId, bg);
    for (auto *child : getChildren())
      if (dynamic_cast<Button *>(child))
        child->setWantsKeyboardFocus(false);
    setSize(940, 674);
    refresh();
    apply(proc.getSettings());
    message("Draw volume on the wave. Shift = straight line    /    Right drag = erase    /    Space = play "
            "or pause");
    startTimerHz(25);
  }
  void message(const String &t) { status.setText(t, dontSendNotification); }
  void preset(int n) {
    if (n < 1 || n > 9)
      return;
    auto s = controls();
    using M = lz::Mode;
    struct Patch {
      M kind;
      double seconds, body, noise, pan, room;
      int oct;
    };
    const Patch patches[] = {{M::Swoosh, .52, .21, .92, .89, .16, 3},
                             {M::Swell, 2.4, .48, .21, -.35, .67, 3},
                             {M::Riser, 4, .86, .54, .24, .2, 4},
                             {M::Impact, 1.8, .93, .29, 0, .52, 2},
                             {M::ReverseImpact, 1.4, .66, .68, -.54, .48, 3},
                             {M::SubDrop, 2.7, .98, .12, 0, .06, 4},
                             {M::Braam, 3, .84, .21, .38, .72, 3},
                             {M::Transition, 3, .51, .28, .6, .58, 3},
                             {M::Pad, 8, .6, .1, 0, .55, 3}};
    auto p = patches[n - 1];
    s.mode = p.kind;
    s.sweep = {};
    s.duration = p.seconds;
    s.tone = p.body;
    s.air = p.noise;
    s.motion = p.pan;
    s.space = p.room;
    s.octave = p.oct;
    s.transitionType = M::Riser;
    s.padSeconds = 8;
    s.blend = .85;
    anchorManual = false;
    beats.setSelectedId(1, dontSendNotification);
    presets.setSelectedId(0, dontSendNotification);
    apply(s);
    listen(false);
  }
  void syncLength() {
    if (!duration.isEnabled())
      return;
    int n = beats.getSelectedId();
    if (n < 2)
      return;
    duration.setValue(60. * (1 << (n - 2)) / bpm.getValue(), dontSendNotification);
    changed();
  }
  bool needsSource() { return mode.getSelectedId() == 1 && proc.source.empty(); }
  void changed() {
    dirty = true;
    ++generation;
    countdown = 4;
    pendingPlay = 0;
    proc.stop();
    proc.disarmTimeline();
    syncBtn.setButtonText("Place at cut");
    auto s = controls();
    proc.putSettings(s);
    bool transition = s.mode == lz::Mode::Transition;
    bool synth = s.mode != lz::Mode::Tune && s.mode != lz::Mode::Pad && (!transition || proc.source.empty());
    bool synthPad = s.mode == lz::Mode::Pad || (transition && proc.pad.empty());
    chord.setEnabled(synthPad);
    octave.setEnabled(synth || synthPad);
    sculpt.setEnabled(synth);
    if (!synth && sculpting())
      setTool(true);
    updateTools();
    shape.setEnabled(transition);
    duration.setEnabled(synth);
    beats.setEnabled(synth);
    bpm.setEnabled(synth);
    padSeconds.setEnabled(s.mode == lz::Mode::Pad || (transition && proc.pad.empty()));
    blend.setEnabled(transition);
    tone.setEnabled(synth);
    air.setEnabled(synth);
    for (auto *b : {&drag, &exportBtn, &syncBtn, &resetHit})
      b->setEnabled(false);
    if (needsSource())
      message("Load an FX sample or choose another sound.");
    repaint();
  }
  void align() {
    if (!anchorManual)
      anchor = lz::hitOffset(controls(), rendered.size() / rendered.rate,
                             proc.source.empty() ? 0. : proc.source.size() / proc.source.rate);
  }
  void tick() {
    if (app && !keyWindow && isShowing()) {
      keyWindow = getTopLevelComponent();
      keyWindow->addKeyListener(this);
      if (!hasKeyboardFocus(true))
        grabKeyboardFocus();
    }
    auto t = proc.transport();
    auto label = t.paused ? "Resume  /  Space" : t.active ? "Pause  /  Space" : "Play  /  Space";
    if (playBtn.getButtonText() != label)
      playBtn.setButtonText(label);
    double next = t.active ? t.time - leadIn : -1.;
    if (next != cursorSeconds || t.active) {
      clockLabel.setText(String(t.time, 3) + " s", dontSendNotification);
      cursorSeconds = next;
      repaint(ruler().getUnion(waveBounds()));
    }
    if (spaceHeld && !KeyPress::isKeyCurrentlyDown(KeyPress::spaceKey))
      spaceHeld = false;
    if (task.valid()) {
      if (task.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
      try {
        auto result = task.get();
        if (running != generation)
          return;
        rendered = std::move(result);
        if (rendered.empty())
          throw std::runtime_error("No audio rendered.");
        makePeaks();
        align();
        dirty = false;
        for (auto *b : {&drag, &exportBtn, &syncBtn, &resetHit})
          b->setEnabled(true);
        repaint();
        if (pendingPlay == 3 || pendingPlay == 4) {
          leadIn = 0;
          proc.play(rendered, &line, pendingPlay == 3, resumeAt);
          pendingPlay = 0;
        } else if (pendingPlay)
          listen(pendingPlay == 2);
      } catch (const std::exception &e) {
        pendingPlay = 0;
        message(e.what());
      }
      return;
    }
    if (!dirty || needsSource() || capturing || learningContext || countdown <= 0 || --countdown > 0)
      return;
    running = generation;
    auto s = controls();
    try {
      task = std::async(
          std::launch::async,
          [s, fx = (s.mode == lz::Mode::Tune || s.mode == lz::Mode::Transition) ? proc.source : lz::Audio{},
           pad = s.mode == lz::Mode::Transition ? proc.pad : lz::Audio{}] { return lz::render(s, fx, pad); });
    } catch (const std::exception &e) {
      message(e.what());
    }
  }
  void listen(bool mix) {
    if (needsSource() || capturing || learningContext) {
      message("Load a sample or finish recording first.");
      return;
    }
    if (dirty) {
      pendingPlay = mix ? 2 : 1;
      countdown = 1;
      return;
    }
    pendingPlay = 0;
    leadIn = mix ? std::max(0., double(before.size()) / before.rate - anchor) : 0.;
    if (mix)
      proc.play(lz::audition(line.apply(rendered), anchor, before, after));
    else
      proc.play(rendered, &line);
    syncBtn.setButtonText("Place at cut");
    message(mix ? "Monitoring with reference music. Only the effect is exported."
                : "Playing effect only. Drag WAV out to your editor or export a copy.");
  }
  String filename() {
    return File::createLegalFileName("LZ-" + mode.getText().replace(" ", "-") + "-" +
                                     keys[root.getSelectedId() - 1].upToFirstOccurrenceOf(" ", false, false) +
                                     "-v" + String(seed) + "-hit" + String(roundToInt(anchor * 1000)) + "ms");
  }
  void analyse(std::pair<lz::Audio, lz::Audio> pair) {
    before = std::move(pair.first);
    after = std::move(pair.second);
    auto a = lz::analyzeContext(before), b = lz::analyzeContext(after);
    auto name = [](const lz::ContextAnalysis &x) {
      return x.tonal() ? keys[x.root] + (x.chord == 1   ? " minor"
                                         : x.chord == 2 ? " major"
                                                        : " root")
                       : String("uncertain");
    };
    auto pulse = a.rhythmic() ? a : b;
    if (pulse.rhythmic())
      bpm.setValue(pulse.bpm, dontSendNotification);
    contextInfo.setText("Before  " + name(a) + "     /     After  " + name(b) + "     /     " +
                            (pulse.rhythmic() ? String(pulse.bpm, 1) + " BPM" : String("No clear beat")),
                        dontSendNotification);
    apply(lz::matchContext(controls(), a, b));
    syncLength();
    mixBtn.setEnabled(true);
    message("Choose beats for tempo sync. With music previews the cut. WAV contains FX only.");
  }
  void invalidateMusic() {
    mixBtn.setEnabled(false);
    proc.stop();
    pendingPlay = 0;
    contextInfo.setText(song.getFileName() + "   /   Set cut time and click Match at cut",
                        dontSendNotification);
  }
  void openMusic(const File &file) {
    std::unique_ptr<AudioFormatReader> reader(formats.createReaderFor(file));
    if (!reader || reader->sampleRate < 8000 || reader->sampleRate > 192000 ||
        reader->lengthInSamples < reader->sampleRate * .5) {
      message("Choose a readable song of at least half a second.");
      return;
    }
    song = file;
    auto len = reader->lengthInSamples / reader->sampleRate;
    musicCut.setRange(.1, len - .1, .001);
    musicCut.setValue(len * .5, dontSendNotification);
    musicCut.setEnabled(true);
    analyseBtn.setEnabled(true);
    invalidateMusic();
  }
  void matchMusic() {
    std::unique_ptr<AudioFormatReader> r(formats.createReaderFor(song));
    if (!r) {
      message("Reopen the music file.");
      return;
    }
    if (r->sampleRate < 8000 || r->sampleRate > 192000) {
      message("Invalid sample rate.");
      return;
    }
    auto cut = std::llround(musicCut.getValue() * r->sampleRate);
    auto window = std::llround(4 * r->sampleRate);
    auto read = [&](int64 start, int64 end) {
      int n = int(end - start);
      if (n < 1)
        throw std::runtime_error("Cut outside music. Reopen file.");
      AudioBuffer<float> data(2, n);
      data.clear();
      if (!r->read(&data, 0, n, start, true, true))
        throw std::runtime_error("Music decode failed.");
      lz::Audio a;
      a.rate = r->sampleRate;
      auto l = data.getReadPointer(0), right = data.getReadPointer(r->numChannels > 1 ? 1 : 0);
      a.l.assign(l, l + n);
      a.r.assign(right, right + n);
      return a;
    };
    try {
      analyse({read(std::max(0LL, cut - window), cut),
               read(cut, std::min<int64>(r->lengthInSamples, cut + window))});
    } catch (const std::exception &e) {
      message(e.what());
    }
  }
  void chooseMusic() {
    chooser = std::make_unique<FileChooser>("Music around the cut", File{},
                                            "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
    chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                         [safe = Component::SafePointer<Editor>(this)](const FileChooser &fc) {
                           if (safe && fc.getResult().existsAsFile())
                             safe->openMusic(fc.getResult());
                         });
  }
  void importFile(const File &file, bool isPad) {
    auto a = readAudio(file);
    if (isPad) {
      proc.pad = std::move(a);
      proc.padName = file.getFileName();
      mode.setSelectedId(5, dontSendNotification);
    } else {
      proc.source = std::move(a);
      proc.sourceName = file.getFileName();
      mode.setSelectedId(1, dontSendNotification);
    }
    anchorManual = false;
    refresh();
    changed();
    if (isPad)
      matchPad();
    else
      message("Sample loaded. Select the key or choose FX + Pad transition.");
  }
  bool isInterestedInFileDrag(const StringArray &files) override { return files.size() == 1; }
  void filesDropped(const StringArray &files, int, int y) override {
    if (files.isEmpty())
      return;
    try {
      if (app && y >= 486 && y < 580)
        openMusic(File(files[0]));
      else
        importFile(File(files[0]), y >= 444 && y < 480);
    } catch (const std::exception &e) {
      message(e.what());
    }
  }
  void refresh() {
    detected = lz::endPitch(proc.source);
    padDetected = lz::padRoot(proc.pad);
    sourceInfo.setText(proc.source.empty() ? "No source FX loaded"
                                           : proc.sourceName + "   /   " +
                                                 String(proc.source.size() / proc.source.rate, 2) + " s",
                       dontSendNotification);
    padInfo.setText(proc.pad.empty() ? "No reference pad (synthesized pad will be used)"
                                     : proc.padName + "   /   " +
                                           (padDetected.note >= 0 && padDetected.confidence >= .12
                                                ? keys[padDetected.note] + " root candidate"
                                                : "Root uncertain"),
                    dontSendNotification);
    refreshPitch();
  }
  void refreshPitch() {
    String s = "Target: " + keys[jlimit(0, 11, root.getSelectedId() - 1)] + "   |   ";
    if (proc.source.empty() || (mode.getSelectedId() != 1 && mode.getSelectedId() != 5))
      s += needsSource() ? "Load FX to tune" : "Synthesized sound";
    else if (detected.tonal())
      s += "Detected end: " + String(lz::noteName(detected.midi)) + " (" + String(detected.hz, 1) +
           " Hz)   |   Shift: " + String(lz::correction(detected, root.getSelectedId() - 1), 2) +
           " semitones";
    else
      s += "No reliable tonal end detected - pitch preserved";
    pitchInfo.setText(s, dontSendNotification);
  }
  void matchPad() {
    if (padDetected.note >= 0 && padDetected.confidence >= .12) {
      root.setSelectedId(padDetected.note + 1, sendNotificationSync);
      status.setText("Matched reference root candidate; verify by ear for complex chords.",
                     dontSendNotification);
    } else
      status.setText("Reference root uncertain. Automatic match not applied.", dontSendNotification);
  }
  lz::Audio readAudio(const File &f) {
    std::unique_ptr<AudioFormatReader> reader(formats.createReaderFor(f));
    if (!reader)
      throw std::runtime_error("Unsupported or unreadable file");
    if (reader->sampleRate < 8000 || reader->sampleRate > 192000 || reader->lengthInSamples < 1 ||
        reader->lengthInSamples > reader->sampleRate * 60)
      throw std::runtime_error("Import 0-60 seconds at 8-192 kHz");
    int n = int(reader->lengthInSamples);
    AudioBuffer<float> b(2, n);
    b.clear();
    if (!reader->read(&b, 0, n, 0, true, true))
      throw std::runtime_error("Audio decode failed");
    lz::Audio a;
    a.rate = reader->sampleRate;
    a.l.assign(b.getReadPointer(0), b.getReadPointer(0) + n);
    if (reader->numChannels == 1)
      a.r = a.l;
    else
      a.r.assign(b.getReadPointer(1), b.getReadPointer(1) + n);
    return a;
  }
  void choose(bool isPad) {
    chooser = std::make_unique<FileChooser>(isPad ? "Select a reference pad" : "Select FX audio", File{},
                                            "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
    Component::SafePointer<Editor> safe(this);
    chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                         [safe, isPad](const FileChooser &fc) {
                           if (safe == nullptr)
                             return;
                           auto file = fc.getResult();
                           if (!file.existsAsFile())
                             return;
                           try {
                             safe->importFile(file, isPad);
                           } catch (const std::exception &e) {
                             safe->status.setText(String(e.what()), dontSendNotification);
                           }
                         });
  }
  void finishCapture() {
    auto a = proc.finishCapture();
    capturing = false;
    capture.setButtonText("Capture input");
    if (a.empty()) {
      status.setText("No host audio captured. Start playback first.", dontSendNotification);
      return;
    }
    proc.source = std::move(a);
    proc.sourceName = "Captured host audio";
    mode.setSelectedId(1, dontSendNotification);
    refresh();
    changed();
    status.setText("Capture analyzed. Ready to render.", dontSendNotification);
  }
  void timerCallback() override {
    tick();
    if (learningContext) {
      if (proc.contextReady.load()) {
        finishLearning();
        return;
      }
      status.setText("Learning music context: " + String(proc.contextProgress.load() * 100, 0) + "%   |   " +
                         (proc.hostValid.load() ? String("Host time available") : String("No host time")),
                     dontSendNotification);
      return;
    }
    if (capturing) {
      if (proc.captureReady.load()) {
        finishCapture();
        return;
      }
      status.setText("Capturing host input: " + String(proc.captureCount.load() / proc.sr.load(), 1) +
                         " / 60 s",
                     dontSendNotification);
    }
  }
  void exportWav() {
    if (dirty || rendered.empty())
      return;
    chooser = std::make_unique<FileChooser>(
        "Export 24-bit WAV",
        File::getSpecialLocation(File::userDocumentsDirectory).getNonexistentChildFile(filename(), ".wav"),
        "*.wav");
    Component::SafePointer<Editor> safe(this);
    chooser->launchAsync(
        FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles |
            FileBrowserComponent::warnAboutOverwriting,
        [safe, clip = std::make_shared<lz::Audio>(line.apply(rendered))](const FileChooser &fc) {
          if (safe == nullptr)
            return;
          auto f = fc.getResult();
          if (f == File{})
            return;
          try {
            f = f.withFileExtension("wav");
            lz::writeWav(*clip, f.getFullPathName().toStdString());
            safe->status.setText("Saved: " + f.getFileName() + " - import into Resolve.",
                                 dontSendNotification);
          } catch (const std::exception &e) {
            safe->status.setText(String(e.what()), dontSendNotification);
          }
        });
  }
};
AudioProcessorEditor *Processor::createEditor() { return new Editor(*this); }
} // namespace
juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() { return new Processor(); }
