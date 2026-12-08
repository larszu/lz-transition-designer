# Generated WAV examples

Download the WAV examples artifact from a successful GitHub Actions build, or run locally:

```sh
cmake -S . -B build-dsp -DLZ_BUILD_PLUGIN=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-dsp --config Release
./build-dsp/lz_dsp_tests Examples
```

This generates the original C4 and shifted G3 test signals, the G-minor pad and a G-minor transition. The audio is synthesized by the project; no sample library is required.
