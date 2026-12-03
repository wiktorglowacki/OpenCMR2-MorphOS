// Verify x86 bit-field positions on both byte orders.
#include "SavedGame.h"
#include "GameInfo.h"
#include "RecordBits.h"
#include "ReplayStream.h"
#include "CallbackState.h"
#include "RallyData.h"
#include "NetPlayers.h"

typedef decltype(CallbackStateRecord::bits) CallbackBits;
typedef decltype(KnockoutMatch::bits) MatchBits;
typedef decltype(KnockoutTable::bits) KnockoutBits;

template <class T, int N, class S> constexpr unsigned Mask(S set)
{
    struct Words { unsigned w[sizeof(T) / 4]; };
    T s{};
    set(s);
    return __builtin_bit_cast(Words, s).w[N];
}
#define F(T, n, f, m) static_assert(Mask<T, n>([](T &s) { s.f = ~0u; }) == m, #T "." #f)

F(SavedGameOptions, 0, mode, 0x7f);
F(SavedGameOptions, 0, difficulty, 0x380);
F(SavedGameOptions, 0, playerCount, 0x3c00);
F(SavedGameOptions, 0, multiplayer, 0x4000);
F(SavedGameOptions, 0, reserved, 0xffff8000);
F(SavedGameDriver, 0, car, 0x3f);
F(SavedGameDriver, 0, entryFlag, 0x40);
F(SavedGameDriver, 0, seconds, 0x3f80);
F(SavedGameDriver, 0, reserved, 0xffffc000);
F(DriverProfileSetup, 0, value0, 0x7);
F(DriverProfileSetup, 0, value1, 0x38);
F(DriverProfileSetup, 0, value2, 0xc0);
F(DriverProfileSetup, 0, value3, 0x300);
F(DriverProfileSetup, 0, value4, 0x1c00);
F(DriverProfileSetup, 0, reserved, 0xffffe000);
F(SaveSlot, 0, car, 0x3f);
F(SaveSlot, 0, seconds, 0x1fc0);
F(SaveSlot, 0, bit13, 0x2000);
F(SaveSlot, 0, level, 0x3c000);
F(SaveSlot, 0, category, 0x3c0000);
F(SaveSlot, 0, bits22, 0x1c00000);
F(SaveSlot, 0, bit25, 0x2000000);
F(SaveSlot, 0, rest, 0xfc000000);
F(SavedGameStage, 0, country, 0x1f);
F(SavedGameStage, 0, stage, 0x3e0);
F(SavedGameStage, 0, reserved, 0xfffffc00);
F(RecordTimeBits, 0, car, 0x3f);
F(RecordTimeBits, 0, automatic, 0x40);
F(RecordTimeBits, 0, time, 0x7fff80);
F(RecordTimeBits, 0, rest, 0xff800000);
F(RecordFlagBits, 0, car, 0x3f);
F(RecordFlagBits, 0, automatic, 0x40);
F(RecordFlagBits, 0, level, 0x780);
F(RecordFlagBits, 0, extra, 0x7800);
F(RecordFlagBits, 0, rest, 0xffff8000);
F(RallyUnlockProgress, 0, otherOptions, 0xff);
F(RallyUnlockProgress, 0, easyRallies, 0xf00);
F(RallyUnlockProgress, 0, normalRallies, 0xf000);
F(RallyUnlockProgress, 0, hardRallies, 0xf0000);
F(RallyUnlockProgress, 0, reserved, 0xfff00000);
F(RecordScoreBits, 0, car, 0x3f);
F(RecordScoreBits, 0, automatic, 0x40);
F(RecordScoreBits, 0, level, 0x380);
F(RecordScoreBits, 0, score, 0xfc00);
F(RecordScoreBits, 0, rest, 0xffff0000);
F(RecordLevelBits, 0, car, 0x3f);
F(RecordLevelBits, 0, automatic, 0x40);
F(RecordLevelBits, 0, score, 0x3f80);
F(RecordLevelBits, 0, level, 0x3c000);
F(RecordLevelBits, 0, rest, 0xfffc0000);
F(ReplaySample, 1, x, 0xffff);
F(ReplaySample, 1, z, 0xffff0000);
F(ReplaySample, 2, sector, 0xffff);
F(ReplaySample, 2, rightAngles, 0xffff0000);
F(ReplaySample, 3, forwardHeading, 0xff);
F(ReplaySample, 3, forwardPitch, 0xff00);
F(ReplaySample, 3, level, 0x1f0000);
F(ReplaySample, 3, bits21, 0xe00000);
F(ReplaySample, 3, flag24, 0x1000000);
F(ReplaySample, 3, steering, 0x2000000);
F(ReplaySample, 3, flag26, 0x4000000);
F(ReplaySample, 3, flag27, 0x8000000);
F(ReplaySample, 3, pad28, 0xf0000000);
F(CallbackBits, 0, state, 0xff);
F(CallbackBits, 0, value, 0xff00);
F(CallbackBits, 0, rule, 0xff0000);
F(CallbackBits, 0, level, 0x3000000);
F(CallbackBits, 0, reserved, 0xfc000000);
F(MatchBits, 0, first, 0x1f);
F(MatchBits, 0, second, 0x3e0);
F(MatchBits, 0, played, 0x400);
F(MatchBits, 0, winner, 0x1800);
F(MatchBits, 0, reserved, 0xffffe000);
F(KnockoutBits, 0, mode, 0x7);
F(KnockoutBits, 0, round, 0x38);
F(KnockoutBits, 0, unknown6, 0x1c0);
F(KnockoutBits, 0, active, 0x200);
F(KnockoutBits, 0, progress, 0xfc00);
F(KnockoutBits, 0, reserved, 0xffff0000);
F(NetPlayerFlags, 0, car, 0x1f);
F(NetPlayerFlags, 0, bit5, 0x20);
F(NetPlayerFlags, 0, bit6, 0x40);
F(NetPlayerFlags, 0, active, 0x80);
F(NetPlayerFlags, 0, ready, 0x100);
F(NetPlayerFlags, 0, finished, 0x200);
F(NetPlayerFlags, 0, rest, 0xfffffc00);
