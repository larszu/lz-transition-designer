# Fairlight context design

## Host boundary
Blackmagic documents third-party VST and AU effects and external processing:
https://www.blackmagicdesign.com/products/davinciresolve/fairlight
Resolve audio-effects manual: https://docs.imaster.org/davinci-resolve-21-manual/part-13-fairlight/ch.-180-audio-effects
JUCE playhead fields are optional: https://docs.juce.com/master/classjuce_1_1AudioPlayHead_1_1PositionInfo.html

A VST3 receives blocks of main input and any explicitly enabled auxiliary buses, not a database of clips. Our optional stereo/mono Music Reference sidechain allows music bus analysis without copying music into the FX track. Capturing a four-second region before and after a marked cut requires playing that region once. The sample-indexed capture uses bounded storage; DSP analysis and render are done on the message thread, never the audio callback.

Context matching is heuristic: harmonic root candidate, chord third where sufficiently strong, reference RMS. Destination has priority; previous root determines generated riser start. No confident pitch means retain current target. Captured reference audio is not part of generated output.

## Verification checklist (actual Resolve host)
- Both platform VST3 builds scan as a stereo audio effect; mono supported.
- Main signal is unchanged when idle; music sidechain does not leak to output.
- Route one music bus with C then G and learn across the transition, inspect reported candidates.
- Test silence/noise and seek/loop duplicate blocks; incomplete windows must fail rather than guess.
- Place effect at cut; test rewind, playback from middle, scrubbing, bounce, timecode offset and 25/50 fps projects.
- Test dedicated FX track with a silent clip, plugin editor closure and sample-rate changes.
- Export WAV and verify placement relative to the cut. Session placement is not yet project-persistent.

## Reuse policy
Use permissive libraries with notices. Signalsmith Stretch (MIT) is a suitable replacement for the existing prototype pitch shifter; PADsynth's public-domain algorithm and RVRSE's MIT code are candidates. Do not copy GPL source into an unlicensed proprietary project. Third-party integration must be tested separately.
