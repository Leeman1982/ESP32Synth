// =====================================================================================
//  THE WEREWOLF  -  Zombi SS          ww_midi.cpp
//  Channel A (default 1) = keyboard (routed by KB MODE: follow / layer / split)
//  Channel B (default 2) = part B directly.  CC map = the 'cc' column of ww_params.h.
//  Fixed CCs: 1 mod wheel, 64 sustain, 120/123 all off.  Program change = load patch slot.
//  The shield's THRU jack is hardware - nothing to do here.
// =====================================================================================
#include "ww_midi.h"
#include "ww_engine.h"
#include "ww_ui.h"
#include "ww_config.h"
#include <Arduino.h>

#if WW_USB_MIDI
  #include "USB.h"
  #include "USBMIDI.h"
  static USBMIDI usbMidi;
#endif

namespace midi {

#if WW_MIDI_UART == 1
static HardwareSerial& MSerial = Serial1;
#else
static HardwareSerial& MSerial = Serial2;
#endif

static uint8_t ccMap[128];

struct Parser { uint8_t status, dat0, n, need; bool sysex; };
static Parser din = {0, 0, 0, 0, false};
static Parser blep = {0, 0, 0, 0, false};

static uint8_t partForChannel(uint8_t ch) {
    uint8_t a = (uint8_t)(ww::gp[G_CHA] - 1), b = (uint8_t)(ww::gp[G_CHB] - 1);
    if (ch == a) return PART_KB;
    if (ch == b) return 1;
    return 0xFE;
}

void handleMessage(uint8_t st, uint8_t v1, uint8_t v2, uint8_t src) {
    ui::midiActivityMs = millis();
    if (st >= 0xF8) {
        Event e = {0, 0, 0, 0, src};
        switch (st) {
            case 0xF8: e.type = EV_CLOCK; break;
            case 0xFA: e.type = EV_START; break;
            case 0xFB: e.type = EV_CONTINUE; break;
            case 0xFC: e.type = EV_STOP; break;
            default: return;
        }
        ww::post(e);
        return;
    }
    uint8_t type = st & 0xF0;
    uint8_t p = partForChannel(st & 0x0F);
    if (p == 0xFE) return;
    switch (type) {
        case 0x90: ww::postNote(p, v1 & 127, v2 & 127, src); break;
        case 0x80: ww::postNote(p, v1 & 127, 0, src); break;
        case 0xB0: {
            Event e = {0, p, v2, 0, src};
            if (v1 == 1)       { e.type = EV_MW;      ww::post(e); }
            else if (v1 == 64) { e.type = EV_SUSTAIN; ww::post(e); }
            else if (v1 == 120 || v1 == 123) { e.type = EV_ALL_OFF; ww::post(e); }
            else if (ccMap[v1 & 127] != 0xFF) {
                uint8_t id = ccMap[v1 & 127];
                const ParamDef& d = PART_DEFS[id];
                int32_t v = d.minV + ((int32_t)(v2 & 127) * (d.maxV - d.minV) + 63) / 127;
                uint8_t scope = (p == PART_KB) ? ww::curPart : (uint8_t)1;
                ww::setParam(scope, id, (int16_t)v, SRC_MIDI);
            }
        } break;
        case 0xC0: {
            ui::Req r = {ui::RQ_LOAD, (uint8_t)((p == PART_KB) ? ww::curPart : 1), (int16_t)(v1 & 63), {0}};
            ui::request(r);
        } break;
        case 0xD0: { Event e = {EV_AT, p, (uint8_t)(v1 & 127), 0, src}; ww::post(e); } break;
        case 0xE0: { Event e = {EV_BEND, p, (uint8_t)(v1 & 127), (uint8_t)(v2 & 127), src}; ww::post(e); } break;
        default: break;
    }
}

// returns true when a complete message (channel or realtime) was dispatched
static bool feedByte(Parser& ps, uint8_t b, uint8_t src) {
    if (b >= 0xF8) { handleMessage(b, 0, 0, src); return true; }
    if (b == 0xF0) { ps.sysex = true; return false; }
    if (b == 0xF7) { ps.sysex = false; return true; }
    if (b & 0x80) {
        ps.sysex = false;
        if (b >= 0xF0) { ps.status = 0; return false; }      // system common: ignored
        ps.status = b; ps.n = 0;
        ps.need = ((b & 0xE0) == 0xC0) ? 1 : 2;               // Cx / Dx have one data byte
        return false;
    }
    if (ps.sysex || !ps.status) return false;
    if (ps.n == 0) { ps.dat0 = b; ps.n = 1; if (ps.need == 1) { handleMessage(ps.status, ps.dat0, 0, src); ps.n = 0; return true; } return false; }
    handleMessage(ps.status, ps.dat0, b, src);
    ps.n = 0;                                                  // running status keeps ps.status
    return true;
}

// BLE-MIDI packet: [header][ts][status][data..][ts][status|data..]...
void feedBleMidi(const uint8_t* d, int n) {
    if (n < 2 || !(d[0] & 0x80)) return;
    bool expectTs = true;
    for (int i = 1; i < n; i++) {
        uint8_t b = d[i];
        if (expectTs && (b & 0x80)) { expectTs = false; continue; }     // timestamp-low byte
        expectTs = false;
        if (feedByte(blep, b, SRC_MIDI)) expectTs = true;
    }
}

void begin() {
    memset(ccMap, 0xFF, sizeof(ccMap));
    for (int i = 0; i < NUM_PART_PARAMS; i++) if (PART_DEFS[i].cc) ccMap[PART_DEFS[i].cc & 127] = (uint8_t)i;
    MSerial.begin(31250, SERIAL_8N1, PIN_MIDI_RX, PIN_MIDI_TX);
#if WW_USB_MIDI
    usbMidi.begin();
    USB.begin();
#endif
}

void task(void*) {
    uint8_t out[64];
    for (;;) {
        int guard = 0;
        while (MSerial.available() > 0 && guard++ < 256) feedByte(din, (uint8_t)MSerial.read(), SRC_MIDI);
#if WW_USB_MIDI
        midiEventPacket_t pk;
        guard = 0;
        while (guard++ < 64 && usbMidi.readPacket(&pk)) {
            uint8_t cin = pk.header & 0x0F;
            if (cin >= 0x08 && cin <= 0x0E) handleMessage(pk.byte1, pk.byte2, pk.byte3, SRC_MIDI);
            else if (cin == 0x0F) handleMessage(pk.byte1, 0, 0, SRC_MIDI);
        }
#endif
        int n = ww::midiOutPop(out, sizeof(out));
        if (n > 0) MSerial.write(out, n);
        vTaskDelay(1);
    }
}

} // namespace midi
