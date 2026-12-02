// =====================================================================================
//  THE WEREWOLF  -  Zombi SS          ww_ble.cpp
//  Uses the BLE library bundled with the ESP32 Arduino core (no extra install).
//  Callbacks only parse + set flags; all notifications are sent from the BLE task,
//  paced (max 5 packets / 20 ms) so the stack never overflows.
// =====================================================================================
#include "ww_ble.h"
#include "ww_config.h"
#include <Arduino.h>

#if WW_BLE
#include "ww_engine.h"
#include "ww_storage.h"
#include "ww_ui.h"
#include "ww_midi.h"
#include <Arduino.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#if defined(CONFIG_BLUEDROID_ENABLED) && __has_include(<BLE2902.h>)
  #include <BLE2902.h>          // Bluedroid needs the CCCD added by hand; NimBLE (S3 default in core 3.3) adds it itself
  #define WW_HAS_2902 1
#endif

namespace bleif {

static const char* SVC_UUID  = "8b2c0001-5e7a-4f6b-9c1d-77a0c0de1984";
static const char* RX_UUID   = "8b2c0002-5e7a-4f6b-9c1d-77a0c0de1984";
static const char* TX_UUID   = "8b2c0003-5e7a-4f6b-9c1d-77a0c0de1984";
static const char* MIDI_SVC  = "03b80e5a-ede8-4b33-a751-6ce34ec4c700";
static const char* MIDI_CHR  = "7772e5db-3868-4112-a1a9-f2669d106bf3";

static BLEServer*         srv = nullptr;
static BLECharacteristic* tx  = nullptr;
static volatile bool      isConn = false;
static volatile bool      wantHello = false;
static volatile int16_t   namesCursor = -1;            // -1 idle, else next slot to send
static volatile int16_t   patCursor[2] = {-1, -1};     // -1 idle, 0 = header, 1..16 steps
static volatile int16_t   dumpCursor = -1;             // walks all params during a dump
static uint32_t           pendP[2][(NUM_PART_PARAMS + 31) / 32];
static uint32_t           pendG[(NUM_GLOBAL_PARAMS + 31) / 32];
static char               lastName[2][13];
static int16_t            lastSlot[2] = {-2, -2};
static bool               lastEdited[2];

bool connected() { return isConn; }

static void send(const uint8_t* d, size_t n) {
    if (!tx || !isConn) return;
    tx->setValue((uint8_t*)d, n);
    tx->notify();
}

// ---------------------------------------------------------------- callbacks (BLE stack task)
class SrvCB : public BLEServerCallbacks {
    void onConnect(BLEServer*) { isConn = true; ui::bleConnected = true; }
    void onDisconnect(BLEServer*) {
        isConn = false; ui::bleConnected = false;
        BLEDevice::startAdvertising();          // let the app (or a BLE-MIDI host) reconnect
    }
};

static void handleCmd(const uint8_t* d, size_t n) {
    if (n < 1) return;
    switch (d[0]) {
        case 0x01: if (n >= 5) ww::setParam(d[1], d[2], (int16_t)(d[3] | (d[4] << 8)), SRC_BLE); break;
        case 0x02: if (n >= 4) ww::postNote(d[1], d[2] & 127, d[3] & 127, SRC_BLE); break;
        case 0x03: if (n >= 5) {
            static const uint8_t map[4] = {EV_BEND, EV_MW, EV_AT, EV_SUSTAIN};
            if (d[1] < 4) { Event e = {map[d[1]], d[2], d[3], d[4], SRC_BLE}; ww::post(e); }
        } break;
        case 0x04: wantHello = true; break;
        case 0x05: if (n >= 3) { ui::Req r = {ui::RQ_LOAD, (uint8_t)(d[1] & 1), (int16_t)d[2], {0}}; ui::request(r); } break;
        case 0x06: if (n >= 3) {
            ui::Req r = {ui::RQ_SAVE, (uint8_t)(d[1] & 1), (int16_t)d[2], {0}};
            size_t len = n - 3; if (len > 12) len = 12;
            memcpy(r.name, d + 3, len); r.name[len] = 0;
            ui::request(r);
        } break;
        case 0x07: if (n >= 3 && d[1] < PERF_COUNT) ww::perf[d[1]] = d[2] != 0; break;
        case 0x08: if (n >= 2) { Event e = {EV_TRANSPORT, 0, d[1], 0, SRC_BLE}; ww::post(e); } break;
        case 0x09: if (n >= 2) { ui::Req r = {ui::RQ_SELECT_PART, (uint8_t)(d[1] & 1), 0, {0}}; ui::request(r); } break;
        case 0x0A: namesCursor = 0; break;
        case 0x0B: if (n >= 8 && d[2] < WW_SEQ_STEPS) {
            SeqStep& s = ww::pattern[d[1] & 1].st[d[2]];
            s.note = d[3]; s.vel = d[4]; s.gate = d[5]; s.prob = d[6]; s.flags = d[7];
        } break;
        case 0x0C: if (n >= 3) { Event e = {EV_LATCH, (uint8_t)(d[1] & 1), d[2], 0, SRC_BLE}; ww::post(e); } break;
        case 0x0D: if (n >= 3) { Event e = {EV_SEQ_ON, (uint8_t)(d[1] & 1), d[2], 0, SRC_BLE}; ww::post(e); } break;
        case 0x0E: if (n >= 2) patCursor[d[1] & 1] = 0; break;
        case 0x0F: if (n >= 5) {
            Pattern& p = ww::pattern[d[1] & 1];
            if (d[2] >= 1 && d[2] <= WW_SEQ_STEPS) p.len = d[2];
            if (d[3] < WW_NUM_DIVS) p.div = d[3];
            p.transpose = d[4];
        } break;
        case 0x10: { Event e = {EV_PANIC, 0, 0, 0, SRC_BLE}; ww::post(e); } break;
        case 0x11: if (n >= 3) { int8_t o = (int8_t)d[2]; if (o >= -3 && o <= 3) ww::octShift[d[1] & 1] = o; } break;
        case 0x12: if (n >= 3) { Event e = {EV_SEQ_REC, (uint8_t)(d[1] & 1), d[2], 0, SRC_BLE}; ww::post(e); } break;
        default: break;
    }
}

class RxCB : public BLECharacteristicCallbacks {
    void onWrite(BLECharacteristic* c) {
        auto v = c->getValue();                  // String (core 3.x) or std::string (2.x)
        handleCmd((const uint8_t*)v.c_str(), v.length());
    }
};
class MidiCB : public BLECharacteristicCallbacks {
    void onWrite(BLECharacteristic* c) {
        auto v = c->getValue();
        midi::feedBleMidi((const uint8_t*)v.c_str(), (int)v.length());
    }
};

// ---------------------------------------------------------------- setup
void begin() {
    BLEDevice::init(WW_DEVICE_NAME);
    BLEDevice::setMTU(185);
    srv = BLEDevice::createServer();
    srv->setCallbacks(new SrvCB());

    BLEService* s = srv->createService(SVC_UUID);
    BLECharacteristic* rx = s->createCharacteristic(RX_UUID, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
    rx->setCallbacks(new RxCB());
    tx = s->createCharacteristic(TX_UUID, BLECharacteristic::PROPERTY_NOTIFY | BLECharacteristic::PROPERTY_READ);
#ifdef WW_HAS_2902
    tx->addDescriptor(new BLE2902());
#endif
    s->start();

    BLEService* ms = srv->createService(MIDI_SVC);
    BLECharacteristic* mc = ms->createCharacteristic(MIDI_CHR, BLECharacteristic::PROPERTY_READ |
                                                     BLECharacteristic::PROPERTY_WRITE_NR | BLECharacteristic::PROPERTY_NOTIFY);
    mc->setCallbacks(new MidiCB());
#ifdef WW_HAS_2902
    mc->addDescriptor(new BLE2902());
#endif
    ms->start();

    BLEAdvertising* adv = BLEDevice::getAdvertising();
    BLEAdvertisementData ad;
    ad.setFlags(0x06);
    ad.setCompleteServices(BLEUUID(MIDI_SVC));        // DAWs find "BLE-MIDI" devices by this UUID
    BLEAdvertisementData sr;
    sr.setName(WW_DEVICE_NAME);                       // the web app filters on the name
    adv->setAdvertisementData(ad);
    adv->setScanResponseData(sr);
    BLEDevice::startAdvertising();
}

// ---------------------------------------------------------------- task
static void markPending(uint8_t scope, uint8_t id, void*) {
    if (scope == SC_GLOBAL) pendG[id >> 5] |= 1u << (id & 31);
    else pendP[scope & 1][id >> 5] |= 1u << (id & 31);
}

static int sendPending(int budget) {
    for (int sc = 0; sc < 3 && budget > 0; sc++) {
        int count = (sc < 2) ? (int)NUM_PART_PARAMS : (int)NUM_GLOBAL_PARAMS;
        uint32_t* bits = (sc < 2) ? pendP[sc] : pendG;
        uint8_t pkt[20]; int n = 0;
        pkt[0] = 0x81; pkt[1] = (uint8_t)sc;
        for (int id = 0; id < count && budget > 0; id++) {
            if (!(bits[id >> 5] & (1u << (id & 31)))) continue;
            bits[id >> 5] &= ~(1u << (id & 31));
            int16_t v = ww::getParam((uint8_t)sc, (uint8_t)id);
            pkt[3 + n * 3] = (uint8_t)id; pkt[4 + n * 3] = (uint8_t)(v & 0xFF); pkt[5 + n * 3] = (uint8_t)((v >> 8) & 0xFF);
            if (++n == 5) { pkt[2] = 5; send(pkt, 18); budget--; n = 0; }
        }
        if (n > 0 && budget > 0) { pkt[2] = (uint8_t)n; send(pkt, 3 + n * 3); budget--; }
    }
    return budget;
}

static void sendPatchInfo(uint8_t pi) {
    uint8_t pkt[17];
    pkt[0] = 0x82; pkt[1] = pi;
    pkt[2] = (uint8_t)(int8_t)ww::part[pi].slot;
    pkt[3] = ww::part[pi].edited ? 1 : 0;
    memset(pkt + 4, 0, 12);
    strncpy((char*)pkt + 4, ww::part[pi].name, 12);
    send(pkt, 16);
    memcpy(lastName[pi], ww::part[pi].name, 13);
    lastSlot[pi] = ww::part[pi].slot;
    lastEdited[pi] = ww::part[pi].edited;
}

static void sendStatus() {
    const ww::Telemetry& t = ww::telem();
    uint8_t vA = 0, vB = 0;
    for (int v = 0; v < WW_VOICES && v < 8; v++)
        if (t.voiceLvl[v] > 0.01f) { if (t.voicePart[v]) vB |= 1 << v; else vA |= 1 << v; }
    float pk = t.peakL > t.peakR ? t.peakL : t.peakR;
    uint8_t pkt[13] = {
        0x83, (uint8_t)(t.bpm > 255 ? 255 : t.bpm),
        (uint8_t)((t.playing ? 1 : 0) | (t.recording ? 2 : 0) | (t.latch[0] ? 4 : 0) | (t.latch[1] ? 8 : 0) |
                  (t.seqOn[0] ? 16 : 0) | (t.seqOn[1] ? 32 : 0)),
        ww::curPart, (uint8_t)ww::gp[G_KBMODE], t.seqStep[0], t.seqStep[1],
        (uint8_t)ww::cpuLoad(), vA, vB, (uint8_t)(pk * 255.0f), (uint8_t)(t.beats & 0xFF), 0};
    send(pkt, 13);
}

void task(void*) {
    uint32_t tick = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(20));
        tick++;
        ww::forEachDirty(ww::DIRTY_BLE, markPending, nullptr);
        if (!isConn) {
            memset(pendP, 0, sizeof(pendP)); memset(pendG, 0, sizeof(pendG));
            dumpCursor = -1; namesCursor = -1; patCursor[0] = -1; patCursor[1] = -1;
            lastSlot[0] = lastSlot[1] = -2;
            continue;
        }
        int budget = 5;
        if (wantHello) {
            wantHello = false;
            uint8_t ack[4] = {0x87, NUM_PART_PARAMS, NUM_GLOBAL_PARAMS, 1};
            send(ack, 4); budget--;
            ww::markAllDirty(ww::DIRTY_BLE);
            ww::forEachDirty(ww::DIRTY_BLE, markPending, nullptr);
            lastSlot[0] = lastSlot[1] = -2;          // force patch info
            namesCursor = 0;
            patCursor[0] = 0; patCursor[1] = 0;
        }
        for (uint8_t pi = 0; pi < 2 && budget > 0; pi++) {
            if (lastSlot[pi] != ww::part[pi].slot || lastEdited[pi] != ww::part[pi].edited ||
                strncmp(lastName[pi], ww::part[pi].name, 12) != 0) { sendPatchInfo(pi); budget--; }
        }
        budget = sendPending(budget);
        while (budget > 0 && namesCursor >= 0) {
            uint8_t pkt[14]; pkt[0] = 0x84; pkt[1] = (uint8_t)namesCursor;
            memset(pkt + 2, 0, 12); strncpy((char*)pkt + 2, store::names[namesCursor], 12);
            send(pkt, 14); budget--;
            int16_t nc = (int16_t)(namesCursor + 1);
            namesCursor = (nc >= WW_PATCH_SLOTS) ? (int16_t)-1 : nc;
        }
        for (uint8_t pi = 0; pi < 2; pi++) {
            while (budget > 0 && patCursor[pi] >= 0) {
                const Pattern& p = ww::pattern[pi];
                if (patCursor[pi] == 0) {
                    uint8_t pkt[5] = {0x86, pi, p.len, p.div, p.transpose};
                    send(pkt, 5);
                } else {
                    int s = patCursor[pi] - 1;
                    const SeqStep& st = p.st[s];
                    uint8_t pkt[8] = {0x85, pi, (uint8_t)s, st.note, st.vel, st.gate, st.prob, st.flags};
                    send(pkt, 8);
                }
                budget--;
                int16_t pc = (int16_t)(patCursor[pi] + 1);
                patCursor[pi] = (pc > WW_SEQ_STEPS) ? (int16_t)-1 : pc;
            }
        }
        if ((tick % 5) == 0 && budget > 0) sendStatus();
    }
}

} // namespace bleif

#else   // WW_BLE == 0
namespace bleif { void begin() {} void task(void*) { for (;;) vTaskDelay(1000); } bool connected() { return false; } }
#endif
