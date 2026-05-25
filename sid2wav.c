// sid2wav — render a .SID file to .WAV using libcRSID
// Usage: sid2wav input.sid output.wav [seconds]

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef CRSID_PLATFORM_PC
 #define CRSID_PLATFORM_PC
#endif

#include "libcRSID/libcRSID.h"

// WAV header (44 bytes, PCM 16-bit stereo)
static void writeWavHeader(FILE *f, int sampleRate, int numSamples) {
    int numChannels = 2;
    int bitsPerSample = 16;
    int byteRate = sampleRate * numChannels * bitsPerSample / 8;
    int blockAlign = numChannels * bitsPerSample / 8;
    int dataSize = numSamples * blockAlign;
    int chunkSize = 36 + dataSize;

    fwrite("RIFF", 1, 4, f);
    fwrite(&chunkSize, 4, 1, f);
    fwrite("WAVE", 1, 4, f);
    fwrite("fmt ", 1, 4, f);
    int subchunk1Size = 16;
    fwrite(&subchunk1Size, 4, 1, f);
    short audioFormat = 1; // PCM
    fwrite(&audioFormat, 2, 1, f);
    short nc = numChannels;
    fwrite(&nc, 2, 1, f);
    fwrite(&sampleRate, 4, 1, f);
    fwrite(&byteRate, 4, 1, f);
    short ba = blockAlign;
    fwrite(&ba, 2, 1, f);
    short bps = bitsPerSample;
    fwrite(&bps, 2, 1, f);
    fwrite("data", 1, 4, f);
    fwrite(&dataSize, 4, 1, f);
}

int main(int argc, char *argv[]) {
    if (argc < 3) {
        fprintf(stderr, "usage: sid2wav input.sid output.wav [seconds]\n");
        return 1;
    }

    char *inputPath = argv[1];
    char *outputPath = argv[2];
    int seconds = 60;
    if (argc > 3) seconds = atoi(argv[3]);
    if (seconds <= 0) seconds = 60;

    int sampleRate = 44100;

    // Read SID file
    FILE *fin = fopen(inputPath, "rb");
    if (!fin) {
        fprintf(stderr, "error: cannot open %s\n", inputPath);
        return 1;
    }
    fseek(fin, 0, SEEK_END);
    long fileSize = ftell(fin);
    fseek(fin, 0, SEEK_SET);
    unsigned char *fileData = malloc(fileSize);
    fread(fileData, 1, fileSize, fin);
    fclose(fin);

    // Init cRSID. Audio init may fail (no sound card) but we only
    // need the C64 emulation, not sound output. Init with buflen=0
    // to signal we don't need audio playback, then force the C64
    // instance regardless of return value.
    void *result = cRSID_init(sampleRate, 0);
    (void)result; // may be NULL if audio init fails — that's OK
    cRSID.CLImode = 1;

    cRSID_SIDheader *header = cRSID_processSIDfileData(fileData, fileSize);
    if (!header) {
        fprintf(stderr, "error: failed to process SID file\n");
        free(fileData);
        return 1;
    }

    cRSID_initSIDtune(header, 1);

    // Generate samples
    int totalSamples = sampleRate * seconds;
    FILE *fout = fopen(outputPath, "wb");
    if (!fout) {
        fprintf(stderr, "error: cannot create %s\n", outputPath);
        free(fileData);
        return 1;
    }

    writeWavHeader(fout, sampleRate, totalSamples);

    fprintf(stderr, "rendering %d seconds (%d samples) at %d Hz...\n",
            seconds, totalSamples, sampleRate);

    for (int i = 0; i < totalSamples; i++) {
        cRSID_Output sample = cRSID_generateSample();
        // Clamp to 16-bit range
        short left = (short)(sample.L > 32767 ? 32767 : (sample.L < -32768 ? -32768 : sample.L));
        short right = (short)(sample.R > 32767 ? 32767 : (sample.R < -32768 ? -32768 : sample.R));
        fwrite(&left, 2, 1, fout);
        fwrite(&right, 2, 1, fout);
    }

    fclose(fout);
    free(fileData);

    fprintf(stderr, "wrote %s\n", outputPath);
    return 0;
}
