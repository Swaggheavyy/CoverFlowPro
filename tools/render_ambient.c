/* render_ambient.c - 1.6.0: render the built-in music stations to WAV files
 * (to listen to them on a PC) and print their levels and speed.
 *
 *   cc -O2 -Isrc/core -o build-host/render_ambient tools/render_ambient.c src/core/ambient.c -lm
 *   build-host/render_ambient <outdir> [seconds] [seed]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "ambient.h"

static void put32(FILE *f, unsigned v) { fputc(v & 255, f); fputc((v >> 8) & 255, f); fputc((v >> 16) & 255, f); fputc((v >> 24) & 255, f); }
static void put16(FILE *f, unsigned v) { fputc(v & 255, f); fputc((v >> 8) & 255, f); }

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    float secs = argc > 2 ? (float)atof(argv[2]) : 60.0f;
    unsigned seed = argc > 3 ? (unsigned)strtoul(argv[3], NULL, 10) : 12345u;
    int st;
    static float buf[4096 * 2];
    for (st = 0; st < ambient_station_count(); st++) {
        char path[512], nm[64];
        FILE *f;
        unsigned frames = 0, i;
        double sum = 0.0, sumL = 0.0, sumR = 0.0, peak = 0.0, dc = 0.0;
        clock_t c0;
        int k;
        snprintf(nm, sizeof(nm), "%s", ambient_station_name(st));
        for (k = 0; nm[k]; k++) if (nm[k] == ' ') nm[k] = '_';
        snprintf(path, sizeof(path), "%s/%02d_%s.wav", dir, st + 1, nm);
        f = fopen(path, "wb");
        if (!f) { perror(path); return 1; }
        fwrite("RIFF\0\0\0\0WAVEfmt ", 1, 16, f);
        put32(f, 16); put16(f, 1); put16(f, 2); put32(f, AMB_RATE); put32(f, AMB_RATE * 4); put16(f, 4); put16(f, 16);
        fwrite("data\0\0\0\0", 1, 8, f);
        ambient_start(st, seed + (unsigned)st * 7919u, secs);
        c0 = clock();
        for (;;) {
            int n = ambient_render(buf, 4096);
            if (n <= 0) break;
            for (i = 0; i < (unsigned)n * 2; i++) {
                float v = buf[i];
                int s = (int)lrintf(v * 32767.0f);
                if (s > 32767) s = 32767;
                if (s < -32768) s = -32768;
                put16(f, (unsigned)(s & 0xFFFF));
                sum += (double)v * v; dc += v;
                if (i & 1) sumR += (double)v * v; else sumL += (double)v * v;
                if (fabs(v) > peak) peak = fabs(v);
            }
            frames += (unsigned)n;
        }
        {
            double cpu = (double)(clock() - c0) / CLOCKS_PER_SEC;
            long end = ftell(f);
            fseek(f, 4, SEEK_SET); put32(f, (unsigned)(end - 8));
            fseek(f, 40, SEEK_SET); put32(f, frames * 4u);
            fclose(f);
            printf("%-14s %6.1f s  rms %.3f (%.1f dBFS)  L %.3f R %.3f  peak %.3f  dc %+.4f  notes %u  render %.2fx realtime\n",
                   ambient_station_name(st), frames / (double)AMB_RATE, sqrt(sum / (frames * 2.0)), 20.0 * log10(sqrt(sum / (frames * 2.0)) + 1e-12),
                   sqrt(sumL / frames), sqrt(sumR / frames), peak, dc / (frames * 2.0), ambient_notes(),
                   (frames / (double)AMB_RATE) / (cpu > 1e-6 ? cpu : 1e-6));
        }
    }
    return 0;
}
