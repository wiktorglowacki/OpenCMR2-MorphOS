#ifndef _STAGE_OBJECT_COUNT_H
#define _STAGE_OBJECT_COUNT_H

// 0x547acc is accessed as a BYTE by writers and guards, and as a masked
// DWORD by the ramp walkers. Both views must share an allocated DWORD.
union StageObjectCount {
    unsigned int packed;
#if PORT_BIG_ENDIAN
    struct { unsigned char pad[3]; unsigned char value; };
#else
    unsigned char value;
#endif
};
extern StageObjectCount g_stageObjectCount;

#endif
