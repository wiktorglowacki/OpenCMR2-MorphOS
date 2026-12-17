// Game data in native byte order on big-endian hosts, see port/disk.h.

#include "port/types.h"
#include "port/disk_layouts.h"
#include "port/sys.h"

#include <string.h>
#ifdef _WIN32
#define strcasecmp _stricmp
#else
#include <strings.h>
#endif

#include <set>

void Disk_SwapValues(void *p, unsigned size, unsigned count)
{
    if (!PORT_BIG_ENDIAN || count == 0)
        return;
    if (size == 4) {
        uint8_t *b = (uint8_t *)p;
        for (; count--; b += 4) {
            uint32_t v;
            memcpy(&v, b, 4);
            v = __builtin_bswap32(v);
            memcpy(b, &v, 4);
        }
        return;
    }
    if (size == 2) {
        uint8_t *b = (uint8_t *)p;
        for (; count--; b += 2) {
            uint16_t v;
            memcpy(&v, b, 2);
            v = __builtin_bswap16(v);
            memcpy(b, &v, 2);
        }
        return;
    }
    for (uint8_t *b = (uint8_t *)p; count--; b += size)
        for (unsigned i = 0; i < size / 2; i++) {
            uint8_t t = b[i];
            b[i] = b[size - 1 - i];
            b[size - 1 - i] = t;
        }
}

void Disk_SwapRecords(void *p, const DiskLayout *layout, unsigned count)
{
    for (uint8_t *record = (uint8_t *)p; count--; record += layout->diskSize)
        for (int i = 0; i < layout->swapCount; i++)
            Disk_SwapValues(record + layout->swaps[i].offset, layout->swaps[i].size, layout->swaps[i].count);
}

namespace {

struct Format {
    const char *extension;
    void (*convert)(uint8_t *data, uint32_t size);
    bool membersOnly;
};

// TGA (game/Graphics.cpp TGAHeader): origin and size; the pixels are read bytewise.
void ConvertTga(uint8_t *data, uint32_t size)
{
    if (size >= 18)
        Disk_SwapValues(data + 8, 2, 4);
}

// DDS (game/Texture.h DDSFile): the magic and the 32-bit header; the pixels
// of uncompressed (32-bit) files are words, compressed blocks are read bytewise.
void ConvertDds(uint8_t *data, uint32_t size)
{
    uint32_t flags, bits;
    if (size < 128)
        return;
    Disk_SwapValues(data, 4, 32);
    memcpy(&flags, data + 0x50, 4);
    memcpy(&bits, data + 0x58, 4);
    if (!(flags & 4) && bits == 32)
        Disk_SwapValues(data + 128, 4, (size - 128) / 4);
}

// RIFF WAVE (game/Sound.cpp Sound_LoadWave): chunk sizes, the fmt fields and
// 16-bit PCM samples; the chunk ids stay bytes (compared as text).
void ConvertWav(uint8_t *data, uint32_t size)
{
    uint16_t tag = 0, bits = 0;
    if (size < 12)
        return;
    Disk_SwapValues(data + 4, 4, 1);
    for (uint32_t pos = 12, length; pos + 8 <= size; pos += 8 + ((length + 1) & ~1u)) {
        uint8_t *chunk = data + pos + 8;
        Disk_SwapValues(data + pos + 4, 4, 1);
        memcpy(&length, data + pos + 4, 4);
        if (length > size - pos - 8)
            length = size - pos - 8;
        if (memcmp(data + pos, "fmt ", 4) == 0 && length >= 16) {
            Disk_SwapValues(chunk, 2, 2);
            Disk_SwapValues(chunk + 4, 4, 2);
            Disk_SwapValues(chunk + 12, 2, length >= 18 ? 3 : 2);
            memcpy(&tag, chunk, 2);
            memcpy(&bits, chunk + 14, 2);
        } else if (memcmp(data + pos, "data", 4) == 0 && tag == 1 && bits == 16) {
            Disk_SwapValues(chunk, 2, length / 2);
        }
    }
}

uint32_t Value(const uint8_t *p, unsigned size)
{
    uint16_t v16;
    uint32_t v32;
    if (size == 2) {
        memcpy(&v16, p, 2);
        return v16;
    }
    memcpy(&v32, p, 4);
    return v32;
}

// C3D model ("PP_F", game/Sector.cpp Sector_RelocateStageMeshFile): the header,
// nodes, meshes, stage objects, sectors, triangles, vertices, light levels,
// collision records and the texture groups. The sector portals and the
// vertex flags are skipped: nothing reads them.
void ConvertC3d(uint8_t *data, uint32_t size)
{
    Disk_SwapValues(data + 4, 4, 5);
    Disk_SwapValues(data + 0x18, 2, 4);
    Disk_SwapValues(data + 0x20, 4, 1);
    Disk_SwapValues(data + 0x24, 2, 3);
    Disk_SwapValues(data + 0x2c, 4, 1);
    uint32_t nodes = Value(data + 0x18, 2), meshes = Value(data + 0x1a, 2) + Value(data + 0x1c, 2);
    uint32_t objects = Value(data + 0x1c, 2), sectors = Value(data + 0x1e, 2), triangles = Value(data + 0x20, 4);
    uint32_t groups = Value(data + 0x24, 2), records = Value(data + 0x26, 2), portals = Value(data + 0x28, 2);
    uint32_t flags = Value(data + 0x10, 4), vertices = Value(data + 0x14, 4);
    uint64_t end = 0x30 + (uint64_t)nodes * 0x18c + meshes * 0x120 + objects * 0xa0 + sectors * 0x88 +
                   portals * 0x1c + (uint64_t)triangles * 0x4c + (uint64_t)vertices * 0x34 + (uint64_t)flags * 0x14 +
                   records * 0x5c;
    if (end > size) {
        Sys_Log("disk: C3D model of %u bytes is too short (%u), not converted", (unsigned)size, (unsigned)end);
        return;
    }
    uint8_t *p = data + 0x30;
    Disk_SwapRecords(p, &g_diskLayout_SceneNode, nodes);
    p += nodes * 0x18c;
    Disk_SwapRecords(p, &g_diskLayout_Mesh, meshes);
    p += meshes * 0x120;
    Disk_SwapRecords(p, &g_diskLayout_StageObject, objects);
    p += objects * 0xa0;
    Disk_SwapRecords(p, &g_diskLayout_Sector, sectors);
    p += sectors * 0x88 + portals * 0x1c;
    Disk_SwapRecords(p, &g_diskLayout_MeshTriangle, triangles);
    p += triangles * 0x4c;
    Disk_SwapValues(p, 4, vertices * 13);
    p += vertices * 0x34 + flags * 0x14;
    Disk_SwapRecords(p, &g_diskLayout_MeshCollisionRecord, records);
    p += records * 0x5c;
    for (uint32_t g = 0; g < groups && p + 0x10 <= data + size; g++) {
        Disk_SwapValues(p + 0xc, 2, 1);
        uint32_t n = Value(p + 0xc, 2);
        if (p + 0x10 + n * 8 > data + size)
            break;
        for (uint32_t k = 0; k < n; k++)
            Disk_SwapValues(p + 0x14 + k * 8, 2, 1);
        p += 0x10 + n * 8;
    }
}

// Bitmap font (.pcf, game/Font.cpp Font_Setup): the header, the character map,
// each glyph's rectangle and kerning offset, and the kerning pairs' offsets.
void ConvertPcf(uint8_t *data, uint32_t size)
{
    if (size < 0x218)
        return;
    Disk_SwapValues(data, 4, 6);
    Disk_SwapValues(data + 0x18, 2, 256);
    uint32_t count = Value(data + 4, 4);
    if (count > (size - 0x218) / 0x10) {
        Sys_Log("disk: font of %u bytes is too short for %u glyphs, not converted", (unsigned)size, (unsigned)count);
        return;
    }
    uint32_t end = 0x218 + count * 0x10;
    std::set<uint32_t> converted;
    for (uint8_t *glyph = data + 0x218; glyph < data + end; glyph += 0x10) {
        Disk_SwapValues(glyph, 2, 4);
        Disk_SwapValues(glyph + 0xc, 4, 1);
        uint32_t offset = Value(glyph + 0xc, 4), pairs = glyph[9];
        if (offset < end || offset > size || pairs > (size - offset) / 4)
            continue;
        for (; pairs--; offset += 4)
            if (converted.insert(offset).second)
                Disk_SwapValues(data + offset + 2, 2, 1);
    }
}

struct Cursor {
    uint8_t *p, *end;
    bool Take(unsigned width, uint32_t count)
    {
        uint32_t n = (uint32_t)(end - p) / width;
        if (n > count)
            n = count;
        Disk_SwapValues(p, width, n);
        p += n * width;
        return n == count;
    }
};

// CIN car info (game/StageTiming.cpp CarInfo_GetSection): the six section
// offsets, then lights, skid contact profile, glass, flexible lines, camera
// offsets (view modes 0-4) and the interior profile, each up to the next section.
void ConvertCin(uint8_t *data, uint32_t size)
{
    if (size < 12)
        return;
    Disk_SwapValues(data, 2, 6);
    for (int s = 0; s < 6; s++) {
        uint32_t start = Value(data + 2 * s, 2), end = size;
        bool skip = start < 12 || start >= size;
        for (int t = 0; t < 6; t++) {
            uint32_t o = Value(data + 2 * t, 2);
            skip |= t < s && o == start;
            if (o > start && o < end)
                end = o;
        }
        if (skip)
            continue;
        Cursor c = {data + start, data + end};
        switch (s) {
        case 0:
            if (c.Take(4, 1))
                for (int32_t n = (int32_t)Value(c.p - 4, 4); n > 0 && c.Take(4, 8) && c.Take(1, 4) && c.Take(2, 2); n--)
                    ;
            break;
        case 1: {
            uint32_t points = *c.p;
            if (c.Take(1, 4) && c.Take(4, 2))
                c.Take(4, 2 * points);
            break;
        }
        case 2:
            if (c.Take(1, 12))
                c.Take(4, 18);
            break;
        case 3:
            if (c.Take(4, 4))
                for (int32_t n = (int32_t)Value(c.p - 4, 4); n > 0 && c.Take(4, 7) && c.Take(1, 4); n--)
                    ;
            break;
        case 4:
            c.Take(4, 15);
            break;
        case 5:
            if (c.Take(2, 6) && c.Take(4, 3))
                c.Take(2, 11);
            break;
        }
    }
}

// CSP stage start (game/StageTiming.cpp StageTiming_LoadCspData): the two
// start positions, then the start angles.
void ConvertCsp(uint8_t *data, uint32_t size)
{
    if (size < 0x20)
        return;
    Disk_SwapValues(data, 4, 6);
    Disk_SwapValues(data + 0x18, 2, 4);
}

// TM0-TM2 stage timing (game/StageTiming.cpp StageTiming_LoadSelectedTeamArchive):
// the 16 five-byte spread rows stay bytes; the split time tables from 0x90 are words.
void ConvertTm(uint8_t *data, uint32_t size)
{
    if (size > 0x90)
        Disk_SwapValues(data + 0x90, 4, (size - 0x90) / 4);
}

// CAT route nodes (game/RallyData.cpp RallyData_LoadSelectedRouteNodes): per
// 0x2c-byte node its position and the four camera distance limits.
void ConvertCat(uint8_t *data, uint32_t size)
{
    for (uint8_t *p = data; size >= 0x2c; p += 0x2c, size -= 0x2c) {
        Disk_SwapValues(p, 4, 3);
        Disk_SwapValues(p + 0x1c, 4, 4);
    }
}

// Replays and ghosts (.rpl, .grp, game/ReplayStream.h, ReplayDisk_Read): the header, per lane the part and
// car state (type 0) or engine speed (type 1), the race record and the events, the car samples (type 2)
// and the lane sample counts; input frames are bytes.
void ConvertReplay(uint8_t *data, uint32_t size)
{
    int32_t type;
    int16_t lanes, samples;
    if (size < 0x110)
        return;
    Disk_SwapRecords(data, &g_diskLayout_ReplayStream, 1);
    memcpy(&type, data + 0x1c, 4);
    memcpy(&lanes, data + 0xfc, 2);
    memcpy(&samples, data + 0xfe, 2);
    const uint32_t record = type == 0 ? sizeof(ReplayInputLane) : sizeof(ReplayStateLane);
    const uint32_t events = type == 0 ? offsetof(ReplayInputLane, events) : offsetof(ReplayStateLane, events);
    const uint32_t sample = type == 2 ? sizeof(ReplaySample) : 4;
    if (type < 0 || type > 2 || lanes <= 0 || samples <= 0 ||
        size - 0x110 != (uint64_t)lanes * (record + samples * sample + 2))
        return;
    uint8_t *p = data + 0x110;
    for (int i = 0; i < lanes; i++, p += record) {
        if (type == 0) {
            Disk_SwapRecords(p + offsetof(ReplayInputLane, partState), &g_diskLayout_CarPartSet, 1);
            Disk_SwapRecords(p + offsetof(ReplayInputLane, carState), &g_diskLayout_Car, 1);
            Disk_SwapValues(p + offsetof(ReplayInputLane, raceRecord), 4, 6);
        } else {
            Disk_SwapValues(p, 4, 7);
        }
        for (int k = 0; k < 10; k++)
            Disk_SwapValues(p + events + k * sizeof(ReplayEvent), 2, 2);
    }
    if (type == 2)
        Disk_SwapValues(p, 4, lanes * samples * 4);
    Disk_SwapValues(p + lanes * samples * sample, 2, lanes);
}

// AI route data (.ai0-.ai2, AI_LoadStageRouteTables): the six route indices, the route records' first and
// last words, the networks' layer counts and weights, the activation table, the route nodes' keys and
// the reference routes (game/AIReferenceRoute.h). The counts before the tables are read as bytes.
void ConvertAi(uint8_t *data, uint32_t size)
{
    const uint32_t record[4] = {0x88, 0x14, 0x10, 0x20};
    uint64_t pos = 0x18, start[4], weights = 0;
    int count[4];
    if (size < pos)
        return;
    Disk_SwapValues(data, 4, 6);
    for (int t = 0; t < 4; t++) {
        if (size - pos < 4)
            return;
        count[t] = (int8_t)data[pos] < 0 ? 0 : data[pos];
        start[t] = pos + 4;
        pos += 4 + count[t] * record[t];
        if (pos > size)
            return;
    }
    for (int i = 0; i < count[0]; i++) {
        Disk_SwapValues(data + start[0] + i * 0x88, 4, 1);
        Disk_SwapValues(data + start[0] + i * 0x88 + 0x84, 4, 1);
    }
    for (int i = 0; i < count[3]; i++) {
        uint8_t *network = data + start[3] + i * 0x20;
        Disk_SwapValues(network + 8, 4, 1);
        int32_t layers = (int32_t)Value(network + 8, 4);
        for (int k = 1; k < layers && k < 4; k++) {
            int n = ((int8_t)network[0xc + k - 1] + 1) * (int8_t)network[0xc + k];
            if (n < 0)
                return;
            weights += n;
        }
    }
    if (weights * 4 + 0x100 > size - pos)
        return;
    Disk_SwapValues(data + pos, 4, weights + 0x40);
    pos += weights * 4 + 0x100;
    for (int i = 0; i < 370 && size - pos >= 0x10; i++, pos += 0x10)
        Disk_SwapValues(data + pos + 4, 4, 1);
    for (int i = 0; i < count[2] && size - pos >= 0x1720; i++, pos += 0x1720)
        Disk_SwapValues(data + pos, 4, 0x1720 / 4);
}

// Co-driver calls (.cod, Race_LoadCoDriverCallData): one 32-bit call word per call id.
void ConvertCod(uint8_t *data, uint32_t size)
{
    Disk_SwapValues(data, 4, size / 4);
}

// Stage light placement (.bsp, StageLights_SetTransform): four 16.16 vectors.
void ConvertBsp(uint8_t *data, uint32_t size)
{
    Disk_SwapValues(data, 4, (size < 48 ? size : 48) / 4);
}

// Collision edges (<stage>fin.dat, game/FinRecord.h, TrackCollision_LoadFinishRecords): per 0x30-byte
// record the eleven words before the type, flag and surface bytes.
void ConvertFin(uint8_t *data, uint32_t size)
{
    for (uint32_t pos = 0; size - pos >= 0x30; pos += 0x30)
        Disk_SwapValues(data + pos, 4, 11);
}

// Stage collision block (.hpc, game/TrackCollisionData.h, StageTiming_IndexSerializedStageTables): the
// header, the quadtree levels, vertices, triangles, the triangle index list and the grid size.
void ConvertHpc(uint8_t *data, uint32_t size)
{
    uint32_t pos = 0x14, n;
    if (size < pos)
        return;
    Disk_SwapValues(data, 4, 2);
    Disk_SwapValues(data + 8, 2, 6);
    for (int level = 0; level < 5; level++) {
        int16_t nodes = (int16_t)Value(data + 8 + level * 2, 2);
        if (nodes < 0 || (size - pos) / 8 < (uint32_t)nodes)
            return;
        for (; nodes--; pos += 8) {
            Disk_SwapValues(data + pos, 2, 2);
            Disk_SwapValues(data + pos + 4, 4, 1);
        }
    }
    if (size - pos < 4)
        return;
    Disk_SwapValues(data + pos, 2, 2);
    n = Value(data + pos, 2);
    pos += 4;
    if ((uint64_t)n * 12 + 4 > size - pos)
        return;
    Disk_SwapValues(data + pos, 4, n * 3);
    pos += n * 12;
    Disk_SwapValues(data + pos, 2, 2);
    n = Value(data + pos, 2);
    pos += 4;
    if ((uint64_t)n * 8 + 4 > size - pos)
        return;
    for (; n--; pos += 8) {
        Disk_SwapValues(data + pos, 2, 4);
        // x86 allocates surface:7 flags:9 from the low bit, big-endian GCC from the high one.
        uint16_t v = (uint16_t)((Value(data + pos + 6, 2) & 0x7f) << 9 | Value(data + pos + 6, 2) >> 7);
        memcpy(data + pos + 6, &v, 2);
    }
    Disk_SwapValues(data + pos, 4, 1);
    n = Value(data + pos, 4);
    pos += 4;
    if ((uint64_t)n * 2 + 4 <= size - pos)
        Disk_SwapValues(data + pos, 2, n + 2);
}

// Stage lighting (.tre, game/LightZone.h, Scene_LoadLighting): the light direction and basis, then from
// byte 50 the zones, their items, the zones' shadow mesh headers, vertices, triangles and light levels.
void ConvertTre(uint8_t *data, uint32_t size)
{
    uint64_t pos = 50, zones, items = 0, vertices = 0, triangles = 0;
    if (size < pos)
        return;
    Disk_SwapValues(data, 4, 12);
    Disk_SwapValues(data + 48, 2, 1);
    zones = Value(data + 48, 2);
    if (zones * 0x28 > size - pos)
        return;
    for (uint64_t z = 0; z < zones; z++, pos += 0x14) {
        Disk_SwapValues(data + pos, 2, 2);
        Disk_SwapValues(data + pos + 4, 4, 4);
        items += Value(data + pos + 2, 2);
    }
    if (items * 0x30 + zones * 0x14 > size - pos)
        return;
    Disk_SwapValues(data + pos, 4, items * 12);
    pos += items * 0x30;
    Disk_SwapValues(data + pos, 4, zones * 5);
    for (uint64_t z = 0; z < zones; z++, pos += 0x14) {
        triangles += Value(data + pos, 4);
        vertices += Value(data + pos + 4, 4);
    }
    if (vertices * 0x34 + triangles * 0x4c > size - pos)
        return;
    Disk_SwapValues(data + pos, 4, vertices * 12);
    pos += vertices * 0x30;
    Disk_SwapRecords(data + pos, &g_diskLayout_MeshTriangle, triangles);
    Disk_SwapValues(data + pos + triangles * 0x4c, 4, vertices);
}

// Time-of-day light presets (.hor, game/StageWeather.h StageLightPreset, StageLights_InterpolatePreset):
// the seven words before the colour bytes.
void ConvertHor(uint8_t *data, uint32_t size)
{
    if (size >= 0x1c)
        Disk_SwapValues(data, 4, 7);
}

// Trackside camera spots (.tsc, StageObject_SelectNonemptyRecordList, game/StageObjects.cpp CameraSpot):
// the count, then per 0x6c-byte spot two shorts and 26 words.
void ConvertTsc(uint8_t *data, uint32_t size)
{
    if (size < 4)
        return;
    Disk_SwapValues(data, 4, 1);
    uint32_t n = Value(data, 4);
    for (uint32_t pos = 4; n-- && size - pos >= 0x6c; pos += 0x6c) {
        Disk_SwapValues(data + pos, 2, 2);
        Disk_SwapValues(data + pos + 4, 4, 26);
    }
}

// Stage vertex heights (.xhi, Scene_InitLighting, read by Graphics_GetTriangleHeight): 32-bit heights.
void ConvertXhi(uint8_t *data, uint32_t size)
{
    Disk_SwapValues(data, 4, size / 4);
}

const Format s_formats[] = {
    {"cat", ConvertCat},
    {"cin", ConvertCin},
    {"csp", ConvertCsp},
    {"ai0", ConvertAi},
    {"ai1", ConvertAi},
    {"ai2", ConvertAi},
    {"bsp", ConvertBsp},
    {"cod", ConvertCod},
    {"dat", ConvertFin},
    {"dds", ConvertDds},
    {"pcf", ConvertPcf},
    {"grp", ConvertReplay},
    {"hor", ConvertHor},
    {"hpc", ConvertHpc},
    {"rpl", ConvertReplay},
    {"tga", ConvertTga},
    {"tm0", ConvertTm},
    {"tm1", ConvertTm},
    {"tm2", ConvertTm},
    {"tre", ConvertTre},
    {"tsc", ConvertTsc},
    {"wav", ConvertWav},
    {"xhi", ConvertXhi},
};

} // namespace

static void ConvertFile(const char *name, void *data, uint32_t size, bool member)
{
    const char *base = name;
    for (const char *p = name; *p; p++)
        if (*p == '\\' || *p == '/' || *p == ':')
            base = p + 1;
    const char *dot = strrchr(base, '.');
    if (!PORT_BIG_ENDIAN || data == NULL)
        return;
    if (dot != NULL && strcasecmp(dot + 1, "bfl") == 0)
        return;
    if (size >= 0x30 && memcmp(data, "PP_F", 4) == 0) {
        ConvertC3d((uint8_t *)data, size);
        return;
    }
    if (dot == NULL)
        return;
    for (const Format &f : s_formats)
        if (f.extension != NULL && strcasecmp(dot + 1, f.extension) == 0 && (member || !f.membersOnly)) {
            f.convert((uint8_t *)data, size);
            break;
        }
}

void Disk_ConvertFile(const char *name, void *data, uint32_t size)
{
    ConvertFile(name, data, size, false);
}

// The directory runs from the offset in the last four bytes up to them: per
// file its size, offset and name length, then the name padded to 4 bytes.
bool Disk_ConvertArchive(void *data, uint32_t size)
{
    uint8_t *base = (uint8_t *)data;
    if (data == NULL || size < 4)
        return false;
    const uint32_t end = size - 4;
    Disk_SwapValues(base + end, 4, 1);
    std::set<uint32_t> converted;
    uint32_t directory;
    memcpy(&directory, base + end, 4);
    if (directory > end || (directory & 3) || (end & 3))
        return false;
    uint32_t pos = directory;
    while (pos < end) {
        if (end - pos < 12)
            return false;
        uint32_t entry[3];
        char name[260];
        Disk_SwapValues(base + pos, 4, 3);
        memcpy(entry, base + pos, 12);
        pos += 12;
        if (entry[2] >= sizeof(name) || entry[1] > directory || entry[0] > directory - entry[1])
            return false;
        const uint32_t padded = (entry[2] + 3) & ~3u;
        if (padded > end - pos)
            return false;
        memcpy(name, base + pos, entry[2]);
        name[entry[2]] = 0;
        pos += padded;
        if (PORT_BIG_ENDIAN && entry[0] != 0 && converted.insert(entry[1]).second)
            ConvertFile(name, base + entry[1], entry[0], true);
    }
    return true;
}
