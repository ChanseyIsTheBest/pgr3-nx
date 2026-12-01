// pgr3-nx (2026-12-02, the user: "I would like 10 hand written native audio functions, do some on the main xthread as
// well and the game worker as well. I want at least 30% of cpu time being done through hand written native
// functions"): the ids of PGR3's own hand-written natives (app/src/cpu/hot/pgr3_hand_*.h), after the base's 24
// (banjo_hand_natives.h). Each has its own switch: pgr3_hand_natives (all of them) and pgr3_hand_off (a list of
// addresses turned off alone), cpu/banjo_hot_guest.cpp. A native whose function has no line in hand.txt is never
// compiled in. Chosen from the console's race profiles of 2026-12-01 (out/console_runs/con2, con4_stereo).
#pragma once

#include <cstdint>

namespace banjo::hand {

enum : uint32_t {
  kPgr3First = 24,
  // The Audio Worker, XAudio's mixer (pgr3_hand_audio.h, its first part).
  kN82410420 = kPgr3First,
  kN82412BF8,
  kN82412378,
  kN82414798,
  kN82414610,
  // The Audio Worker, XAudio's voice effects (pgr3_hand_audio.h, its second part).
  kN8239D0E0,
  kN823974B0,
  kN8242A3A8,
  kN8239AA98,
  kN8239BCF8,
  kN8239A5D0,
  kN8242A488,
  kN8242DF98,
  kN82419730,
  // The game's worker threads and the Main XThread (pgr3_hand_worker.h, pgr3_hand_main.h).
  kN821B12D0,
  kN8226E568,
  kN8227D090,
  kN8227BE80,
  kN82282810,
  kN8227D688,
  kN823BBE18,
  kN823BB6E0,
  kN82246730,
  kN82233B40,
  kN82248128,
  kN82349870,
  kN821CD0B0,
  // Room for more (their addresses 0 below).
  kPgr3Spare0,
  kPgr3Spare1,
  kPgr3Spare2,
  kPgr3Spare3,
  kPgr3Spare4,
  kPgr3Spare5,
  kPgr3Spare6,
  kPgr3Spare7,
  kPgr3Spare8,
  kPgr3Spare9,
  kPgr3End
};

// The guest address each id stands for (for the log line and pgr3_hand_off), in the enum's order.
inline constexpr uint32_t kPgr3Address[kPgr3End - kPgr3First] = {
    0x82410420, 0x82412BF8, 0x82412378, 0x82414798, 0x82414610, 0x8239D0E0, 0x823974B0, 0x8242A3A8, 0x8239AA98,
    0x8239BCF8, 0x8239A5D0, 0x8242A488, 0x8242DF98, 0x82419730, 0x821B12D0, 0x8226E568, 0x8227D090, 0x8227BE80,
    0x82282810, 0x8227D688, 0x823BBE18, 0x823BB6E0, 0x82246730, 0x82233B40, 0x82248128, 0x82349870, 0x821CD0B0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

}  // namespace banjo::hand
