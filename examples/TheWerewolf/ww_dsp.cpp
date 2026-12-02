// =====================================================================================
//  THE WEREWOLF  -  Zombi SS          ww_dsp.cpp : voice + master DSP (float)
// =====================================================================================
#include "ww_dsp.h"

namespace wdsp {

float SINE_T[1025];
float CUT_G[CUT_LUT_N];
float CUT_GL[CUT_LUT_N];
static float s_sr = 48000.0f;
static float s_phK = 4294967296.0f / 48000.0f;   // Hz -> phase increment

float sampleRate() { return s_sr; }

void init(float sr) {
    s_sr  = sr;
    s_phK = 4294967296.0f / sr;
    for (int i = 0; i <= 1024; i++) SINE_T[i] = (float)sin(2.0 * M_PI * (double)i / 1024.0);
    for (int i = 0; i < CUT_LUT_N; i++) {
        double m = (double)i / CUT_LUT_RES;
        double f = 440.0 * pow(2.0, (m - 69.0) / 12.0);
        if (f > 0.49 * sr) f = 0.49 * sr;
        double g = tan(M_PI * f / sr);
        CUT_G[i]  = (float)g;
        CUT_GL[i] = (float)(g / (1.0 + g));
    }
}

float envCoef(float t) {
    if (t < 0.0005f) t = 0.0005f;
    return 1.0f - expf(-4.6f / (t * s_sr));
}
float attCoef(float t) {
    if (t < 0.0005f) t = 0.0005f;
    return 1.0f - expf(-1.609f / (t * s_sr));
}

// ------------------------------------------------------------------------- oscillators
static inline float oscWave(uint8_t w, float t, float dt, float pw) {
    switch (w) {
        case W_SAW:
            return 2.0f * t - 1.0f - polyblep(t, dt);
        case W_SQR: {
            float y = (t < pw) ? 1.0f : -1.0f;
            y += polyblep(t, dt);
            float t2 = t - pw;
            if (t2 < 0.0f) t2 += 1.0f;
            y -= polyblep(t2, dt);
            return y - (2.0f * pw - 1.0f);          // remove pulse DC (keeps headroom)
        }
        case W_TRI:
            return 1.0f - 4.0f * fabsf(t - 0.5f);  // harmonics fall 12 dB/oct: aliasing negligible
        default:
            return sineTab(t);
    }
}

void voiceInit(VoiceDSP& v, uint32_t seed) {
    v = VoiceDSP();
    v.rng = (seed * 2654435761u) | 1u;
    for (int i = 0; i < 4; i++) xorshift(v.rng);
    v.ph1 = xorshift(v.rng);
    v.ph2 = xorshift(v.rng);
    v.driftStatic = frand(v.rng) * 0.12f;    // semis, scaled by DRIFT
    v.cutStatic   = frand(v.rng) * 0.9f;     // semis, scaled by DRIFT
    v.l1Phase     = (float)(xorshift(v.rng) >> 8) * (1.0f / 16777216.0f);
    v.l1R0 = frand(v.rng); v.l1R1 = frand(v.rng);
}

void voiceNoteOn(VoiceDSP& v, const PartDSP& p, float note, float vel, bool retrigger, bool glide) {
    bool wasIdle = !v.active || v.aStage == ES_IDLE;
    v.note = note;
    if (!glide || (wasIdle && p.glideCoef >= 0.999f && v.slideCoef < 0.0f)) v.pitch = note;
    v.vel    = vel;
    v.gate   = true;
    v.active = true;
    if (retrigger || wasIdle || v.aStage == ES_REL) {
        v.aStage = ES_ATT;                       // restarts from the CURRENT level: no clicks on steal
        v.fStage = ES_ATT;
        if (p.l1KeySync) v.l1Phase = 0.0f;
        v.l1Fade = (p.l1FadeInc >= 1.0f) ? 1.0f : 0.0f;
    }
}

void voiceNoteOff(VoiceDSP& v) {
    v.gate = false;
    if (v.aStage != ES_IDLE) v.aStage = ES_REL;
    if (v.fStage != ES_IDLE) v.fStage = ES_REL;
}

bool voiceRender(VoiceDSP& v, const PartDSP& p, int32_t* L, int32_t* R, int n) {
    const float inv32 = 2.3283064365e-10f;
    const float maxInc = 0.45f * 4294967296.0f;
    int done = 0;

    while (done < n) {
        int sb = n - done;
        if (sb > SUB_BLOCK) sb = SUB_BLOCK;

        // ---------------- control rate (every 16 samples) ----------------
        v.pitch += (v.note - v.pitch) * (v.slideCoef >= 0.0f ? v.slideCoef : p.glideCoef);

        if (p.drift > 0.0f) { v.driftV += frand(v.rng) * 0.02f; v.driftV *= 0.995f; }
        else v.driftV = 0.0f;

        // LFO1 (per voice)
        v.l1Phase += p.l1Inc * (float)sb;
        if (v.l1Phase >= 1.0f) {
            v.l1Phase -= floorf(v.l1Phase);
            v.l1R0 = v.l1R1;
            v.l1R1 = frand(v.rng);
        }
        float lv;
        switch (p.l1Wave) {
            case L_SIN: lv = sineTab(v.l1Phase); break;
            case L_TRI: lv = 1.0f - 4.0f * fabsf(v.l1Phase - 0.5f); break;
            case L_SAW: lv = 2.0f * v.l1Phase - 1.0f; break;
            case L_SQR: lv = (v.l1Phase < 0.5f) ? 1.0f : -1.0f; break;
            case L_SH:  lv = v.l1R1; break;
            default: {  float t = v.l1Phase; t = t * t * (3.0f - 2.0f * t);
                        lv = v.l1R0 + (v.l1R1 - v.l1R0) * t; } break;
        }
        v.l1Val = lv;
        if (v.l1Fade < 1.0f) { v.l1Fade += p.l1FadeInc; if (v.l1Fade > 1.0f) v.l1Fade = 1.0f; }
        float ld = p.l1Depth * v.l1Fade;
        float lm = lv * ld;

        float pOff   = p.modPitch + (v.driftV * 0.15f + v.driftStatic) * p.drift;
        float o2Off  = p.o2Semi + p.modO2;
        float cutOff = p.modCut + v.cutStatic * p.drift;
        float resAdd = p.modRes, pwAdd = p.modPw, ampMul = p.modAmp, panAdd = p.modPan;
        switch (p.l1Dest) {
            case MD_PITCH:  pOff   += lm * 12.0f; break;
            case MD_CUTOFF: cutOff += lm * 48.0f; break;
            case MD_PW:     pwAdd  += lm * 0.45f; break;
            case MD_AMP:    ampMul *= 1.0f - ld * 0.5f * (1.0f - lv); break;
            case MD_PAN:    panAdd += lm; break;
            case MD_OSC2:   o2Off  += lm * 12.0f; break;
            case MD_RES:    resAdd += lm * 0.5f; break;
        }

        float m1 = v.pitch + pOff;
        float inc1f = noteHz(m1) * s_phK;
        if (inc1f > maxInc) inc1f = maxInc;
        float inc2f = noteHz(m1 + o2Off) * s_phK;
        if (inc2f > maxInc) inc2f = maxInc;
        uint32_t inc1 = (uint32_t)inc1f, inc2 = (uint32_t)inc2f;
        float dt1 = inc1f * inv32, dt2 = inc2f * inv32;

        float pw = clampf(p.o1Pw + pwAdd, 0.03f, 0.97f);

        float mb = p.cutM + cutOff + (v.pitch - 60.0f) * p.keyTrk + (v.vel - 0.6f) * p.velToF;
        float res = clampf(p.res + resAdd, 0.0f, 1.0f);
        float k, inGain, outGain;
        float drv2 = p.drive * p.drive;
        switch (p.fType) {
            case F_LADDER: k = 4.15f * res;          inGain = 0.6f * (1.0f + 6.0f * drv2) * (1.0f + 0.55f * k);
                           outGain = 1.75f / (1.0f + 1.1f * p.drive); break;
            case F_MS20:   k = 2.0f - 2.06f * res;   inGain = 0.9f * (1.0f + 6.0f * drv2);
                           outGain = 1.15f / (1.0f + 0.8f * p.drive); break;
            default:       k = 2.0f - 1.95f * res;   inGain = 1.0f + 6.0f * drv2;
                           outGain = 1.0f / (1.0f + 1.0f * p.drive); break;
        }
        bool svfDrive = (p.drive > 0.01f);

        // pan (equal power), smoothed across the sub-block
        float pan = clampf(p.pan + v.uniPan + panAdd, -1.0f, 1.0f);
        float th  = (pan + 1.0f) * 0.125f;
        float tgR = sineTab(th), tgL = sineTab(th + 0.25f);
        float invSb = 1.0f / (float)sb;
        float dgL = (tgL - v.gL) * invSb, dgR = (tgR - v.gR) * invSb;

        float velGain = 1.0f - p.velAmp * (1.0f - v.vel);
        float ampK = velGain * p.level * ampMul * OUT_K;

        const float lv1 = p.o1Lvl * 0.5f, lv2 = p.o2Lvl * 0.5f, lvS = p.subLvl * 0.5f, lvN = p.noiseLvl * 0.5f;
        const bool  pmOn = (p.pmAmt > 0.001f || p.pmAmt < -0.001f);
        const float dtS = dt1 * 0.5f;

        int32_t* outL = L + done;
        int32_t* outR = R + done;

        for (int i = 0; i < sb; i++) {
            // ---- OSC2 (also the poly-mod source)
            float t2 = (float)v.ph2 * inv32;
            float o2 = oscWave(p.o2Wave, t2, dt2, 0.5f);

            // ---- OSC1 (+ poly-mod)
            uint32_t i1 = inc1;
            float    dInc1 = dt1, pwx = pw, pmv = 0.0f;
            if (pmOn) {
                pmv = (p.pmSrc == PMS_OSC2) ? o2 : v.fEnv;
                if (p.pmDst == PMD_PITCH1) {
                    float kk = 1.0f + p.pmAmt * pmv * 1.5f;
                    if (kk < 0.0f) kk = 0.0f;
                    float f = inc1f * kk; if (f > maxInc) f = maxInc;
                    i1 = (uint32_t)f; dInc1 = f * inv32;
                } else if (p.pmDst == PMD_PW1) {
                    pwx = clampf(pw + p.pmAmt * pmv * 0.45f, 0.03f, 0.97f);
                }
            }
            float t1 = (float)v.ph1 * inv32;
            float o1 = oscWave(p.o1Wave, t1, dInc1, pwx);

            // ---- SUB: square one octave below OSC1
            float ts = (t1 + (v.subFlip ? 1.0f : 0.0f)) * 0.5f;
            float tsb = ts + 0.5f; if (tsb >= 1.0f) tsb -= 1.0f;
            float sub = ((ts < 0.5f) ? 1.0f : -1.0f) + polyblep(ts, dtS) - polyblep(tsb, dtS);

            float x = o1 * lv1 + o2 * lv2 + sub * lvS;
            if (lvN > 0.0f) x += frand(v.rng) * lvN;

            uint32_t old = v.ph1;
            v.ph1 += i1;
            if (v.ph1 < old) v.subFlip ^= 1;
            v.ph2 += inc2;

            // ---- envelopes (analog RC curves)
            switch (v.aStage) {
                case ES_ATT: v.aEnv += (1.25f - v.aEnv) * p.aA; if (v.aEnv >= 1.0f) { v.aEnv = 1.0f; v.aStage = ES_DEC; } break;
                case ES_DEC: v.aEnv += (p.aS - v.aEnv) * p.aD; break;
                case ES_REL: v.aEnv += (-0.02f - v.aEnv) * p.aR; if (v.aEnv <= 0.0f) { v.aEnv = 0.0f; v.aStage = ES_IDLE; } break;
                default: break;
            }
            switch (v.fStage) {
                case ES_ATT: v.fEnv += (1.25f - v.fEnv) * p.fA; if (v.fEnv >= 1.0f) { v.fEnv = 1.0f; v.fStage = ES_DEC; } break;
                case ES_DEC: v.fEnv += (p.fS - v.fEnv) * p.fD; break;
                case ES_REL: v.fEnv += (-0.02f - v.fEnv) * p.fR; if (v.fEnv <= 0.0f) { v.fEnv = 0.0f; v.fStage = ES_IDLE; } break;
                default: break;
            }

            // ---- cutoff (per sample: smooth envelopes, audio-rate poly-mod)
            float m = mb + p.fEnvAmt * v.fEnv;
            if (pmOn && p.pmDst == PMD_CUTOFF) m += p.pmAmt * pmv * 48.0f;
            m = clampf(m, 0.0f, 139.8f);
            float li = m * CUT_LUT_RES;
            int   ii = (int)li;
            float fr = li - (float)ii;

            float y;
            if (p.fType == F_LADDER) {
                // Zero-delay-feedback 4-pole ladder, tanh at the summing node
                float G  = CUT_GL[ii] + fr * (CUT_GL[ii + 1] - CUT_GL[ii]);
                float om = 1.0f - G;
                float S  = G * (G * (G * (om * v.s1) + om * v.s2) + om * v.s3) + om * v.s4;
                float G2 = G * G;
                float u  = (x * inGain - k * S) / (1.0f + k * G2 * G2);
                u = fsat(u);
                float vv = (u - v.s1) * G;  float y1 = vv + v.s1; v.s1 = y1 + vv;
                vv = (y1 - v.s2) * G;       float y2 = vv + v.s2; v.s2 = y2 + vv;
                vv = (y2 - v.s3) * G;       float y3 = vv + v.s3; v.s3 = y3 + vv;
                vv = (y3 - v.s4) * G;       float y4 = vv + v.s4; v.s4 = y4 + vv;
                y = y4 * outGain;
            } else {
                // Simper/Zavalishin TPT state-variable filter
                float g  = CUT_G[ii] + fr * (CUT_G[ii + 1] - CUT_G[ii]);
                float sa1 = 1.0f / (1.0f + g * (g + k));
                float sa2 = g * sa1, sa3 = g * sa2;
                float xin;
                if (p.fType == F_MS20) xin = ftanh(x * inGain);
                else xin = svfDrive ? ftanh(x * inGain) : x;
                float v3 = xin - v.s2;
                float v1 = sa1 * v.s1 + sa2 * v3;
                float v2 = v.s2 + sa2 * v.s1 + sa3 * v3;
                if (p.fType == F_MS20) v.s1 = 2.0f * ftanh(v1) - v.s1;   // clipped resonance = MS-20 scream
                else                   v.s1 = 2.0f * v1 - v.s1;
                v.s2 = 2.0f * v2 - v.s2;
                if (p.fType == F_BP12)      y = v1 * 2.2f;
                else if (p.fType == F_HP12) y = (xin - k * v1 - v2) * 1.3f;
                else                        y = v2;
                y *= outGain;
            }

            float out = y * v.aEnv * ampK;
            v.gL += dgL; v.gR += dgR;
            outL[i] += (int32_t)(out * v.gL);
            outR[i] += (int32_t)(out * v.gR);
        }
        // denormal / runaway guard
        if (!(fabsf(v.s1) < 1e4f)) { v.s1 = v.s2 = v.s3 = v.s4 = 0.0f; }
        if (fabsf(v.s1) < 1e-15f) v.s1 = 0.0f;
        if (fabsf(v.s2) < 1e-15f) v.s2 = 0.0f;
        if (fabsf(v.s3) < 1e-15f) v.s3 = 0.0f;
        if (fabsf(v.s4) < 1e-15f) v.s4 = 0.0f;
        v.gL = tgL; v.gR = tgR;
        done += sb;

        if (v.aStage == ES_IDLE) {
            v.active = false;
            v.gate = false;
            v.meter = 0.0f;
            return false;
        }
    }
    v.meter = v.aEnv;
    return true;
}

// ------------------------------------------------------------------------- part tail
void PartTail::setEq(float lowDb, float highDb) {
    lowGain  = clampf(powf(10.0f, lowDb / 20.0f) - 1.0f, -0.9f, 3.0f);
    highGain = clampf(powf(10.0f, highDb / 20.0f) - 1.0f, -0.9f, 3.0f);
    float sr = sampleRate();
    lpC = 1.0f - expf(-2.0f * (float)M_PI * 220.0f / sr);
    hpC = 1.0f - expf(-2.0f * (float)M_PI * 2800.0f / sr);
}

void PartTail::process(int32_t* L, int32_t* R, int n, float* sendL, float* sendR) {
    const bool eq = (lowGain > 0.01f || lowGain < -0.01f || highGain > 0.01f || highGain < -0.01f);
    const float sk = send * (1.0f / 32768.0f);
    for (int i = 0; i < n; i++) {
        float l = (float)L[i], r = (float)R[i];
        if (eq) {
            lpL += (l - lpL) * lpC;    lpR += (r - lpR) * lpC;
            hpLpL += (l - hpLpL) * hpC; hpLpR += (r - hpLpR) * hpC;
            l += lowGain * lpL + highGain * (l - hpLpL);
            r += lowGain * lpR + highGain * (r - hpLpR);
            L[i] = (int32_t)l; R[i] = (int32_t)r;
        }
        if (sk > 0.0f) { sendL[i] += l * sk; sendR[i] += r * sk; }
    }
    if (fabsf(lpL) < 1e-9f) lpL = 0.0f;
    if (fabsf(lpR) < 1e-9f) lpR = 0.0f;
}

// ------------------------------------------------------------------------- reverb
static const int   RV_BASE[8] = {1213, 1297, 1381, 1471, 1553, 1627, 1699, 1777};
static const int   RV_AP[4]   = {227, 171, 606, 443};
static const float RV_SIZE_MAX = 1.55f;
static const float RV_Q = 8192.0f;                 // int16 storage scale (headroom x4)

bool Reverb::begin(void* (*allocFn)(size_t)) {
    int total = 0;
    for (int j = 0; j < NL; j++) {
        _cap[j] = (int)(RV_BASE[j] * RV_SIZE_MAX) + 48;
        _off[j] = total;
        total  += _cap[j];
    }
    _buf = (int16_t*)allocFn(total * sizeof(int16_t));
    int apTot = 0;
    for (int a = 0; a < 4; a++) { _apLen[a] = RV_AP[a]; _apOff[a] = apTot; apTot += RV_AP[a]; }
    _ap = (float*)allocFn(apTot * sizeof(float));
    _preCap = (int)(0.125f * sampleRate()) + 4;
    _pre = (int16_t*)allocFn(_preCap * sizeof(int16_t));
    if (!_buf || !_ap || !_pre) { _buf = nullptr; return false; }
    memset(_buf, 0, total * sizeof(int16_t));
    memset(_ap, 0, apTot * sizeof(float));
    memset(_pre, 0, _preCap * sizeof(int16_t));
    for (int j = 0; j < NL; j++) { _w[j] = 0; _lp[j] = 0; }
    setParams(2.5f, 0.35f, 0.6f, 20.0f, 1.0f, 0.3f);
    for (int j = 0; j < NL; j++) _len[j] = _lenT[j];
    recomputeGains();
    return true;
}

void Reverb::setParams(float decaySec, float damp01, float size01, float preMs, float width01, float mod01) {
    _decay = clampf(decaySec, 0.2f, 30.0f);
    _damp  = clampf(damp01, 0.0f, 1.0f);
    _size  = clampf(size01, 0.0f, 1.0f);
    _width = clampf(width01, 0.0f, 1.0f);
    _mod   = clampf(mod01, 0.0f, 1.0f);
    float f = 0.45f + _size * (RV_SIZE_MAX - 0.45f);
    for (int j = 0; j < NL; j++) _lenT[j] = clampf((float)RV_BASE[j] * f, 32.0f, (float)(_cap[j] - 24));
    int pl = (int)(preMs * 0.001f * sampleRate());
    _preLen = pl < 1 ? 1 : (pl > _preCap - 2 ? _preCap - 2 : pl);
}

void Reverb::recomputeGains() {
    float sr = sampleRate();
    for (int j = 0; j < NL; j++) {
        // RT60: each pass through a line of length len loses 60 dB * len / (decay*sr)
        float e = -3.0f * _len[j] / (_decay * sr);
        _g[j] = fexp2(e * 3.321928f);
    }
}

void Reverb::process(const float* inL, const float* inR, float* outL, float* outR, int n) {
    if (!_buf) return;
    // glide line lengths toward target (size changes) - max 1 sample per block
    for (int j = 0; j < NL; j++) {
        float d = _lenT[j] - _len[j];
        _len[j] += clampf(d, -1.0f, 1.0f);
    }
    recomputeGains();
    const float dampC = _freeze ? 1.0f : (1.0f - _damp * 0.85f);
    const float inK   = _freeze ? 0.0f : 0.6f;
    const float modDepth = 2.0f + _mod * 10.0f;
    const float modInc = (0.13f + _mod * 0.6f) / sampleRate();
    const float apg = 0.62f;
    float yj[8];

    for (int i = 0; i < n; i++) {
        float x = (inL[i] + inR[i]) * 0.5f * inK;
        // pre-delay
        float xs = clampf(x * RV_Q, -32767.0f, 32767.0f);
        _pre[_preW] = (int16_t)xs;
        int rp = _preW - _preLen; if (rp < 0) rp += _preCap;
        x = (float)_pre[rp] * (1.0f / RV_Q);
        if (++_preW >= _preCap) _preW = 0;
        // input diffusion
        for (int a = 0; a < 4; a++) {
            float* b = _ap + _apOff[a];
            float d  = b[_apW[a]];
            float w  = x + apg * d;
            b[_apW[a]] = w;
            x = d - apg * w;
            if (++_apW[a] >= _apLen[a]) _apW[a] = 0;
        }
        // modulation (3 lines) to break up metallic modes
        _modPh += modInc; if (_modPh >= 1.0f) _modPh -= 1.0f;
        float m0 = sineTab(_modPh) * modDepth;
        float m1 = sineTab(_modPh + 0.33f > 1.0f ? _modPh - 0.67f : _modPh + 0.33f) * modDepth;

        float sum = 0.0f;
        for (int j = 0; j < NL; j++) {
            float d = _len[j];
            if (j == 1) d += m0; else if (j == 4) d -= m0; else if (j == 6) d += m1;
            float rpos = (float)_w[j] - d;
            if (rpos < 0.0f) rpos += (float)_cap[j];
            int   r0 = (int)rpos;
            float fr = rpos - (float)r0;
            int   r1 = r0 + 1; if (r1 >= _cap[j]) r1 = 0;
            const int16_t* line = _buf + _off[j];
            float y = ((float)line[r0] + fr * (float)(line[r1] - line[r0])) * (1.0f / RV_Q);
            _lp[j] += (y - _lp[j]) * dampC;
            y = _lp[j] * (_freeze ? 1.0f : _g[j]);
            yj[j] = y;
            sum += y;
        }
        sum *= 0.25f;                                      // Householder: I - 2/N * 11^T
        for (int j = 0; j < NL; j++) {
            float w = yj[j] - sum + ((j & 1) ? -x : x);
            int16_t* line = _buf + _off[j];
            line[_w[j]] = (int16_t)clampf(w * RV_Q, -32767.0f, 32767.0f);
            if (++_w[j] >= _cap[j]) _w[j] = 0;
        }
        float oL = (yj[0] - yj[2] + yj[4] - yj[6]) * 0.6f;
        float oR = (yj[1] - yj[3] + yj[5] - yj[7]) * 0.6f;
        float mid = (oL + oR) * 0.5f, side = (oL - oR) * 0.5f * _width;
        outL[i] += mid + side;
        outR[i] += mid - side;
    }
    for (int j = 0; j < NL; j++) if (fabsf(_lp[j]) < 1e-12f) _lp[j] = 0.0f;
}

// ------------------------------------------------------------------------- stutter
bool Stutter::begin(void* (*allocFn)(size_t), int maxSamples) {
    _buf = (int16_t*)allocFn((size_t)maxSamples * 2 * sizeof(int16_t));
    if (!_buf) return false;
    memset(_buf, 0, (size_t)maxSamples * 2 * sizeof(int16_t));
    _cap = maxSamples;
    return true;
}

void Stutter::trigger(int len) {
    if (!_buf) return;
    if (len < 256) len = 256;
    if (len > _cap - 1) len = _cap - 1;
    _len = len;
    _start = _w - len; if (_start < 0) _start += _cap;
    _pos = 0;
    _active = true;
    _releasing = false;
}

void Stutter::release() { if (_active) _releasing = true; }

void Stutter::process(float* L, float* R, int n) {
    if (!_buf) return;
    const float Q = 8192.0f, iQ = 1.0f / 8192.0f;
    for (int i = 0; i < n; i++) {
        float l = L[i], r = R[i];
        bool writing = !_active || _releasing;
        if (writing) {
            _buf[_w * 2]     = (int16_t)clampf(l * Q, -32767.0f, 32767.0f);
            _buf[_w * 2 + 1] = (int16_t)clampf(r * Q, -32767.0f, 32767.0f);
            if (++_w >= _cap) _w = 0;
        }
        if (_active) {
            float target = _releasing ? 0.0f : 1.0f;
            if (_mix < target) { _mix += 1.0f / 96.0f; if (_mix > 1.0f) _mix = 1.0f; }
            else if (_mix > target) { _mix -= 1.0f / 96.0f; if (_mix < 0.0f) _mix = 0.0f; }
            int idx = _start + _pos; if (idx >= _cap) idx -= _cap;
            float win = 1.0f;                               // tiny window: no clicks at loop seam
            if (_pos < 48) win = (float)_pos / 48.0f;
            else if (_len - _pos < 48) win = (float)(_len - _pos) / 48.0f;
            float ll = (float)_buf[idx * 2] * iQ * win;
            float rr = (float)_buf[idx * 2 + 1] * iQ * win;
            L[i] = l + (ll - l) * _mix;
            R[i] = r + (rr - r) * _mix;
            if (++_pos >= _len) _pos = 0;
            if (_releasing && _mix <= 0.0f) { _active = false; _releasing = false; }
        }
    }
}

// ------------------------------------------------------------------------- master
void MasterState::process(float* L, float* R, int n) {
    const float d = 1.0f + satDrive * 4.0f;            // drive 0..1 -> 1x..5x into the curve
    const float norm = 1.0f / powf(d, 0.65f);           // keeps loudness roughly constant as drive rises
    const float tubeBias = 0.18f, tubeOff = ftanh(0.18f);
    const float relC = 0.00021f;   // ~100 ms
    for (int i = 0; i < n; i++) {
        float l = L[i], r = R[i];
        if (satMode == 1) {
            float wl = ftanh(l * d) * norm, wr = ftanh(r * d) * norm;
            l += (wl - l) * satMix; r += (wr - r) * satMix;
        } else if (satMode == 2) {
            float wl = (ftanh(l * d + tubeBias) - tubeOff) * norm;
            float wr = (ftanh(r * d + tubeBias) - tubeOff) * norm;
            l += (wl - l) * satMix; r += (wr - r) * satMix;
        }
        // DC blocker (~5 Hz)
        float yl = l - dcxL + 0.9993f * dcyL; dcxL = l; dcyL = yl;
        float yr = r - dcxR + 0.9993f * dcyR; dcxR = r; dcyR = yr;
        vol += (volume - vol) * 0.0007f;
        if (duck < duckTarget) { duck += 1.0f / 240.0f; if (duck > duckTarget) duck = duckTarget; }
        else if (duck > duckTarget) { duck -= 1.0f / 240.0f; if (duck < duckTarget) duck = duckTarget; }
        yl *= vol * duck; yr *= vol * duck;
        // brick-wall-ish limiter: instant attack, ~100 ms release
        float al = fabsf(yl), ar = fabsf(yr);
        float pk = al > ar ? al : ar;
        float tg = (pk * limGain > ceiling) ? ceiling / pk : 1.0f;
        if (tg < limGain) limGain = tg; else limGain += (1.0f - limGain) * relC;
        yl *= limGain; yr *= limGain;
        yl = clampf(yl, -1.0f, 1.0f); yr = clampf(yr, -1.0f, 1.0f);
        L[i] = yl; R[i] = yr;
        // meters / scope
        peakL *= 0.99985f; peakR *= 0.99985f;
        if (fabsf(yl) > peakL) peakL = fabsf(yl);
        if (fabsf(yr) > peakR) peakR = fabsf(yr);
        if (++scopeDec >= 4) {
            scopeDec = 0;
            uint16_t w = scopeW;
            scope[w & 255] = (int16_t)((yl + yr) * 16383.0f);
            scopeW = (uint16_t)(w + 1);
        }
        if (dcyL > -1e-15f && dcyL < 1e-15f) dcyL = 0.0f;
        if (dcyR > -1e-15f && dcyR < 1e-15f) dcyR = 0.0f;
    }
    gr = 1.0f - limGain;
}

} // namespace wdsp
