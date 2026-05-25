# cRSID

Integer-only C64 SID chip emulator and player by Hermit (Mihaly Horvath).

Emulates the 6510 CPU, SID (6581/8580), CIA, and VIC chips for accurate
playback of SID music files. Supports up to 4 SID chips, stereo output,
and sinc-based resampling.

See [README.txt](README.txt) for the original documentation.

## Building

```bash
# GUI + external SDL 1.2
make bin

# CLI only (ALSA, no SDL dependency)
make cli

# GUI with bundled SDL source (no packages needed beyond X11/ALSA)
make intSDL

# Shared and static libraries
make libs
```

## sid2wav — offline WAV rendering

Renders a SID file to a WAV file using libcRSID's sample generator.
No audio hardware required — works on headless servers.

```bash
gcc -o sid2wav sid2wav.c libcRSID/libcRSID.c \
    -DCRSID_PLATFORM_PC -DLINUX -DUSING_AUDIO_LIBRARY__ALSA=1 \
    -std=gnu99 -O2 -lm -lasound

./sid2wav input.sid output.wav [seconds]
```

Default duration is 60 seconds. ALSA init warnings on headless systems
are harmless — the emulation runs without audio output.

## License

WTFPL — "Do what the frick you want with this code, but it would be
nice mentioning me as the original author." — Hermit (Mihaly Horvath)
