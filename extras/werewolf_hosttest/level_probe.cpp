// Measures per-filter-type output level of one voice (saw, C3) to calibrate make-up gains.
#include "ww_dsp.h"
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <initializer_list>
int main() {
    wdsp::init(48000);
    const char* nm[] = {"LADDER", "MS20", "LP12", "BP12", "HP12"};
    for (float cut : {700.0f, 450.0f}) for (float res : {0.0f, 0.5f, 0.9f}) for (float drv : {0.0f, 0.6f}) {
        printf("cut %4.0f res %.1f drv %.1f :", cut, res, drv);
        for (int ft = 0; ft < 5; ft++) {
            wdsp::PartDSP p; p.fType = ft; p.cutM = 15.5f + cut * 0.1196f; p.res = res; p.drive = drv;
            p.o1Lvl = 0.8f; p.o2Lvl = 0.6f; p.o2Semi = 0.07f; p.fEnvAmt = 0; p.aA = wdsp::attCoef(0.002f);
            p.aS = 1.0f; p.aD = 0.001f; p.velAmp = 0; p.level = 1.0f; p.drift = 0;
            wdsp::VoiceDSP v; wdsp::voiceInit(v, 3);
            wdsp::voiceNoteOn(v, p, 48, 1.0f, true, false);
            static int32_t L[48000], R[48000]; memset(L, 0, sizeof L); memset(R, 0, sizeof R);
            for (int b = 0; b < 48000 / 128; b++) wdsp::voiceRender(v, p, L + b * 128, R + b * 128, 128);
            double s = 0, pk = 0; for (int i = 4800; i < 48000; i++) { double x = L[i] / 32768.0 * 1.4142; s += x * x; if (fabs(x) > pk) pk = fabs(x); }
            printf("  %s %5.1fdB/%4.2f", nm[ft], 10 * log10(s / 43200), pk);
        }
        printf("\n");
    }
}
