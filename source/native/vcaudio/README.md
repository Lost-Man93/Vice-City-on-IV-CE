# VCAudio: VCCore's own audio player (replaces bass.dll)

Added 2026-12-02 in the plugin consolidation (`local/integration-2026-12-02/PLAN.md`, step 3c). VCMusic and Project
Thunder used BASS 2.4.18 (Un4seen, proprietary; `plugins/VCMusic/bass.dll`). `vcaudio.c` implements exactly the
part of the BASS API they call, with BASS's signatures and behaviour. Both modules get the functions from
`vca_proc("BASS_...")` instead of `GetProcAddress` on `bass.dll`; no other code changed.

## What it does

- **Formats:** MP3 through [minimp3](https://github.com/lieff/minimp3) (CC0; `dependencies/minimp3-48e3a08`, files
  unchanged). WAV PCM 8/16/24/32-bit and float.
- **Opening a file:** files are memory-mapped, so a 9 MB track opens instantly. Memory streams are used in place,
  as BASS does.
- **Gapless MP3:** like BASS, it drops the LAME/Xing info frame, the encoder delay and the end padding. When a file
  gives no delay, it drops the decoder's 529 samples.
- **Per-channel processing:** FX and DSP run on the channel's own data and rate, higher priority first. Then a
  4-point Hermite resampler converts to 48 kHz, and volume and pan are applied: BASS's linear pan, with mono at full
  level on both sides at pan 0. Volume slides keep running while a channel is paused.
- **Output:** XAudio2, one 48 kHz stereo float voice, 20 ms blocks, 4 queued. `BASS_CONFIG_BUFFER` reports 80 ms;
  the controller-speaker tap uses that to line the pad up with the TV. Device 0 ("no sound") keeps real time with
  no output, for tests.
- **DX8 effects** (Project Thunder): PARAMEQ, ECHO and I3DL2REVERB, with DirectX 8's parameter ranges and
  defaults. A PARAMEQ centre above a third of the channel's rate is refused, as DX8 refuses it.
  - BASS ran these through Windows' DirectX effect DMOs. Wine/Proton's version passes audio through unchanged:
    measured on GE-Proton 11-12 and Proton-CachyOS 11.0, the output was bit-identical with and without the effects.
  - The user chose to add them (2026-12-02, "Add the effects"), so thunder is muffled indoors and with distance and
    echoes between buildings, as designed and as on Windows.
  - The I3DL2 reverb is an implementation of the I3DL2 model, not Microsoft's code: a room-HF filter, pre-delay,
    early reflections, then a 4-line feedback delay network whose decay time and HF ratio follow the parameters.

## Tests

The tests run under Wine on the user's Proton-CachyOS, in `local/integration-2026-12-02/fixtures`.

**`t_vcaudio.c`**:

- **Against the official `bass.dll`:**
  - all 33 MP3s (8 music, 25 thunder) decode to the same length, at zero offset, with 134–142 dB SNR;
  - the VC2002 WAV is bit-identical.
- **Effects:**
  - EQ −12 dB at 3.5 kHz measures −12.00 dB;
  - the 9 kHz band is refused at 22.05 kHz;
  - the echo lands at the exact delay, wet level and feedback;
  - the reverb decays at its set time.
- **Playback:**
  - Init once, then ALREADY;
  - the DSP tap gets real-time data;
  - pause, volume slides, freeing a channel, and AUTOFREE at the end of a stream.

**`t_xaudio.c`:** the real XAudio2 output plays in real time (silent).

**`t_thunder.cpp`:** Project Thunder through this player, including its exact echo, reverb and muffling settings.
