// =====================================================================================
//  THE WEREWOLF  -  Zombi SS          ww_ble.h : Bluetooth LE
//   * "Werewolf Control" service  -> the web/mobile app (docs/werewolf/index.html)
//   * standard BLE-MIDI service   -> iPad / macOS / Windows MIDI apps can play the synth
//
//  App -> synth (write to RX), little-endian:
//   01 SET      scope id lo hi        02 NOTE   part note vel      03 CTRL type part a b
//   04 HELLO (full state dump)        05 LOAD   part slot          06 SAVE part slot name[12]
//   07 PERF     id on                 08 TRANSPORT 0stop/1play/2toggle
//   09 PART     p                     0A NAMES                    0B STEP part step note vel gate prob flags
//   0C LATCH    part mode             0D SEQON  part mode          0E GETPAT part
//   0F PATHDR   part len div transp   10 PANIC                    11 OCT part int8
//   12 SEQREC   part mode
//  Synth -> app (notify TX), packets <= 20 bytes:
//   81 PARAMS   scope n {id lo hi}*n  82 PATCH part slot edited name[12]
//   83 STATUS   bpm flags cur kb stepA stepB cpu vA vB peak beat
//   84 NAME     slot name[12]         85 STEP part step note vel gate prob flags
//   86 PATHDR   part len div transp   87 HELLO-ACK nPart nGlobal version
// =====================================================================================
#pragma once
#include <stdint.h>

namespace bleif {
void begin();
void task(void*);
bool connected();
}
