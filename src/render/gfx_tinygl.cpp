// The TinyGL executor (MorphOS): runs a recorded frame (gfx_core.cpp) on
// OpenGL 1.3's fixed function, as the shaders of the other executors
// recreate Direct3D 7's (src/render/shaders).
//
// The back buffer is the window's, upright in its bottom-left corner. Render
// targets are drawn upside down into that corner, so that their first row is
// their top as in Direct3D, and copied into their textures.

// exec/types.h, which <GL/gl.h> pulls in, has its own of these.
#define BYTE MOS_BYTE
#define WORD MOS_WORD
#define LONG MOS_LONG
#define ULONG MOS_ULONG
#define BOOL MOS_BOOL
#include <GL/gl.h>
#undef BYTE
#undef WORD
#undef LONG
#undef ULONG
#undef BOOL

#include "platform/platform.h"
#include "port/sys.h"
#include "render/presentation.h"
#include "render/gfx_internal.h"

#include <math.h>
#include <string.h>

#include <algorithm>

namespace {

void Color(DWORD c, float out[4])
{
    const float k = 1.0f / 255.0f;
    out[0] = ((c >> 16) & 0xff) * k;
    out[1] = ((c >> 8) & 0xff) * k;
    out[2] = (c & 0xff) * k;
    out[3] = ((c >> 24) & 0xff) * k;
}

inline void Bytes(DWORD c, uint8_t *out)
{
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    uint32_t rgba = (c << 8) | (c >> 24);
    memcpy(out, &rgba, 4);
#else
    out[0] = (uint8_t)(c >> 16);
    out[1] = (uint8_t)(c >> 8);
    out[2] = (uint8_t)c;
    out[3] = (uint8_t)(c >> 24);
#endif
}

void ToWords(const uint8_t *rgba, uint32_t *out, size_t n)
{
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    for (size_t i = 0; i < n; i++, rgba += 4) {
        uint32_t w;
        memcpy(&w, rgba, 4);
        out[i] = (w >> 8) | (w << 24);
    }
#else
    for (size_t i = 0; i < n; i++, rgba += 4)
        out[i] = (uint32_t)rgba[3] << 24 | (uint32_t)rgba[0] << 16 | (uint32_t)rgba[1] << 8 | rgba[2];
#endif
}

int Pow2(int v)
{
    int p = 1;
    while (p < v)
        p <<= 1;
    return p;
}

void Toggle(GLenum cap, bool on)
{
    if (on)
        glEnable(cap);
    else
        glDisable(cap);
}

GLenum BlendFactor(int d3d)
{
    switch (d3d) {
    case GFX_BLEND_ZERO: return GL_ZERO;
    case GFX_BLEND_ONE: return GL_ONE;
    case GFX_BLEND_SRCCOLOR: return GL_SRC_COLOR;
    case GFX_BLEND_INVSRCCOLOR: return GL_ONE_MINUS_SRC_COLOR;
    case GFX_BLEND_SRCALPHA: return GL_SRC_ALPHA;
    case GFX_BLEND_INVSRCALPHA: return GL_ONE_MINUS_SRC_ALPHA;
    case GFX_BLEND_DESTALPHA: return GL_DST_ALPHA;
    case GFX_BLEND_INVDESTALPHA: return GL_ONE_MINUS_DST_ALPHA;
    case GFX_BLEND_DESTCOLOR: return GL_DST_COLOR;
    case GFX_BLEND_INVDESTCOLOR: return GL_ONE_MINUS_DST_COLOR;
    case GFX_BLEND_SRCALPHASAT: return GL_SRC_ALPHA_SATURATE;
    default: return GL_ONE;
    }
}

GLenum CompareFunc(int d3d)
{
    switch (d3d) {
    case GFX_CMP_NEVER: return GL_NEVER;
    case GFX_CMP_LESS: return GL_LESS;
    case GFX_CMP_EQUAL: return GL_EQUAL;
    case GFX_CMP_LESSEQUAL: return GL_LEQUAL;
    case GFX_CMP_GREATER: return GL_GREATER;
    case GFX_CMP_NOTEQUAL: return GL_NOTEQUAL;
    case GFX_CMP_GREATEREQUAL: return GL_GEQUAL;
    default: return GL_ALWAYS;
    }
}

GLenum PrimitiveMode(int d3d)
{
    switch (d3d) {
    case GFX_POINTLIST: return GL_POINTS;
    case GFX_LINELIST: return GL_LINES;
    case GFX_LINESTRIP: return GL_LINE_STRIP;
    case GFX_TRIANGLESTRIP: return GL_TRIANGLE_STRIP;
    default: return GL_TRIANGLES;
    }
}

GLenum Source(int arg)
{
    switch (arg & 0xf) {
    case GFX_TA_DIFFUSE:
    case GFX_TA_SPECULAR: return GL_PRIMARY_COLOR;
    case GFX_TA_TEXTURE: return GL_TEXTURE;
    case GFX_TA_TFACTOR: return GL_CONSTANT;
    default: return GL_PREVIOUS;
    }
}

GLenum Operand(int arg, bool alpha)
{
    bool complement = (arg & GFX_TA_COMPLEMENT) != 0;
    if (alpha || (arg & GFX_TA_ALPHAREPLICATE))
        return complement ? GL_ONE_MINUS_SRC_ALPHA : GL_SRC_ALPHA;
    return complement ? GL_ONE_MINUS_SRC_COLOR : GL_SRC_COLOR;
}

void Combine(bool alpha, int op, int arg1, int arg2)
{
    GLenum mode = GL_MODULATE;
    float scale = 1.0f;
    switch (op) {
    case GFX_TOP_SELECTARG2: arg1 = arg2; // fall through
    case GFX_TOP_SELECTARG1: mode = GL_REPLACE; break;
    case GFX_TOP_MODULATE: break;
    case GFX_TOP_MODULATE2X: scale = 2.0f; break;
    case GFX_TOP_MODULATE4X: scale = 4.0f; break;
    case GFX_TOP_ADD: mode = GL_ADD; break;
    case GFX_TOP_ADDSIGNED2X: scale = 2.0f; // fall through
    case GFX_TOP_ADDSIGNED: mode = GL_ADD_SIGNED; break;
    case GFX_TOP_SUBTRACT: mode = GL_SUBTRACT; break;
    // Bump maps pass the colour on undisturbed, leaving the next stage unperturbed.
    default: mode = GL_REPLACE; arg1 = GFX_TA_CURRENT; break;
    }
    glTexEnvi(GL_TEXTURE_ENV, alpha ? GL_COMBINE_ALPHA : GL_COMBINE_RGB, mode);
    glTexEnvi(GL_TEXTURE_ENV, alpha ? GL_SOURCE0_ALPHA : GL_SOURCE0_RGB, Source(arg1));
    glTexEnvi(GL_TEXTURE_ENV, alpha ? GL_OPERAND0_ALPHA : GL_OPERAND0_RGB, Operand(arg1, alpha));
    glTexEnvi(GL_TEXTURE_ENV, alpha ? GL_SOURCE1_ALPHA : GL_SOURCE1_RGB, Source(arg2));
    glTexEnvi(GL_TEXTURE_ENV, alpha ? GL_OPERAND1_ALPHA : GL_OPERAND1_RGB, Operand(arg2, alpha));
    glTexEnvf(GL_TEXTURE_ENV, alpha ? GL_ALPHA_SCALE : GL_RGB_SCALE, scale);
}

GfxViewport ToTarget(const GfxViewport &v, int screenW, int screenH, bool backBuffer, int targetW, int targetH)
{
    if (!backBuffer || screenW <= 0 || screenH <= 0 || (screenW == targetW && screenH == targetH))
        return v;
    float kx = (float)targetW / screenW, ky = (float)targetH / screenH;
    int x0 = std::clamp((int)lroundf(v.x * kx), 0, targetW);
    int y0 = std::clamp((int)lroundf(v.y * ky), 0, targetH);
    int x1 = std::clamp((int)lroundf((v.x + v.width) * kx), x0, targetW);
    int y1 = std::clamp((int)lroundf((v.y + v.height) * ky), y0, targetH);
    GfxViewport r = v;
    r.x = x0;
    r.y = y0;
    r.width = x1 - x0;
    r.height = y1 - y0;
    return r;
}

// Caches of what is set in OpenGL, compared as bytes (no padding in these).
template <class T> bool Changed(T &cache, const T &key)
{
    if (memcmp(&cache, &key, sizeof(T)) == 0)
        return false;
    memcpy(&cache, &key, sizeof(T));
    return true;
}

struct RasterKey { int blend, src, dst, alphaTest, alphaFunc, alphaRef, depthTest, depthWrite, depthFunc, cull; };
struct FogKey { int kind; float start, end; DWORD color; };
struct LightKey {
    int lit, colorSum, specular, localViewer, normalize, colorVertex;
    DWORD ambient;
    int sources[4], enabled[8];
    GfxMaterial material;
    GfxLight lights[8];
    GfxMatrix view;
};
struct ModelKey { int tl; GfxMatrix world, view; };
struct ProjKey { int tl, flip; float w, h; GfxMatrix projection; };
struct ViewKey { GLint viewport[4], scissor[4]; float minZ, maxZ; };
struct StageEnvKey {
    int kind;   // 0 off, 1 2D, 2 cube
    int colorOp, colorArg1, colorArg2, alphaOp, alphaArg1, alphaArg2;
    DWORD factor;
    int reflect, transform;
    GfxMatrix matrix;
};
struct StageKey {
    StageEnvKey env;
    GLuint texture;
};
struct Cache {
    RasterKey raster;
    FogKey fog;
    LightKey light;
    ModelKey model;
    ProjKey proj;
    ViewKey view;
    StageKey stage[2];
};

enum { FOG_OFF, FOG_DEPTH, FOG_SPECULAR, FOG_W };

struct TglTexture {
    GLuint id = 0;
    bool specified = false;
    GLint minFilter = -1, magFilter = -1, wrap = -1;
};

struct Vertex {
    float pos[4];
    float normal[3];
    uint8_t color[4], specular[4];
    float fog;
    float uv[2][2];
    float fogUV[2];
};

struct StaticVertex {
    float pos[3];
    float normal[3];
    uint8_t color[4];
    uint8_t specular[4];
    float uv[2][2];
};
static_assert(sizeof(StaticVertex) == sizeof(GfxVertex), "StaticVertex must match GfxVertex stride");

struct SliceBounds {
    uint32_t firstByte, count;
    float center[3], halfDiag;
};

struct TglVertexBuffer {
    GLuint vbo = 0;
    uint32_t version = 0;
    uint32_t vertexCount = 0;
    bool opaqueAlpha = false;
    bool fullBoundsValid = false;
    float fullCenter[3] = {};
    float fullHalfDiag = 0.0f;
    std::vector<SliceBounds> slices;
};

struct Executor : GfxExecutor {
    SDL_Window *window = nullptr;
    SDL_GLContext context = nullptr;
    int backW = 0, backH = 0;
    int backX = 0, backY = 0;
    int winW = 0, winH = 0;
    int capW = 0, capH = 0;
    bool directPresent = false;
    GLuint white = 0, present = 0, saved = 0, fogRamp = 0;
    int savedW = 0, savedH = 0, savedUsedW = 0, savedUsedH = 0;
    bool smooth = true, hasFogCoord = false, hasSecondaryColor = false, hasVBO = false, fogUnit2 = false;
    int fogUnit = -1;
    DWORD fogColor = 0;
    int swapInterval = -2, shownW = 0, shownH = 0;
    GfxTexture *target = nullptr;
    int targetW = 0, targetH = 0;
    Cache cache;
    const GfxDrawState *lastState = nullptr;
    bool lastTL = false;
    bool lastSmoothPoint = false;
    uint32_t lastViewportGen = 0, lastRasterGen = 0, lastFogGen = 0;
    uint32_t lastStageEnvGen[2] = { 0, 0 }, lastStageTexGen[2] = { 0, 0 };
    bool lastStageTL = false, lastStageSmooth = false;
    uint32_t lastLightGen = 0, lastLightViewGen = 0;
    bool lastLightPointsOff = false;
    uint32_t lastModelWorldGen = 0, lastModelViewGen = 0;
    uint32_t lastProjGen = 0;
    bool lastProjTL = false, lastProjFlip = false;
    float lastProjW = 0.0f, lastProjH = 0.0f;
    uint32_t cachedViewGen = 0;
    float viewMirrored[16] = {};
    uint32_t cachedWorldScaleGen = 0;
    float cachedWorldScale = 1.0f;
    GLuint boundVbo = 0;
    bool boundSet0 = false, boundSet1 = false, boundVboPtrsValid = false, boundVboHasNormal = false, boundVboHasUv1 = false;
    bool vboStaleClientPtrs = false;
    int clientTexUnit = -1;
    uint32_t laGen = 0;
    bool laHasPointLight = false, laHasFlat = false, laLitLightsOk = false;
    int laPointCount = 0;
    int laPointIdx[8] = {};
    float laFlat[4] = {};
    int litMode = 0;                // 0 unset, 1 full, 2 flat
    uint32_t litFlatGen = 0;
    float litFadeA = 1.0f, litFadeB = 0.0f;
    bool fadeBlendActive = false;
    int fogKind = FOG_OFF;
    FogKey emulatedFog = { FOG_OFF, 0.0f, 1.0f, 0 };
    bool colorSum = false;
    bool cpuLighting = false;       // the vertex colours lit here (LightVertices, FlatEmissive)
    bool pointsOff = false;         // point and spot lights out of this draw's reach
    GLuint litProgram = 0;          // LitShape/FlatShape draws, lit in GLSL (0: on the CPU)
    bool program = false;           // litProgram in use
    GLint uWorld = -1, uLight[5];
    GfxMatrix litWorld;
    float litLight[5][4];
    GfxViewport drawViewport;
    int arrays[4] = { -1, -1, 1, 1 }; // secondary colour, fog coord, normal, texcoord1
    std::vector<Vertex> scratch;
    std::vector<StaticVertex> staticScratch;
    std::vector<uint16_t> rebasedIndices;
    std::vector<uint8_t> pixels;
    std::vector<GfxVertexBuffer *> vbos;

    ~Executor() override
    {
        while (!vbos.empty())
            DestroyVertexBuffer(vbos.back());
        if (context != nullptr) {
            if (litProgram != 0)
                glDeleteProgram(litProgram);
            if (white != 0)
                glDeleteTextures(1, &white);
            if (present != 0)
                glDeleteTextures(1, &present);
            if (saved != 0)
                glDeleteTextures(1, &saved);
            if (fogRamp != 0)
                glDeleteTextures(1, &fogRamp);
            SDL_GL_DestroyContext(context);
        }
    }

    void UnbindVbo()
    {
        if (boundVbo != 0) {
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            boundVbo = 0;
            vboStaleClientPtrs = true;
        }
        boundVboPtrsValid = false;
        boundVboHasNormal = false;
        boundVboHasUv1 = false;
    }

    void ClientTexUnit(int unit)
    {
        if (clientTexUnit != unit) {
            glClientActiveTexture(GL_TEXTURE0 + unit);
            clientTexUnit = unit;
        }
    }

    void Invalidate()
    {
        memset(&cache, 0xff, sizeof(cache));
        fogUnit = -1;
        lastState = nullptr;
        lastViewportGen = 0;
        lastRasterGen = 0;
        lastFogGen = 0;
        lastStageEnvGen[0] = lastStageEnvGen[1] = 0;
        lastStageTexGen[0] = lastStageTexGen[1] = 0;
        lastLightGen = 0;
        lastLightViewGen = 0;
        lastModelWorldGen = 0;
        lastModelViewGen = 0;
        lastProjGen = 0;
        cachedViewGen = 0;
        cachedWorldScaleGen = 0;
        laGen = 0;
        fadeBlendActive = false;
        clientTexUnit = -1;
        UseProgram(false);
        UnbindVbo();
    }

    void BindUnit0(GLenum kind, GLuint id)
    {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(kind, id);
        cache.stage[0].texture = ~0u;
        lastStageTexGen[0] = 0;
        lastStageEnvGen[0] = 0;
        if (fogUnit == 0)
            fogUnit = -1;
        lastState = nullptr;
    }

    GLuint Texture2D(int w, int h, const void *data)
    {
        GLuint id;
        glGenTextures(1, &id);
        BindUnit0(GL_TEXTURE_2D, id);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
        return id;
    }

    // ---- device ----

    bool CreateDevice()
    {
        window = Platform_GetWindow();
        if (window == NULL) {
            Sys_Log("gfx: no window");
            return false;
        }
        context = SDL_GL_CreateContext(window);
        if (context == nullptr) {
            Sys_Log("gfx: no TinyGL context: %s", SDL_GetError());
            return false;
        }
        SDL_GL_MakeCurrent(window, context);
        const char *ext = (const char *)glGetString(GL_EXTENSIONS);
        auto has = [ext](const char *name) { return ext != NULL && strstr(ext, name) != NULL; };
        Sys_Log("gfx: TinyGL %s, %s; fog_coord %d secondary_color %d texture_env_combine %d cube_map %d",
                (const char *)glGetString(GL_RENDERER), (const char *)glGetString(GL_VERSION), has("GL_EXT_fog_coord"),
                has("GL_EXT_secondary_color"), has("GL_ARB_texture_env_combine"), has("GL_ARB_texture_cube_map"));
        hasFogCoord = has("GL_EXT_fog_coord");
        hasSecondaryColor = has("GL_EXT_secondary_color");
        hasVBO = has("GL_ARB_vertex_buffer_object") && !getenv("OPENCMR2_TINYGL_NO_VBO");
        smooth = Platform_GetSettingInt("video.smooth_scaling", 1) != 0;
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        // All pack reads are 4-byte GL_RGBA; alignment 4 avoids TinyGL R500 pack=1 issues.
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glEnable(GL_SCISSOR_TEST);
        glFrontFace(GL_CW);
        glEnableClientState(GL_VERTEX_ARRAY);
        glEnableClientState(GL_NORMAL_ARRAY);
        glEnableClientState(GL_COLOR_ARRAY);
        for (int i = 0; i < 2; i++) {
            glActiveTexture(GL_TEXTURE0 + i);
            glClientActiveTexture(GL_TEXTURE0 + i);
            glEnableClientState(GL_TEXTURE_COORD_ARRAY);
            glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE);
            glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_REFLECTION_MAP);
            glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, GL_REFLECTION_MAP);
            glTexGeni(GL_R, GL_TEXTURE_GEN_MODE, GL_REFLECTION_MAP);
        }
        static const uint8_t one[4] = { 255, 255, 255, 255 };
        white = Texture2D(1, 1, one);
        uint8_t ramp[256 * 4];
        for (int i = 0; i < 256; i++)
            memset(ramp + 4 * i, i, 4);
        fogRamp = Texture2D(256, 1, ramp);
        if (!getenv("OPENCMR2_TINYGL_NO_GLSL"))
            litProgram = LitProgram();
        Invalidate();
        return true;
    }

    // LightVertices for LitShape draws; step() as TinyGL cannot link "c ? a : b".
    GLuint LitProgram()
    {
        static const char *vs =
            "uniform mat4 world; uniform vec4 l0, l1, l2, l3, l4; varying vec4 col; varying vec2 uv;"
            " void main() { gl_Position = ftransform(); uv = gl_MultiTexCoord0.xy;"
            " vec3 d = l0.xyz - (world * gl_Vertex).xyz; float dd = dot(d, d); float r = inversesqrt(max(dd, 1e-12));"
            " float att = step(dd, l0.w) / (l1.x + l1.y * dd * r + l1.z * dd);"
            " float ndl = max(dot((world * vec4(gl_Normal, 0.0)).xyz, d) * r, 0.0);"
            " vec3 ep = (gl_ModelViewMatrix * gl_Vertex).xyz;"
            " float df = clamp(l2.w - length(ep) * l3.w, 0.0, 1.0);"
            " df = df * df * (3.0 - 2.0 * df);"
            " col = vec4(clamp(gl_Color.rgb + l2.rgb + att * (l3.rgb + ndl * l4.rgb), 0.0, 1.0), l4.a * df); }";
        static const char *fs =
            "uniform sampler2D t0; varying vec4 col; varying vec2 uv; void main() { gl_FragColor = texture2D(t0, uv) * col; }";
        GLuint p = glCreateProgram();
        const char *src[2] = { vs, fs };
        for (int i = 0; i < 2; i++) {
            GLuint sh = glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
            glShaderSource(sh, 1, &src[i], NULL);
            glCompileShader(sh);
            glAttachShader(p, sh);
            glDeleteShader(sh);
        }
        glLinkProgram(p);
        GLint ok = 0;
        glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) {
            char log[256] = "";
            glGetProgramInfoLog(p, sizeof(log), NULL, log);
            Sys_Log("gfx: no GLSL lighting: %s", log);
            glDeleteProgram(p);
            return 0;
        }
        glUseProgram(p);
        glUniform1i(glGetUniformLocation(p, "t0"), 0);
        uWorld = glGetUniformLocation(p, "world");
        static const float id[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
        glUniformMatrix4fv(uWorld, 1, GL_FALSE, id);
        for (int i = 0; i < 5; i++) {
            const char name[3] = { 'l', (char)('0' + i), 0 };
            uLight[i] = glGetUniformLocation(p, name);
        }
        glUseProgram(0);
        memcpy(&litWorld, id, sizeof(litWorld));
        memset(litLight, 0xff, sizeof(litLight));
        return p;
    }

    void UseProgram(bool on)
    {
        if (on == program)
            return;
        glUseProgram(on ? litProgram : 0);
        program = on;
    }

    bool SetVideoMode(int width, int height, bool fullscreen) override
    {
        if (context == nullptr && !CreateDevice())
            return false;
        capW = width;
        capH = height;
        if (directPresent || backX != 0 || backY != 0 || width != backW || height != backH) {
            glDeleteTextures(1, &present);
            present = 0;
            directPresent = false;
            backX = 0;
            backY = 0;
            backW = width;
            backH = height;
        }
        // Size a hidden window before showing (MorphOS SDL3 cannot grow an open window),
        // but show before entering fullscreen so TinyGL never transitions a hidden fullscreen window.
        if (!fullscreen) {
            Gfx_SetWindowMode(window, false, capW, capH);
            SDL_ShowWindow(window);
        } else {
            SDL_ShowWindow(window);
            Gfx_SetWindowMode(window, true, capW, capH);
        }
        SDL_SyncWindow(window);
        Invalidate();
        AdoptWindowSize();
        if (target == NULL) {
            targetW = backW;
            targetH = backH;
        }
        return true;
    }

    // Keep the back buffer within the window drawable. On drawables larger than
    // 2048 pixels in either dimension TinyGL's glCopyTexSubImage2D overflows
    // TX_FORMAT0's 11-bit size fields and samples the top rows, so render
    // directly into the presentation rectangle instead of copying.
    void AdoptWindowSize(bool stretch = false)
    {
        int sw = 0, sh = 0;
        if (!SDL_GetWindowSizeInPixels(window, &sw, &sh) || sw <= 0 || sh <= 0)
            return;
        if (sw != winW || sh != winH) {
            winW = sw;
            winH = sh;
            Invalidate();
        }
        if ((sw > 2048 || sh > 2048) && capW > 0 && capH > 0) {
            PresentationRect rect = GetPresentationRect(capW, capH, sw, sh, stretch);
            int nx = rect.x;
            int ny = sh - rect.y - rect.height;
            if (!directPresent || nx != backX || ny != backY || rect.width != backW || rect.height != backH) {
                glDeleteTextures(1, &present);
                present = 0;
                directPresent = true;
                backX = nx;
                backY = ny;
                backW = rect.width;
                backH = rect.height;
                Invalidate();
            }
            if (target == NULL) {
                targetW = backW;
                targetH = backH;
            }
            return;
        }
        int bw = sw, bh = sh;
        if (capW > 0 && bw > capW)
            bw = capW;
        if (capH > 0 && bh > capH)
            bh = capH;
        if (directPresent || backX != 0 || backY != 0 || bw != backW || bh != backH) {
            if (bw != capW || bh != capH)
                Sys_Log("gfx: %dx%d asked, the window took %dx%d", capW, capH, bw, bh);
            glDeleteTextures(1, &present);
            present = 0;
            directPresent = false;
            backX = 0;
            backY = 0;
            backW = bw;
            backH = bh;
            Invalidate();
        }
        if (target == NULL) {
            targetW = backW;
            targetH = backH;
        }
    }

    void SetFullscreen(bool fullscreen) override
    {
        Gfx_SetWindowMode(window, fullscreen, capW > 0 ? capW : backW, capH > 0 ? capH : backH);
        // MorphOS SDL3 recreates the TinyGL bitmap on fullscreen switches and resets GL viewport/scissor.
        Invalidate();
        AdoptWindowSize();
    }

    float RenderScale() const override
    {
        if (!directPresent || capW <= 0 || capH <= 0 || winW <= 0 || winH <= 0)
            return 1.0f;
        return (float)GetPresentationRect(capW, capH, winW, winH, false).height / capH;
    }

    // ---- textures ----

    // A level as RGBA bytes (Direct3D's colours are 0xAARRGGBB words).
    void ToBytes(int format, const uint8_t *src, int w, int h)
    {
        size_t n = (size_t)w * h;
        pixels.resize(n * 4);
        if (format == GFX_FORMAT_BC1 || format == GFX_FORMAT_BC3) {
            int bw = (w + 3) / 4, blockBytes = format == GFX_FORMAT_BC1 ? 8 : 16;
            uint32_t block[16];
            for (int b = 0; b < bw * ((h + 3) / 4); b++) {
                Gfx_DecodeBlock(format, src + b * blockBytes, block);
                for (int i = 0; i < 16; i++) {
                    int x = b % bw * 4 + i % 4, y = b / bw * 4 + i / 4;
                    if (x < w && y < h)
                        Bytes(block[i], &pixels[((size_t)y * w + x) * 4]);
                }
            }
            return;
        }
        for (size_t i = 0; i < n; i++)
            Bytes(((const uint32_t *)src)[i], &pixels[i * 4]);
    }

    void Upload(GfxTexture *t, TglTexture *g)
    {
        bool cube = (t->flags & GFX_TEXTURE_CUBE) != 0, bump = t->format == GFX_FORMAT_BUMP_DUDVL;
        BindUnit0(cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D, g->id);
        if (!g->specified)
            glTexParameteri(cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, t->mipLevels - 1);
        GLint internal = t->format == GFX_FORMAT_BGRX8 || bump ? GL_RGB : GL_RGBA;
        for (int f = 0; f < (cube ? 6 : 1); f++)
            for (int m = 0; m < t->mipLevels; m++) {
                int w = std::max(1, t->width >> m), h = std::max(1, t->height >> m);
                const void *data = t->levels[f][m].data();
                if (!bump) {
                    ToBytes(t->format, t->levels[f][m].data(), w, h);
                    data = pixels.data();
                }
                GLenum face = cube ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + f : GL_TEXTURE_2D;
                GLenum format = bump ? GL_RGB : GL_RGBA;
                if (g->specified)
                    glTexSubImage2D(face, m, 0, 0, w, h, format, GL_UNSIGNED_BYTE, data);
                else
                    glTexImage2D(face, m, internal, w, h, 0, format, GL_UNSIGNED_BYTE, data);
            }
        g->specified = true;
    }

    TglTexture *Ensure(GfxTexture *t)
    {
        TglTexture *g = (TglTexture *)t->gpu;
        if (g == NULL) {
            t->gpu = g = new TglTexture;
            glGenTextures(1, &g->id);
            t->dirty = true;
        }
        if (t->dirty) {
            Upload(t, g);
            t->dirty = false;
        }
        return g;
    }

    void DestroyTexture(GfxTexture *t) override
    {
        TglTexture *g = (TglTexture *)t->gpu;
        if (g == NULL)
            return;
        if (context != nullptr)
            glDeleteTextures(1, &g->id);
        delete g;
        t->gpu = NULL;
        Invalidate();
    }

    TglVertexBuffer *EnsureVertexBuffer(GfxVertexBuffer *b)
    {
        TglVertexBuffer *g = (TglVertexBuffer *)b->gpu;
        if (g == nullptr) {
            b->gpu = g = new TglVertexBuffer;
            glGenBuffers(1, &g->vbo);
            vbos.push_back(b);
        }
        if (g->version != b->version) {
            const uint32_t count = (uint32_t)b->vertices.size();
            staticScratch.resize(count);
            const GfxVertex *src = b->vertices.data();
            StaticVertex *dst = staticScratch.data();
            uint32_t alphaAnd = 0xff000000u;
            for (uint32_t i = 0; i < count; i++) {
                const GfxVertex &v = src[i];
                StaticVertex &o = dst[i];
                o.pos[0] = v.x;
                o.pos[1] = v.y;
                o.pos[2] = v.z;
                o.normal[0] = v.nx;
                o.normal[1] = v.ny;
                o.normal[2] = v.nz;
                alphaAnd &= v.diffuse;
                Bytes(v.diffuse, o.color);
                Bytes(v.specular, o.specular);
                o.uv[0][0] = v.u0;
                o.uv[0][1] = v.v0;
                o.uv[1][0] = v.u1;
                o.uv[1][1] = v.v1;
            }
            glBindBuffer(GL_ARRAY_BUFFER, g->vbo);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(count * sizeof(StaticVertex)), dst, GL_STATIC_DRAW);
            boundVbo = g->vbo;
            boundVboPtrsValid = false;
            g->version = b->version;
            g->vertexCount = count;
            g->opaqueAlpha = (alphaAnd & 0xff000000u) == 0xff000000u;
            g->fullBoundsValid = false;
            g->slices.clear();
        }
        return g;
    }

    void DestroyVertexBuffer(GfxVertexBuffer *b) override
    {
        TglVertexBuffer *g = (TglVertexBuffer *)b->gpu;
        if (g == nullptr)
            return;
        if (boundVbo == g->vbo)
            UnbindVbo();
        if (context != nullptr && g->vbo != 0)
            glDeleteBuffers(1, &g->vbo);
        auto it = std::find(vbos.begin(), vbos.end(), b);
        if (it != vbos.end()) {
            *it = vbos.back();
            vbos.pop_back();
        }
        delete g;
        b->gpu = nullptr;
    }

    static void ComputeSphere(const GfxVertex *src, uint32_t count, float center[3], float &halfDiag)
    {
        float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
        for (uint32_t i = 0; i < count; i++) {
            const GfxVertex &v = src[i];
            if (v.x < lo[0]) lo[0] = v.x;
            if (v.x > hi[0]) hi[0] = v.x;
            if (v.y < lo[1]) lo[1] = v.y;
            if (v.y > hi[1]) hi[1] = v.y;
            if (v.z < lo[2]) lo[2] = v.z;
            if (v.z > hi[2]) hi[2] = v.z;
        }
        center[0] = (lo[0] + hi[0]) * 0.5f;
        center[1] = (lo[1] + hi[1]) * 0.5f;
        center[2] = (lo[2] + hi[2]) * 0.5f;
        const float dx = hi[0] - lo[0], dy = hi[1] - lo[1], dz = hi[2] - lo[2];
        halfDiag = 0.5f * sqrtf(dx * dx + dy * dy + dz * dz);
    }

    static void GetBufferBounds(const GfxVertexBuffer *b, TglVertexBuffer *g, uint32_t firstByte, uint32_t count,
                                float center[3], float &halfDiag)
    {
        if (firstByte == 0 && count == g->vertexCount) {
            if (!g->fullBoundsValid) {
                ComputeSphere(b->vertices.data(), count, g->fullCenter, g->fullHalfDiag);
                g->fullBoundsValid = true;
            }
            memcpy(center, g->fullCenter, sizeof(g->fullCenter));
            halfDiag = g->fullHalfDiag;
            return;
        }
        for (const SliceBounds &sb : g->slices) {
            if (sb.firstByte == firstByte && sb.count == count) {
                memcpy(center, sb.center, sizeof(sb.center));
                halfDiag = sb.halfDiag;
                return;
            }
        }
        SliceBounds sb;
        sb.firstByte = firstByte;
        sb.count = count;
        ComputeSphere((const GfxVertex *)((const uint8_t *)b->vertices.data() + firstByte), count, sb.center,
                      sb.halfDiag);
        g->slices.push_back(sb);
        memcpy(center, sb.center, sizeof(sb.center));
        halfDiag = sb.halfDiag;
    }

    void ReadTexture(GfxTexture *t) override
    {
        TglTexture *g = (TglTexture *)t->gpu;
        if (g == NULL || (t->format != GFX_FORMAT_BGRX8 && t->format != GFX_FORMAT_BGRA8))
            return;
        bool cube = (t->flags & GFX_TEXTURE_CUBE) != 0;
        BindUnit0(cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D, g->id);
        size_t n = (size_t)t->width * t->height;
        pixels.resize(n * 4);
        for (int f = 0; f < (cube ? 6 : 1); f++) {
            glGetTexImage(cube ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + f : GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                          pixels.data());
            ToWords(pixels.data(), (uint32_t *)t->levels[f][0].data(), n);
        }
    }

    void SetSampler(int unit, GfxTexture *t, const GfxStageState &st, GLenum kind, bool unitActive, bool smoothPoint)
    {
        TglTexture *g = (TglTexture *)t->gpu;
        bool forceLinear = smoothPoint && kind == GL_TEXTURE_2D && st.magFilter == GFX_FILTER_POINT &&
                           st.mipFilter == GFX_MIPFILTER_NONE;
        bool linear = forceLinear || st.minFilter == GFX_FILTER_LINEAR;
        GLint minFilter = linear ? GL_LINEAR : GL_NEAREST;
        if (t->mipLevels > 1 && st.mipFilter == GFX_MIPFILTER_LINEAR)
            minFilter = linear ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_LINEAR;
        else if (t->mipLevels > 1 && st.mipFilter == GFX_MIPFILTER_POINT)
            minFilter = linear ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST;
        GLint magFilter = (forceLinear || st.magFilter == GFX_FILTER_LINEAR) ? GL_LINEAR : GL_NEAREST;
        GLint wrap = st.address == GFX_ADDRESS_CLAMP    ? GL_CLAMP_TO_EDGE
                     : st.address == GFX_ADDRESS_MIRROR ? GL_MIRRORED_REPEAT
                                                        : GL_REPEAT;
        if (g->minFilter == minFilter && g->magFilter == magFilter && g->wrap == wrap)
            return;
        if (!unitActive)
            glActiveTexture(GL_TEXTURE0 + unit);
        if (g->minFilter != minFilter)
            glTexParameteri(kind, GL_TEXTURE_MIN_FILTER, g->minFilter = minFilter);
        if (g->magFilter != magFilter)
            glTexParameteri(kind, GL_TEXTURE_MAG_FILTER, g->magFilter = magFilter);
        if (g->wrap != wrap) {
            g->wrap = wrap;
            glTexParameteri(kind, GL_TEXTURE_WRAP_S, wrap);
            glTexParameteri(kind, GL_TEXTURE_WRAP_T, wrap);
            if (kind == GL_TEXTURE_CUBE_MAP)
                glTexParameteri(kind, GL_TEXTURE_WRAP_R, wrap);
        }
        if (unit < 2 && cache.stage[1 - unit].texture == g->id)
            lastStageTexGen[1 - unit] = 0;
    }

    // ---- targets ----

    GLint Y(const GfxViewport &v) const
    {
        return target != NULL ? (GLint)v.y : targetH - (GLint)v.y - (GLint)v.height;
    }

    // Draws the w x h corner of texture tex (tw x th) upright over the window
    // pixels x, y, dw, dh.
    void Blit(GLuint tex, int tw, int th, int w, int h, int x, int y, int dw, int dh, bool linear)
    {
        UseProgram(false);
        glViewport(x, y, dw, dh);
        glScissor(x, y, dw, dh);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_BLEND);
        glDisable(GL_ALPHA_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_FOG);
        glDisable(GL_LIGHTING);
        glDisable(GL_COLOR_SUM);
        FogUnit2(false);
        glActiveTexture(GL_TEXTURE1);
        glDisable(GL_TEXTURE_2D);
        glDisable(GL_TEXTURE_CUBE_MAP);
        BindUnit0(GL_TEXTURE_2D, tex);
        glDisable(GL_TEXTURE_CUBE_MAP);
        glEnable(GL_TEXTURE_2D);
        glDisable(GL_TEXTURE_GEN_S);
        glDisable(GL_TEXTURE_GEN_T);
        glDisable(GL_TEXTURE_GEN_R);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
        Combine(false, GFX_TOP_SELECTARG1, GFX_TA_TEXTURE, GFX_TA_TEXTURE);
        Combine(true, GFX_TOP_SELECTARG1, GFX_TA_TEXTURE, GFX_TA_TEXTURE);
        glMatrixMode(GL_TEXTURE);
        glLoadIdentity();
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
        float s = (float)w / tw, t = (float)h / th;
        glBegin(GL_TRIANGLE_STRIP);
        glTexCoord2f(0.0f, 0.0f);
        glVertex2f(-1.0f, -1.0f);
        glTexCoord2f(s, 0.0f);
        glVertex2f(1.0f, -1.0f);
        glTexCoord2f(0.0f, t);
        glVertex2f(-1.0f, 1.0f);
        glTexCoord2f(s, t);
        glVertex2f(1.0f, 1.0f);
        glEnd();
        Invalidate();
    }

    // Leaving a target copies it into its texture; a target's drawing
    // covers the back buffer's corner, kept in saved meanwhile.
    void SetTarget(GfxTexture *t)
    {
        if (t == target)
            return;
        const bool wideDrawable = winW > 2048 || winH > 2048;
        glDisable(GL_SCISSOR_TEST);
        if (target != NULL) {
            GfxTexture *root = target->cube != NULL ? target->cube : target;
            bool cube = (root->flags & GFX_TEXTURE_CUBE) != 0;
            BindUnit0(cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D, Ensure(root)->id);
            if (cube || wideDrawable) {
                // TinyGL cannot copy into a cube face (GL_INVALID_VALUE) or from drawables larger than 2048 px.
                pixels.resize((size_t)root->width * root->height * 4);
                glReadPixels(0, 0, root->width, root->height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
                glTexSubImage2D(cube ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + target->face : GL_TEXTURE_2D, 0, 0, 0,
                                root->width, root->height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            } else {
                glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, root->width, root->height);
            }
        } else {
            GfxTexture *next = t->cube != NULL ? t->cube : t;
            int limW = winW > 0 ? winW : backW, limH = winH > 0 ? winH : backH;
            int w = std::min(next->width, limW), h = std::min(next->height, limH);
            if (w > savedW || h > savedH) {
                glDeleteTextures(1, &saved);
                savedW = Pow2(std::max(w, savedW));
                savedH = Pow2(std::max(h, savedH));
                saved = Texture2D(savedW, savedH, NULL);
            }
            BindUnit0(GL_TEXTURE_2D, saved);
            if (wideDrawable) {
                pixels.resize((size_t)w * h * 4);
                glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            } else {
                glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h);
            }
            savedUsedW = w;
            savedUsedH = h;
        }
        glEnable(GL_SCISSOR_TEST);
        target = t;
        if (t == NULL) {
            targetW = backW;
            targetH = backH;
            Blit(saved, savedW, savedH, savedUsedW, savedUsedH, 0, 0, savedUsedW, savedUsedH, false);
            // The corner's depth comes back cleared (as before the cube maps of a race).
            glDepthMask(GL_TRUE);
            glClearDepth(1.0);
            glClear(GL_DEPTH_BUFFER_BIT);
        } else {
            GfxTexture *root = t->cube != NULL ? t->cube : t;
            Ensure(root);
            targetW = root->width;
            targetH = root->height;
        }
        // Direct3D's front faces are clockwise, and upside down counter-clockwise.
        glFrontFace(t != NULL ? GL_CCW : GL_CW);
        Invalidate();
    }

    // A clear of a rectangle of the target, as Direct3D's: the depth buffer is
    // cleared even where depth writes are off.
    void Clear(const GfxCommand &c)
    {
        GLbitfield mask = 0;
        if (c.clearFlags & GFX_CLEAR_TARGET) {
            float rgba[4];
            Color(c.clearColor, rgba);
            glClearColor(rgba[0], rgba[1], rgba[2], rgba[3]);
            mask |= GL_COLOR_BUFFER_BIT;
        }
        bool restoreDepthMask = false;
        if (c.clearFlags & GFX_CLEAR_ZBUFFER) {
            glClearDepth(c.clearZ);
            if (cache.raster.depthWrite != 1) {
                glDepthMask(GL_TRUE);
                restoreDepthMask = cache.raster.depthWrite == 0;
            }
            mask |= GL_DEPTH_BUFFER_BIT;
        }
        if (mask == 0)
            return;
        int effW = c.clearScreenW > 0 ? c.clearScreenW : (directPresent ? capW : 0);
        int effH = c.clearScreenH > 0 ? c.clearScreenH : (directPresent ? capH : 0);
        GfxViewport v = ToTarget(c.clearViewport, effW, effH, target == NULL, targetW, targetH);
        // Disable scissor only when clearing the entire window drawable.
        if (target == NULL && backX == 0 && backY == 0 && targetW == winW && targetH == winH &&
            v.x == 0 && v.y == 0 && (int)v.width == targetW && (int)v.height == targetH) {
            glDisable(GL_SCISSOR_TEST);
            glClear(mask);
            glEnable(GL_SCISSOR_TEST);
        } else {
            GLint sx = (target == NULL ? backX : 0) + (GLint)v.x;
            GLint sy = (target == NULL ? backY : 0) + Y(v);
            if (cache.view.scissor[0] != sx || cache.view.scissor[1] != sy ||
                cache.view.scissor[2] != (GLint)v.width || cache.view.scissor[3] != (GLint)v.height) {
                glScissor(sx, sy, v.width, v.height);
                cache.view.scissor[0] = -1;
                lastViewportGen = 0;
                lastState = nullptr;
            }
            glClear(mask);
        }
        if (restoreDepthMask)
            glDepthMask(GL_FALSE);
    }

    // ---- draw state ----

    void SetViewport(GLint x, GLint y, GLint w, GLint h, float minZ, float maxZ, const GfxViewport &clip, GLint ox, GLint oy)
    {
        ViewKey k = { { x, y, w, h }, { ox + (GLint)clip.x, oy + Y(clip), (GLint)clip.width, (GLint)clip.height }, minZ, maxZ };
        if (!Changed(cache.view, k))
            return;
        glViewport(x, y, w, h);
        glScissor(k.scissor[0], k.scissor[1], k.scissor[2], k.scissor[3]);
        glDepthRange(minZ, maxZ);
    }

    void ApplyRaster(const GfxDrawState &s)
    {
        fadeBlendActive = false;
        RasterKey k = { s.alphaBlend, s.srcBlend, s.destBlend, s.alphaTest, s.alphaFunc, (int)(s.alphaRef & 0xff),
                        s.depthTest, s.depthTest && s.depthWrite, s.depthFunc, s.cull };
        if (!Changed(cache.raster, k))
            return;
        Toggle(GL_BLEND, k.blend);
        glBlendFunc(BlendFactor(k.src), BlendFactor(k.dst));
        Toggle(GL_ALPHA_TEST, k.alphaTest);
        glAlphaFunc(CompareFunc(k.alphaFunc), k.alphaRef / 255.0f);
        Toggle(GL_DEPTH_TEST, k.depthTest);
        glDepthMask(k.depthWrite ? GL_TRUE : GL_FALSE);
        glDepthFunc(CompareFunc(k.depthFunc));
        Toggle(GL_CULL_FACE, k.cull != GFX_CULL_NONE);
        // CULL_CW removes Direct3D's front faces, CULL_CCW its back ones.
        glCullFace(k.cull == GFX_CULL_CW ? GL_FRONT : GL_BACK);
    }

    // Temporarily enable alpha blending (and a 1/255 alpha-test floor) for
    // opaque horizon geometry dissolving into the sky/backdrop.
    void SetFadeBlend(const GfxDrawState &s, bool on)
    {
        if (on) {
            if (fadeBlendActive)
                return;
            fadeBlendActive = true;
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            if (s.alphaTest && (s.alphaRef & 0xff) > 1)
                glAlphaFunc(CompareFunc(s.alphaFunc), 1.0f / 255.0f);
            cache.raster.blend = -1;
            cache.raster.alphaRef = -1;
            lastRasterGen = 0;
        } else if (fadeBlendActive) {
            ApplyRaster(s);
            lastRasterGen = s.rasterGen;
        }
    }

    // Linear fog by depth, or by the factor in the vertices' specular alpha
    // (pre-transformed vertices, and 3D ones with neither vertex nor table
    // fog), or by 1/rhw (pre-transformed with table fog): the fog
    // coordinate. Exponential fog is not drawn, as in the shaders.
    void ApplyFog(const GfxDrawState &s, bool tl)
    {
        FogKey k = { FOG_OFF, 0.0f, 1.0f, 0 };
        emulatedFog.kind = FOG_OFF;
        if (s.fog) {
            if (tl)
                k.kind = s.fogTableMode == GFX_FOG_LINEAR ? FOG_W : FOG_SPECULAR;
            else if (s.fogTableMode == GFX_FOG_LINEAR ||
                     (s.fogTableMode == GFX_FOG_NONE && s.fogVertexMode == GFX_FOG_LINEAR))
                k.kind = FOG_DEPTH;
            else if (s.fogTableMode == GFX_FOG_NONE && s.fogVertexMode == GFX_FOG_NONE)
                k.kind = FOG_SPECULAR;
            if (k.kind == FOG_DEPTH || k.kind == FOG_W) {
                k.start = s.fogStart;
                k.end = s.fogEnd;
                if (k.start == k.end)
                    k.kind = FOG_OFF;
            }
            static const bool glFog = getenv("OPENCMR2_TINYGL_FOG") != NULL;
            if (((k.kind == FOG_SPECULAR || k.kind == FOG_W) && !hasFogCoord) || (k.kind == FOG_DEPTH && !glFog)) {
                emulatedFog = k;
                emulatedFog.color = s.fogColor;
                k.kind = FOG_OFF;
            }
            if (k.kind != FOG_OFF)
                k.color = s.fogColor;
        }
        fogKind = k.kind;
        if (!Changed(cache.fog, k))
            return;
        Toggle(GL_FOG, k.kind != FOG_OFF);
        if (k.kind == FOG_OFF)
            return;
        float color[4];
        Color(k.color, color);
        glFogi(GL_FOG_MODE, GL_LINEAR);
        glFogfv(GL_FOG_COLOR, color);
        glFogf(GL_FOG_START, k.start);
        glFogf(GL_FOG_END, k.end);
        glFogi(GL_FOG_COORDINATE_SOURCE, k.kind == FOG_DEPTH ? GL_FRAGMENT_DEPTH : GL_FOG_COORDINATE);
    }

    // Lights in world space, set with the view as the modelview. Eye space is
    // mirrored in z (OpenGL's eye looks down -z, Direct3D's down +z), for the
    // fog depth, the infinite viewer and the reflection vector.
    void ApplyLighting(const GfxDrawState &s, const GfxLightState &ls, bool tl)
    {
        const int lit = (!tl && s.lighting && !cpuLighting) ? 1 : 0;
        const int csum = (s.specular && !lit && hasSecondaryColor) ? 1 : 0;
        colorSum = csum != 0;
        if (!lit) {
            if (cache.light.lit == 0 && cache.light.colorSum == csum)
                return;
            cache.light.lit = 0;
            cache.light.colorSum = csum;
            lastLightGen = 0;
            Toggle(GL_COLOR_SUM, csum != 0);
            Toggle(GL_LIGHTING, false);
            glDisable(GL_COLOR_MATERIAL);
            return;
        }
        if (cache.light.lit == 1 && cache.light.colorSum == csum && lastLightGen == s.lightGen &&
            lastLightViewGen == s.viewGen && lastLightPointsOff == pointsOff)
            return;
        LightKey k;
        memset(&k, 0, sizeof(k));
        k.lit = 1;
        k.colorSum = csum;
        k.specular = s.specular;
        k.localViewer = s.localViewer;
        k.normalize = s.normalizeNormals;
        k.colorVertex = s.colorVertex;
        k.ambient = s.ambient;
        k.sources[0] = s.diffuseSource;
        k.sources[1] = s.specularSource;
        k.sources[2] = s.ambientSource;
        k.sources[3] = s.emissiveSource;
        for (int i = 0; i < 8; i++) {
            k.enabled[i] = ls.lightEnabled[i] && !(pointsOff && ls.lights[i].type != GFX_LIGHT_DIRECTIONAL);
            if (k.enabled[i])
                k.lights[i] = ls.lights[i];
        }
        k.material = ls.material;
        k.view = s.view;
        lastLightGen = s.lightGen;
        lastLightViewGen = s.viewGen;
        lastLightPointsOff = pointsOff;
        if (!Changed(cache.light, k))
            return;
        Toggle(GL_COLOR_SUM, false);
        Toggle(GL_LIGHTING, true);
        glDisable(GL_COLOR_MATERIAL);
        EnsureViewMirrored(s);
        glMatrixMode(GL_MODELVIEW);
        glLoadMatrixf(viewMirrored);
        memset(&cache.model, 0xff, sizeof(cache.model));
        lastModelWorldGen = 0;
        lastModelViewGen = 0;

        // One material colour can follow the vertex colour; an emissive one
        // with another is folded into the ambient term (exact but for the
        // attenuation of point lights' ambient). Specular colour 2 is the material's.
        const bool cv = s.colorVertex;
        const bool cE = cv && s.emissiveSource == GFX_MCS_COLOR1, cA = cv && s.ambientSource == GFX_MCS_COLOR1,
                   cD = cv && s.diffuseSource == GFX_MCS_COLOR1,
                   cS = cv && s.specular && s.specularSource == GFX_MCS_COLOR1;
        GLenum track = cA && cD ? GL_AMBIENT_AND_DIFFUSE : cD ? GL_DIFFUSE : cA ? GL_AMBIENT : cE ? GL_EMISSION
                       : cS                                ? GL_SPECULAR
                                                           : 0;
        float ambient[4], emissive[4] = { ls.material.emissive.r, ls.material.emissive.g, ls.material.emissive.b,
                                          ls.material.emissive.a };
        float lightAmbient = 1.0f;
        Color(s.ambient, ambient);
        if (cE && cA) {
            for (int c = 0; c < 3; c++) {
                ambient[c] += 1.0f;
                emissive[c] = 0.0f;
            }
        } else if (cE && cD) {
            track = GL_AMBIENT_AND_DIFFUSE;
            for (int c = 0; c < 3; c++) {
                float sum = ambient[c];
                for (int i = 0; i < 8; i++)
                    if (k.enabled[i])
                        sum += (&ls.lights[i].ambient.r)[c];
                emissive[c] = sum * (&ls.material.ambient.r)[c];
                ambient[c] = 1.0f;
            }
            lightAmbient = 0.0f;
        }
        float specular[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        if (s.specular)
            memcpy(specular, &ls.material.specular, sizeof(specular));
        glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE, &ls.material.diffuse.r);
        glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT, &ls.material.ambient.r);
        glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, specular);
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, emissive);
        glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, std::clamp(ls.material.power, 0.0f, 128.0f));
        if (track != 0) {
            glColorMaterial(GL_FRONT_AND_BACK, track);
            glEnable(GL_COLOR_MATERIAL);
        }
        glLightModelfv(GL_LIGHT_MODEL_AMBIENT, ambient);
        glLightModeli(GL_LIGHT_MODEL_LOCAL_VIEWER, s.localViewer);
        glLightModeli(GL_LIGHT_MODEL_COLOR_CONTROL, s.specular ? GL_SEPARATE_SPECULAR_COLOR : GL_SINGLE_COLOR);
        Toggle(GL_NORMALIZE, s.normalizeNormals);
        // OpenGL has no light range; spot lights fall off as cos^falloff out to phi.
        for (int i = 0; i < 8; i++) {
            GLenum light = GL_LIGHT0 + i;
            Toggle(light, k.enabled[i]);
            if (!k.enabled[i])
                continue;
            const GfxLight &l = ls.lights[i];
            glLightfv(light, GL_DIFFUSE, &l.diffuse.r);
            glLightfv(light, GL_SPECULAR, &l.specular.r);
            float a[4] = { l.ambient.r * lightAmbient, l.ambient.g * lightAmbient, l.ambient.b * lightAmbient,
                           l.ambient.a };
            glLightfv(light, GL_AMBIENT, a);
            bool directional = l.type == GFX_LIGHT_DIRECTIONAL, spot = l.type == GFX_LIGHT_SPOT;
            float position[4] = { directional ? -l.direction.x : l.position.x,
                                  directional ? -l.direction.y : l.position.y,
                                  directional ? -l.direction.z : l.position.z, directional ? 0.0f : 1.0f };
            glLightfv(light, GL_POSITION, position);
            glLightfv(light, GL_SPOT_DIRECTION, &l.direction.x);
            glLightf(light, GL_SPOT_CUTOFF, spot ? std::min(90.0f, l.phi * 28.6478898f) : 180.0f);
            glLightf(light, GL_SPOT_EXPONENT, spot ? std::clamp(l.falloff, 0.0f, 128.0f) : 0.0f);
            bool none = l.attenuation0 + l.attenuation1 + l.attenuation2 <= 0.0f;
            glLightf(light, GL_CONSTANT_ATTENUATION, none ? 1.0f : l.attenuation0);
            glLightf(light, GL_LINEAR_ATTENUATION, none ? 0.0f : l.attenuation1);
            glLightf(light, GL_QUADRATIC_ATTENUATION, none ? 0.0f : l.attenuation2);
        }
        // TinyGL 53.11 uploads the lighting constants only when lighting is switched on.
        glDisable(GL_LIGHTING);
        glEnable(GL_LIGHTING);
    }

    void EnsureViewMirrored(const GfxDrawState &s)
    {
        if (cachedViewGen == s.viewGen)
            return;
        memcpy(viewMirrored, &s.view, sizeof(viewMirrored));
        for (int r = 0; r < 4; r++)
            viewMirrored[r * 4 + 2] = -viewMirrored[r * 4 + 2];
        cachedViewGen = s.viewGen;
    }

    // Direct3D's row-vector matrices are OpenGL's column-major ones as they are.
    void ApplyMatrices(const GfxDrawState &s, bool tl, const GfxViewport &viewport)
    {
        const bool flip = target != NULL;
        if (tl) {
            if (cache.model.tl != 1) {
                cache.model.tl = 1;
                lastModelWorldGen = 0;
                lastModelViewGen = 0;
                glMatrixMode(GL_MODELVIEW);
                glLoadIdentity();
            }
        } else if (cache.model.tl != 0 || lastModelWorldGen != s.worldGen || lastModelViewGen != s.viewGen) {
            lastModelWorldGen = s.worldGen;
            lastModelViewGen = s.viewGen;
            cache.model.tl = 0;
            EnsureViewMirrored(s);
            glMatrixMode(GL_MODELVIEW);
            if (s.worldIdentity) {
                glLoadMatrixf(viewMirrored);
            } else {
                float m[16];
                const float *pa = &s.world._11, *pb = viewMirrored;
                for (int r = 0; r < 4; r++)
                    for (int c = 0; c < 4; c++)
                        m[r * 4 + c] = pa[r * 4] * pb[c] + pa[r * 4 + 1] * pb[4 + c] +
                                       pa[r * 4 + 2] * pb[8 + c] + pa[r * 4 + 3] * pb[12 + c];
                glLoadMatrixf(m);
            }
        }
        float pw, ph;
        if (tl) {
            int lw = target == NULL ? (s.screenW > 0 ? s.screenW : (directPresent && capW > 0 ? capW : targetW)) : targetW;
            int lh = target == NULL ? (s.screenH > 0 ? s.screenH : (directPresent && capH > 0 ? capH : targetH)) : targetH;
            pw = (float)lw;
            ph = (float)lh;
        } else {
            pw = (float)viewport.width;
            ph = (float)viewport.height;
        }
        if (lastProjGen == s.projGen && lastProjTL == tl && lastProjFlip == flip && lastProjW == pw && lastProjH == ph)
            return;
        lastProjGen = s.projGen;
        lastProjTL = tl;
        lastProjFlip = flip;
        lastProjW = pw;
        lastProjH = ph;
        ProjKey pk;
        memset(&pk, 0, sizeof(pk));
        pk.tl = tl;
        pk.flip = flip;
        pk.w = pw;
        pk.h = ph;
        if (!tl)
            pk.projection = s.projection;
        if (!Changed(cache.proj, pk))
            return;
        glMatrixMode(GL_PROJECTION);
        if (tl) {
            // Screen pixels with Direct3D's centres on integers, z 0..1 to
            // -1..1; the vertices carry 1/rhw as w.
            glLoadIdentity();
            glOrtho(-0.5, pk.w - 0.5, flip ? -0.5 : pk.h - 0.5, flip ? pk.h - 0.5 : -0.5, 0.0, -1.0);
            return;
        }
        // z from 0..w to -w..w, half a pixel right and down to Direct3D's
        // pixel centres, upside down into render targets, mirrored eye z.
        float p[16];
        memcpy(p, &s.projection, sizeof(p));
        const float ys = flip ? -1.0f : 1.0f, dx = pk.w > 0 ? 1.0f / pk.w : 0.0f, dy = pk.h > 0 ? 1.0f / pk.h : 0.0f;
        for (int r = 0; r < 4; r++) {
            float w = p[r * 4 + 3];
            p[r * 4] += w * dx;
            p[r * 4 + 1] = ys * (p[r * 4 + 1] - w * dy);
            p[r * 4 + 2] = 2.0f * p[r * 4 + 2] - w;
        }
        for (int c = 0; c < 4; c++)
            p[8 + c] = -p[8 + c];
        glLoadMatrixf(p);
    }

    int WantedFogUnit(const GfxDrawState &s) const
    {
        return emulatedFog.kind == FOG_OFF ? -1
               : s.stages[0].colorOp == GFX_TOP_DISABLE ? 0
               : s.stages[1].colorOp == GFX_TOP_DISABLE ? 1 : 2;
    }

    void ApplyStages(const GfxDrawState &s, bool tl, bool smoothPoint)
    {
        GfxTexture *textures[2];
        for (int i = 0; i < 2; i++) {
            textures[i] = Gfx_DrawnTexture(s.stages[i].texture);
            if (textures[i] != NULL && (textures[i]->gpu == NULL || textures[i]->dirty))
                Ensure(textures[i]);
        }
        const int wantedFog = WantedFogUnit(s);
        for (int i = 0; i < 2; i++) {
            if (i == wantedFog) {
                // Leave this unit configured for EmulateFog; keep cache.stage[i] invalid
                // so it is cleanly disabled or reconfigured once fog leaves this unit.
                cache.stage[i].env.kind = -1;
                lastStageEnvGen[i] = 0;
                lastStageTexGen[i] = 0;
                continue;
            }
            if (fogUnit == i) {
                memset(&cache.stage[i], 0xff, sizeof(cache.stage[i]));
                lastStageEnvGen[i] = 0;
                lastStageTexGen[i] = 0;
                fogUnit = -1;
            }
            const bool sp = i == 0 && smoothPoint;
            const bool envMatch = lastStageEnvGen[i] == s.stageEnvGen[i] && lastStageTL == tl &&
                                  cache.stage[i].env.kind >= 0;
            const bool texMatch = lastStageTexGen[i] == s.stageTexGen[i] && (i != 0 || lastStageSmooth == smoothPoint);
            if (envMatch && texMatch)
                continue;
            const GfxStageState &st = s.stages[i];
            GfxTexture *t = textures[i];
            if (envMatch) {
                if (cache.stage[i].env.kind == 0) {
                    lastStageTexGen[i] = s.stageTexGen[i];
                    continue;
                }
                const int newKind = t != NULL && (t->flags & GFX_TEXTURE_CUBE) ? 2 : 1;
                if (newKind == cache.stage[i].env.kind) {
                    GLenum kind = newKind == 2 ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
                    GLuint tex = t != NULL ? ((TglTexture *)t->gpu)->id : white;
                    bool unitActive = false;
                    if (cache.stage[i].texture != tex) {
                        glActiveTexture(GL_TEXTURE0 + i);
                        unitActive = true;
                        glBindTexture(kind, tex);
                        cache.stage[i].texture = tex;
                    }
                    if (t != NULL)
                        SetSampler(i, t, st, kind, unitActive, sp);
                    lastStageTexGen[i] = s.stageTexGen[i];
                    continue;
                }
            }
            StageEnvKey env;
            memset(&env, 0, sizeof(env));
            GLuint tex = 0;
            if (s.stages[0].colorOp != GFX_TOP_DISABLE && st.colorOp != GFX_TOP_DISABLE) {
                env.kind = t != NULL && (t->flags & GFX_TEXTURE_CUBE) ? 2 : 1;
                tex = t != NULL ? ((TglTexture *)t->gpu)->id : white;
                env.colorOp = st.colorOp;
                env.colorArg1 = st.colorArg1;
                env.colorArg2 = st.colorArg2;
                env.alphaOp = st.alphaOp;
                env.alphaArg1 = st.alphaArg1;
                env.alphaArg2 = st.alphaArg2;
                env.factor = s.textureFactor;
                env.reflect = !tl && (st.texCoordIndex & 0xffff0000) == GFX_TCI_CAMERASPACEREFLECTIONVECTOR;
                env.transform = !tl && st.textureTransform != GFX_TTFF_DISABLE;
                if (env.transform)
                    env.matrix = s.texture[i];
            }
            GLenum kind = env.kind == 2 ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
            bool unitActive = false;
            if (Changed(cache.stage[i].env, env)) {
                glActiveTexture(GL_TEXTURE0 + i);
                unitActive = true;
                if (env.kind == 0) {
                    glDisable(GL_TEXTURE_2D);
                    glDisable(GL_TEXTURE_CUBE_MAP);
                    cache.stage[i].texture = 0;
                    lastStageEnvGen[i] = s.stageEnvGen[i];
                    lastStageTexGen[i] = s.stageTexGen[i];
                    continue;
                }
                glDisable(env.kind == 2 ? GL_TEXTURE_2D : GL_TEXTURE_CUBE_MAP);
                glEnable(kind);
                glBindTexture(kind, tex);
                cache.stage[i].texture = tex;
                Combine(false, env.colorOp, env.colorArg1, env.colorArg2);
                Combine(true, env.alphaOp, env.alphaArg1, env.alphaArg2);
                float factor[4];
                Color(env.factor, factor);
                glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, factor);
                Toggle(GL_TEXTURE_GEN_S, env.reflect);
                Toggle(GL_TEXTURE_GEN_T, env.reflect);
                Toggle(GL_TEXTURE_GEN_R, env.reflect);
                glMatrixMode(GL_TEXTURE);
                if (!env.reflect && !env.transform) {
                    glLoadIdentity();
                } else {
                    // Direct3D transforms (u, v, 1, 1) or the reflection
                    // vector (mirrored here) and divides by nothing.
                    float *p = &env.matrix._11;
                    if (!env.transform)
                        p[0] = p[5] = p[10] = p[15] = 1.0f;
                    for (int c = 0; c < 4; c++) {
                        if (env.reflect)
                            p[8 + c] = -p[8 + c];
                        else
                            p[12 + c] += p[8 + c];
                    }
                    p[3] = p[7] = p[11] = 0.0f;
                    p[15] = 1.0f;
                    glLoadMatrixf(p);
                }
            } else if (env.kind != 0 && cache.stage[i].texture != tex) {
                glActiveTexture(GL_TEXTURE0 + i);
                unitActive = true;
                glBindTexture(kind, tex);
                cache.stage[i].texture = tex;
            }
            if (env.kind != 0 && t != NULL)
                SetSampler(i, t, st, kind, unitActive, sp);
            lastStageEnvGen[i] = s.stageEnvGen[i];
            lastStageTexGen[i] = s.stageTexGen[i];
        }
        lastStageTL = tl;
        lastStageSmooth = smoothPoint;
    }

    void SetArray(int index, GLenum array, bool on)
    {
        if (arrays[index] == (int)on)
            return;
        arrays[index] = on;
        if (on)
            glEnableClientState(array);
        else
            glDisableClientState(array);
    }

    void SetTexCoord1Array(bool on)
    {
        if (arrays[3] == (int)on)
            return;
        arrays[3] = on;
        ClientTexUnit(1);
        if (on)
            glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        else
            glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    }

    void EnsureLightAnalysis(const GfxDrawState &s, const GfxLightState &ls)
    {
        if (laGen == s.lightGen)
            return;
        laGen = s.lightGen;
        laPointCount = 0;
        int pointCount = 0;
        bool dirDiffuse = false, hasSpot = false;
        float amb[4];
        Color(s.ambient, amb);
        for (int i = 0; i < 8; i++) {
            if (!ls.lightEnabled[i])
                continue;
            const GfxLight &l = ls.lights[i];
            if (l.type == GFX_LIGHT_DIRECTIONAL) {
                if (l.diffuse.r > 0.0f || l.diffuse.g > 0.0f || l.diffuse.b > 0.0f)
                    dirDiffuse = true;
                for (int c = 0; c < 3; c++)
                    amb[c] += (&l.ambient.r)[c];
            } else {
                laPointIdx[laPointCount++] = i;
                if (l.type == GFX_LIGHT_SPOT)
                    hasSpot = true;
                else if (l.type == GFX_LIGHT_POINT)
                    pointCount++;
            }
        }
        laHasPointLight = laPointCount > 0;
        laLitLightsOk = !hasSpot && !dirDiffuse && pointCount == 1;
        laHasFlat = !dirDiffuse && s.ambientSource == GFX_MCS_MATERIAL && s.diffuseSource == GFX_MCS_MATERIAL;
        if (laHasFlat) {
            for (int c = 0; c < 3; c++)
                laFlat[c] = std::max(0.0f, (&ls.material.ambient.r)[c] * amb[c] * 255.0f);
            laFlat[3] = std::clamp(ls.material.diffuse.a, 0.0f, 1.0f) * 255.0f;
        }
    }

    // ---- frame execution ----

    // Direct3D 7's vertex lighting in world space for draws whose emissive
    // colour is the vertex colour (the stage and its trees) within reach of a
    // point light (the car's, ambient and diffuse 20): Direct3D's range, which
    // OpenGL lacks, keeps them from burning the stage white. For comparison,
    // OPENCMR2_TINYGL_CPU_LIGHTING lights all such draws here,
    // OPENCMR2_TINYGL_GL_LIGHTING none. Specular is omitted because these draws
    // are lit without it. OPENCMR2_TINYGL_NO_GLSL lights here what LitProgram would.
    static void LightVertices(const GfxDrawState &s, const GfxLightState &ls, const GfxVertex *v, uint32_t count,
                              Vertex *out)
    {
        struct Light { const GfxLight *l; float dir[3], range2, cosInner, cosOuter; };
        Light lights[8];
        int n = 0;
        float base[4];
        Color(s.ambient, base);
        for (int i = 0; i < 8; i++) {
            if (!ls.lightEnabled[i])
                continue;
            const GfxLight &l = ls.lights[i];
            Light &o = lights[n++];
            o.l = &l;
            float len = sqrtf(l.direction.x * l.direction.x + l.direction.y * l.direction.y + l.direction.z * l.direction.z);
            for (int c = 0; c < 3; c++)
                o.dir[c] = len > 0.0f ? -(&l.direction.x)[c] / len : 0.0f;
            o.range2 = l.range * l.range;
            o.cosInner = cosf(l.theta * 0.5f);
            o.cosOuter = cosf(l.phi * 0.5f);
            if (l.type == GFX_LIGHT_DIRECTIONAL) {
                for (int c = 0; c < 3; c++)
                    base[c] += (&l.ambient.r)[c];
                if (l.diffuse.r <= 0.0f && l.diffuse.g <= 0.0f && l.diffuse.b <= 0.0f)
                    n--;
            }
        }
        const GfxMatrix &m = s.world;
        for (uint32_t i = 0; i < count; i++, v++) {
            const float p[3] = { v->x * m._11 + v->y * m._21 + v->z * m._31 + m._41,
                                 v->x * m._12 + v->y * m._22 + v->z * m._32 + m._42,
                                 v->x * m._13 + v->y * m._23 + v->z * m._33 + m._43 };
            float nrm[3];
            bool normal = false;
            auto Normal = [&]() {
                if (normal)
                    return;
                normal = true;
                nrm[0] = v->nx * m._11 + v->ny * m._21 + v->nz * m._31;
                nrm[1] = v->nx * m._12 + v->ny * m._22 + v->nz * m._32;
                nrm[2] = v->nx * m._13 + v->ny * m._23 + v->nz * m._33;
                if (s.normalizeNormals) {
                    float l = sqrtf(nrm[0] * nrm[0] + nrm[1] * nrm[1] + nrm[2] * nrm[2]);
                    if (l > 0.0f) {
                        float invL = 1.0f / l;
                        nrm[0] *= invL;
                        nrm[1] *= invL;
                        nrm[2] *= invL;
                    }
                }
            };
            float amb[3] = { base[0], base[1], base[2] }, dif[3] = { 0.0f, 0.0f, 0.0f };
            for (int k = 0; k < n; k++) {
                const GfxLight &l = *lights[k].l;
                float d[3], att = 1.0f, ndotl;
                if (l.type == GFX_LIGHT_DIRECTIONAL) {
                    Normal();
                    ndotl = nrm[0] * lights[k].dir[0] + nrm[1] * lights[k].dir[1] + nrm[2] * lights[k].dir[2];
                } else {
                    d[0] = l.position.x - p[0], d[1] = l.position.y - p[1], d[2] = l.position.z - p[2];
                    float dist2 = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
                    if (dist2 > lights[k].range2)
                        continue;
                    float dist = sqrtf(dist2), a = l.attenuation0 + l.attenuation1 * dist + l.attenuation2 * dist2;
                    att = a > 0.0f ? 1.0f / a : 1.0f;
                    if (dist > 0.0f) {
                        float invDist = 1.0f / dist;
                        d[0] *= invDist;
                        d[1] *= invDist;
                        d[2] *= invDist;
                    }
                    if (l.type == GFX_LIGHT_SPOT) {
                        float rho = -(d[0] * lights[k].dir[0] + d[1] * lights[k].dir[1] + d[2] * lights[k].dir[2]);
                        if (rho <= lights[k].cosOuter)
                            continue;
                        if (rho < lights[k].cosInner)
                            att *= powf((rho - lights[k].cosOuter) / (lights[k].cosInner - lights[k].cosOuter), l.falloff);
                    }
                    for (int c = 0; c < 3; c++)
                        amb[c] += att * (&l.ambient.r)[c];
                    Normal();
                    ndotl = nrm[0] * d[0] + nrm[1] * d[1] + nrm[2] * d[2];
                }
                if (ndotl > 0.0f)
                    for (int c = 0; c < 3; c++)
                        dif[c] += att * ndotl * (&l.diffuse.r)[c];
            }
            float vertex[4], spec[4];
            Color(v->diffuse, vertex);
            Color(v->specular, spec);
            auto source = [&](int src, const GfxColorValue &material) {
                return src == GFX_MCS_COLOR1 ? vertex : src == GFX_MCS_COLOR2 ? spec : &material.r;
            };
            const float *ambient = source(s.ambientSource, ls.material.ambient),
                        *diffuse = source(s.diffuseSource, ls.material.diffuse),
                        *emissive = source(s.emissiveSource, ls.material.emissive);
            for (int c = 0; c < 3; c++)
                out[i].color[c] =
                    (uint8_t)(std::clamp(emissive[c] + ambient[c] * amb[c] + diffuse[c] * dif[c], 0.0f, 1.0f) * 255.0f + 0.5f);
            out[i].color[3] = (uint8_t)(std::clamp(diffuse[3], 0.0f, 1.0f) * 255.0f + 0.5f);
        }
    }

    // Stage draws with texture times vertex colour and no fog: FlatShape for
    // constant-ambient draws, LitShape when also near one point light.
    bool FlatShape(const GfxDrawState &s) const
    {
        const GfxStageState &a = s.stages[0];
        auto texDiffuse = [](int op, int x, int y) {
            return op == GFX_TOP_MODULATE &&
                   ((x == GFX_TA_TEXTURE && y == GFX_TA_DIFFUSE) || (x == GFX_TA_DIFFUSE && y == GFX_TA_TEXTURE));
        };
        return litProgram != 0 && fogKind == FOG_OFF && emulatedFog.kind == FOG_OFF && !s.specular &&
               s.ambientSource == GFX_MCS_MATERIAL && s.diffuseSource == GFX_MCS_MATERIAL &&
               texDiffuse(a.colorOp, a.colorArg1, a.colorArg2) && texDiffuse(a.alphaOp, a.alphaArg1, a.alphaArg2) &&
               s.stages[1].colorOp == GFX_TOP_DISABLE && cache.stage[0].env.kind == 1 && !cache.stage[0].env.reflect &&
               !cache.stage[0].env.transform;
    }

    bool LitShape(const GfxDrawState &s) const
    {
        return !s.normalizeNormals && laLitLightsOk && FlatShape(s);
    }

    void DistanceFadeParams(const GfxDrawState &s, bool active, float &a, float &b) const
    {
        if (active && target == NULL && s.fadeEnd > s.fadeStart) {
            b = 1.0f / (s.fadeEnd - s.fadeStart);
            a = s.fadeEnd * b;
        } else {
            a = 1.0f;
            b = 0.0f;
        }
    }

    static bool CanReachDistanceFade(const GfxDrawState &s, const float c[3], float halfDiag, float scale)
    {
        float w[3];
        if (s.worldIdentity) {
            w[0] = c[0];
            w[1] = c[1];
            w[2] = c[2];
        } else {
            const GfxMatrix &m = s.world;
            w[0] = c[0] * m._11 + c[1] * m._21 + c[2] * m._31 + m._41;
            w[1] = c[0] * m._12 + c[1] * m._22 + c[2] * m._32 + m._42;
            w[2] = c[0] * m._13 + c[1] * m._23 + c[2] * m._33 + m._43;
        }
        const GfxMatrix &v = s.view;
        const float ex = w[0] * v._11 + w[1] * v._21 + w[2] * v._31 + v._41;
        const float ey = w[0] * v._12 + w[1] * v._22 + w[2] * v._32 + v._42;
        const float ez = w[0] * v._13 + w[1] * v._23 + w[2] * v._33 + v._43;
        return sqrtf(ex * ex + ey * ey + ez * ez) + halfDiag * scale > s.fadeStart;
    }

    void LitUniforms(const GfxDrawState &s, const GfxLightState &ls, bool fadeActive)
    {
        litMode = 1;
        float u[5][4] = {}, base[4];
        Color(s.ambient, base);
        const GfxColorValue &ma = ls.material.ambient, &md = ls.material.diffuse;
        for (int i = 0; i < 8; i++) {
            const GfxLight &l = ls.lights[i];
            if (!ls.lightEnabled[i])
                continue;
            if (l.type == GFX_LIGHT_DIRECTIONAL) {
                for (int c = 0; c < 3; c++)
                    base[c] += (&l.ambient.r)[c];
                continue;
            }
            u[0][0] = l.position.x, u[0][1] = l.position.y, u[0][2] = l.position.z, u[0][3] = l.range * l.range;
            u[1][0] = l.attenuation0, u[1][1] = l.attenuation1, u[1][2] = l.attenuation2;
            for (int c = 0; c < 3; c++) {
                u[3][c] = (&ma.r)[c] * (&l.ambient.r)[c];
                u[4][c] = (&md.r)[c] * (&l.diffuse.r)[c];
            }
        }
        for (int c = 0; c < 3; c++)
            u[2][c] = (&ma.r)[c] * base[c];
        DistanceFadeParams(s, fadeActive, u[2][3], u[3][3]);
        u[4][3] = std::clamp(md.a, 0.0f, 1.0f);
        if (Changed(litWorld, s.world))
            glUniformMatrix4fv(uWorld, 1, GL_FALSE, &s.world._11);
        for (int i = 0; i < 5; i++)
            if (Changed(litLight[i], u[i]))
                glUniform4fv(uLight[i], 1, u[i]);
    }

    // Runs LitProgram with point attenuation forced off (step(dd, -1) == 0,
    // safe l1.x == 1) so FlatEmissive static VBOs stay on the GPU without
    // switching programs between near and far stage sectors.
    void LitUniformsFlat(const GfxDrawState &s, bool fadeActive)
    {
        float fa, fb;
        DistanceFadeParams(s, fadeActive, fa, fb);
        if (litMode == 2 && litFlatGen == s.lightGen && litFadeA == fa && litFadeB == fb)
            return;
        litMode = 2;
        litFlatGen = s.lightGen;
        litFadeA = fa;
        litFadeB = fb;
        static const float kInv255 = 1.0f / 255.0f;
        float u[5][4] = {
            { 0.0f, 0.0f, 0.0f, -1.0f },
            { 1.0f, 0.0f, 0.0f, 0.0f },
            { laFlat[0] * kInv255, laFlat[1] * kInv255, laFlat[2] * kInv255, fa },
            { 0.0f, 0.0f, 0.0f, fb },
            { 0.0f, 0.0f, 0.0f, std::clamp(laFlat[3] * kInv255, 0.0f, 1.0f) }
        };
        for (int i = 0; i < 5; i++)
            if (Changed(litLight[i], u[i]))
                glUniform4fv(uLight[i], 1, u[i]);
    }

    float WorldScale(const GfxDrawState &s)
    {
        if (s.worldIdentity)
            return 1.0f;
        if (cachedWorldScaleGen == s.worldGen)
            return cachedWorldScale;
        const GfxMatrix &m = s.world;
        float scale2 = 0.0f;
        for (int r = 0; r < 3; r++) {
            const float *row = &m._11 + r * 4;
            scale2 = std::max(scale2, row[0] * row[0] + row[1] * row[1] + row[2] * row[2]);
        }
        cachedWorldScale = sqrtf(scale2);
        cachedWorldScaleGen = s.worldGen;
        return cachedWorldScale;
    }

    // Whether a point or spot light reaches the model-space sphere (c, halfDiag).
    bool NearPointLightSphere(const GfxDrawState &s, const GfxLightState &ls, const float c[3], float halfDiag,
                              float scale) const
    {
        float w[3];
        if (s.worldIdentity) {
            w[0] = c[0];
            w[1] = c[1];
            w[2] = c[2];
        } else {
            const GfxMatrix &m = s.world;
            w[0] = c[0] * m._11 + c[1] * m._21 + c[2] * m._31 + m._41;
            w[1] = c[0] * m._12 + c[1] * m._22 + c[2] * m._32 + m._42;
            w[2] = c[0] * m._13 + c[1] * m._23 + c[2] * m._33 + m._43;
        }
        const float radius = halfDiag * scale;
        for (int k = 0; k < laPointCount; k++) {
            const GfxLight &l = ls.lights[laPointIdx[k]];
            const float px = l.position.x - w[0], py = l.position.y - w[1], pz = l.position.z - w[2], reach = l.range + radius;
            if (px * px + py * py + pz * pz <= reach * reach)
                return true;
        }
        return false;
    }

    void FogUnit2(bool on)
    {
        if (fogUnit2 == on)
            return;
        fogUnit2 = on;
        if (!on && fogUnit == 2)
            fogUnit = -1;
        glActiveTexture(GL_TEXTURE2);
        ClientTexUnit(2);
        Toggle(GL_TEXTURE_2D, on);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE);
        if (on)
            glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        else
            glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    }

    void EmulateFog(const GfxDrawState &s, GLsizei stride, const Vertex *v)
    {
        const int unit = WantedFogUnit(s);
        FogUnit2(unit == 2);
        if (unit < 0)
            return;
        if (fogUnit != unit) {
            glActiveTexture(GL_TEXTURE0 + unit);
            glDisable(GL_TEXTURE_CUBE_MAP);
            glEnable(GL_TEXTURE_2D);
            glBindTexture(GL_TEXTURE_2D, fogRamp);
            glDisable(GL_TEXTURE_GEN_S);
            glDisable(GL_TEXTURE_GEN_T);
            glDisable(GL_TEXTURE_GEN_R);
            glMatrixMode(GL_TEXTURE);
            glLoadIdentity();
            glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_INTERPOLATE);
            glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_RGB, GL_CONSTANT);
            glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND0_RGB, GL_SRC_COLOR);
            glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE1_RGB, GL_PREVIOUS);
            glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND1_RGB, GL_SRC_COLOR);
            glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE2_RGB, GL_TEXTURE);
            glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND2_RGB, GL_SRC_COLOR);
            glTexEnvf(GL_TEXTURE_ENV, GL_RGB_SCALE, 1.0f);
            Combine(true, GFX_TOP_SELECTARG1, GFX_TA_CURRENT, GFX_TA_CURRENT);
            float color[4];
            Color(emulatedFog.color, color);
            glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, color);
            fogUnit = unit;
            fogColor = emulatedFog.color;
            if (unit < 2) {
                memset(&cache.stage[unit], 0xff, sizeof(cache.stage[unit]));
                lastStageEnvGen[unit] = 0;
                lastStageTexGen[unit] = 0;
            }
        } else if (fogColor != emulatedFog.color) {
            glActiveTexture(GL_TEXTURE0 + unit);
            float color[4];
            Color(emulatedFog.color, color);
            glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, color);
            fogColor = emulatedFog.color;
        }
        ClientTexUnit(unit);
        glTexCoordPointer(2, GL_FLOAT, stride, v->fogUV);
    }

    // Filter scaled point-sampled 2D sprites linearly (matching the shader
    // executors' SampleScaledPoint) while keeping 1:1 sprites point-sampled.
    bool ScaledPointDraw(const GfxFrame &frame, const GfxCommand &c, const GfxDrawState &s) const
    {
        if (!c.transformed || s.stages[0].colorOp == GFX_TOP_DISABLE ||
            s.stages[0].magFilter != GFX_FILTER_POINT || s.stages[0].mipFilter != GFX_MIPFILTER_NONE)
            return false;
        GfxTexture *t = Gfx_DrawnTexture(s.stages[0].texture);
        if (t == NULL || (t->flags & GFX_TEXTURE_CUBE) != 0 || t->width <= 0 || t->height <= 0)
            return false;
        int lw = target == NULL ? (s.screenW > 0 ? s.screenW : (directPresent && capW > 0 ? capW : targetW)) : targetW;
        int lh = target == NULL ? (s.screenH > 0 ? s.screenH : (directPresent && capH > 0 ? capH : targetH)) : targetH;
        if (lw <= 0 || lh <= 0 || targetW <= 0 || targetH <= 0)
            return false;
        if (c.primitive == GFX_TRIANGLESTRIP || c.primitive == GFX_TRIANGLELIST || c.primitive == GFX_TRIANGLEFAN) {
            uint32_t i0 = 0, i1 = 1, i2 = 2;
            if (c.firstIndex != ~0u) {
                if (c.indexCount < 3 || c.firstIndex > frame.indices.size() || frame.indices.size() - c.firstIndex < 3)
                    return false;
                i0 = frame.indices[c.firstIndex];
                i1 = frame.indices[c.firstIndex + 1];
                i2 = frame.indices[c.firstIndex + 2];
                if (i0 >= c.vertexCount || i1 >= c.vertexCount || i2 >= c.vertexCount)
                    return false;
            } else if (c.vertexCount < 3) {
                return false;
            }
            const uint8_t *base =
                (c.buffer != NULL ? (const uint8_t *)c.buffer->vertices.data() : frame.vertices.data()) + c.firstVertexByte;
            const GfxTLVertex *v = (const GfxTLVertex *)base;
            const GfxTLVertex &a = v[i0], &b = v[i1], &d = v[i2];
            const float sx = (float)targetW / lw, sy = (float)targetH / lh;
            const float x1 = (b.sx - a.sx) * sx, y1 = (b.sy - a.sy) * sy;
            const float x2 = (d.sx - a.sx) * sx, y2 = (d.sy - a.sy) * sy;
            const float det = x1 * y2 - x2 * y1;
            if (fabsf(det) < 1e-6f)
                return false;
            const float invDet = 1.0f / det;
            const float du1 = (b.tu - a.tu) * t->width, du2 = (d.tu - a.tu) * t->width;
            const float dv1 = (b.tv - a.tv) * t->height, dv2 = (d.tv - a.tv) * t->height;
            const float dudx = (y2 * du1 - y1 * du2) * invDet;
            const float dudy = (-x2 * du1 + x1 * du2) * invDet;
            const float dvdx = (y2 * dv1 - y1 * dv2) * invDet;
            const float dvdy = (-x2 * dv1 + x1 * dv2) * invDet;
            return fabsf(fabsf(dudx) + fabsf(dudy) - 1.0f) > 0.01f ||
                   fabsf(fabsf(dvdx) + fabsf(dvdy) - 1.0f) > 0.01f;
        }
        return lw != targetW || lh != targetH;
    }

    void Draw(const GfxFrame &frame, const GfxCommand &c)
    {
        const GfxDrawState &s = frame.states[c.state];
        const GfxLightState &ls = frame.lightStates[s.lightState];
        const bool tl = c.transformed;
        const bool smoothPoint = tl && ScaledPointDraw(frame, c, s);
        const bool changed = &s != lastState || tl != lastTL || smoothPoint != lastSmoothPoint;
        if (changed) {
            if (lastViewportGen != s.viewportGen || tl != lastTL) {
                int effW = s.screenW > 0 ? s.screenW : (directPresent ? capW : 0);
                int effH = s.screenH > 0 ? s.screenH : (directPresent ? capH : 0);
                GfxViewport v = ToTarget(s.viewport, effW, effH, target == NULL, targetW, targetH);
                GLint ox = target == NULL ? backX : 0;
                GLint oy = target == NULL ? backY : 0;
                if (tl)
                    SetViewport(ox, oy, targetW, targetH, 0.0f, 1.0f, v, ox, oy);
                else
                    SetViewport(ox + v.x, oy + Y(v), v.width, v.height, v.minZ, v.maxZ, v, ox, oy);
                drawViewport = v;
                lastViewportGen = s.viewportGen;
            }
            if (lastRasterGen != s.rasterGen) {
                ApplyRaster(s);
                lastRasterGen = s.rasterGen;
            }
            if (lastFogGen != s.fogGen || tl != lastTL) {
                ApplyFog(s, tl);
                lastFogGen = s.fogGen;
            }
            ApplyStages(s, tl, smoothPoint);
            lastState = &s;
            lastTL = tl;
            lastSmoothPoint = smoothPoint;
        }

        // Draws lit with the vertex colour as emission (the stage) get the car's
        // point lights only within their range, which TinyGL lacks: near them
        // they are lit in GLSL (or on the CPU), elsewhere by FlatShape GLSL /
        // unlit VBO when possible, else on the CPU or by TinyGL.
        static const char *mode = getenv("OPENCMR2_TINYGL_GL_LIGHTING") ? "gl" : getenv("OPENCMR2_TINYGL_CPU_LIGHTING") ? "cpu" : "";
        const bool emissive = !tl && s.lighting && s.colorVertex && s.emissiveSource == GFX_MCS_COLOR1 && *mode != 'g';
        if (emissive)
            EnsureLightAnalysis(s, ls);
        const bool hasPointLight = emissive && *mode != 'c' && laHasPointLight;
        const bool needSpec = s.specular && hasSecondaryColor;
        const bool fogCoord = fogKind == FOG_SPECULAR || fogKind == FOG_W;
        const bool needEmulatedFog = emulatedFog.kind != FOG_OFF;
        const bool needStage1 = s.stages[0].colorOp != GFX_TOP_DISABLE && s.stages[1].colorOp != GFX_TOP_DISABLE;
        const bool set0 = (s.stages[0].texCoordIndex & 0xffff) == 1, set1 = (s.stages[1].texCoordIndex & 0xffff) == 1;

        // Static VBO fast path: skip per-frame vertex conversion, AABB scan, and
        // CPU FlatEmissive loops when the draw can stream directly from its VBO.
        // Avoid glDrawArrays >= 1000 on VBOs (TinyGL caps non-indexed VBO draws),
        // and bind VBO pointers at offset 0 (rebasing indices for sliced draws).
        const bool wantFade = target == NULL && !tl && s.fadeEnd > s.fadeStart;
        const uint32_t firstVertex = c.buffer != NULL ? c.firstVertexByte / (uint32_t)sizeof(StaticVertex) : 0;
        if (hasVBO && !tl && c.buffer != NULL && !needEmulatedFog && !fogCoord && !needSpec &&
            (c.firstIndex != ~0u ? (firstVertex + c.vertexCount <= 65536u) : (c.vertexCount < 1000))) {
            TglVertexBuffer *g = (TglVertexBuffer *)c.buffer->gpu;
            if (g == nullptr || g->version != c.buffer->version)
                g = EnsureVertexBuffer(c.buffer);
            bool boundsLoaded = false;
            float center[3] = {}, halfDiag = 0.0f;
            float wScale = 1.0f;
            auto loadBounds = [&]() {
                if (!boundsLoaded) {
                    GetBufferBounds(c.buffer, g, c.firstVertexByte, c.vertexCount, center, halfDiag);
                    wScale = WorldScale(s);
                    boundsLoaded = true;
                }
            };
            bool full = false;
            if (emissive) {
                if (*mode == 'c') {
                    full = true;
                } else if (hasPointLight) {
                    loadBounds();
                    full = NearPointLightSphere(s, ls, center, halfDiag, wScale);
                }
            }
            bool inFade = false;
            if (wantFade) {
                loadBounds();
                inFade = CanReachDistanceFade(s, center, halfDiag, wScale);
            }
            const bool hasFlat = !full && emissive && laHasFlat;
            const bool glslFull = full && *mode != 'c' && LitShape(s);
            const bool flatNoop = !inFade && hasFlat && laFlat[0] == 0.0f && laFlat[1] == 0.0f && laFlat[2] == 0.0f &&
                                  laFlat[3] >= 255.0f && g->opaqueAlpha;
            const bool glslFlat = hasFlat && !flatNoop && *mode != 'c' && FlatShape(s);
            if ((!full || glslFull) && (!hasFlat || flatNoop || glslFlat) && (!inFade || glslFull || glslFlat)) {
                const bool cpu = full || hasFlat;
                if (changed || cpu != cpuLighting || (emissive && !cpu) != pointsOff) {
                    cpuLighting = cpu;
                    pointsOff = emissive && !cpu;
                    ApplyLighting(s, ls, false);
                    ApplyMatrices(s, false, drawViewport);
                }
                const bool glsl = glslFull || glslFlat;
                UseProgram(glsl);
                if (glslFull)
                    LitUniforms(s, ls, inFade);
                else if (glslFlat)
                    LitUniformsFlat(s, inFade);
                SetFadeBlend(s, inFade && !s.alphaBlend);
                if (fogUnit2)
                    FogUnit2(false);
                SetArray(0, GL_SECONDARY_COLOR_ARRAY, false);
                SetArray(1, GL_FOG_COORDINATE_ARRAY, false);
                const bool needReflect = (cache.stage[0].env.kind > 0 && cache.stage[0].env.reflect) ||
                                         (cache.stage[1].env.kind > 0 && cache.stage[1].env.reflect);
                const bool needNormal = glsl || (!cpu && s.lighting) || needReflect;
                SetArray(2, GL_NORMAL_ARRAY, needNormal);
                SetTexCoord1Array(needStage1);
                const bool sameVbo = boundVboPtrsValid && boundVbo == g->vbo;
                if (!sameVbo || boundSet0 != set0 || (needNormal && !boundVboHasNormal) ||
                    (needStage1 && (!boundVboHasUv1 || boundSet1 != set1))) {
                    const GLsizei stride = sizeof(StaticVertex);
                    if (boundVbo != g->vbo) {
                        glBindBuffer(GL_ARRAY_BUFFER, g->vbo);
                        boundVbo = g->vbo;
                    }
                    if (!sameVbo) {
                        glVertexPointer(3, GL_FLOAT, stride, (const void *)offsetof(StaticVertex, pos));
                        glColorPointer(4, GL_UNSIGNED_BYTE, stride, (const void *)offsetof(StaticVertex, color));
                        boundVboHasNormal = false;
                        boundVboHasUv1 = false;
                        boundVboPtrsValid = true;
                    }
                    if (!sameVbo || boundSet0 != set0) {
                        ClientTexUnit(0);
                        glTexCoordPointer(2, GL_FLOAT, stride, (const void *)(offsetof(StaticVertex, uv) + (set0 ? 8 : 0)));
                        boundSet0 = set0;
                    }
                    if (needNormal && !boundVboHasNormal) {
                        glNormalPointer(GL_FLOAT, stride, (const void *)offsetof(StaticVertex, normal));
                        boundVboHasNormal = true;
                    }
                    if (needStage1 && (!boundVboHasUv1 || boundSet1 != set1)) {
                        ClientTexUnit(1);
                        glTexCoordPointer(2, GL_FLOAT, stride, (const void *)(offsetof(StaticVertex, uv) + (set1 ? 8 : 0)));
                        boundSet1 = set1;
                        boundVboHasUv1 = true;
                    }
                }
                if (c.firstIndex != ~0u) {
                    const uint16_t *idx = &frame.indices[c.firstIndex];
                    if (firstVertex != 0) {
                        rebasedIndices.resize(c.indexCount);
                        uint16_t *out = rebasedIndices.data();
                        const uint16_t bias = (uint16_t)firstVertex;
                        for (uint32_t i = 0; i < c.indexCount; i++)
                            out[i] = (uint16_t)(idx[i] + bias);
                        idx = out;
                    }
                    glDrawElements(PrimitiveMode(c.primitive), (GLsizei)c.indexCount, GL_UNSIGNED_SHORT, idx);
                } else {
                    glDrawArrays(PrimitiveMode(c.primitive), (GLint)firstVertex, (GLsizei)c.vertexCount);
                }
                return;
            }
        }

        UnbindVbo();
        const bool needBounds = hasPointLight;
        const bool depthFog = !tl && emulatedFog.kind == FOG_DEPTH;
        const float invFogRange = (emulatedFog.kind == FOG_DEPTH || emulatedFog.kind == FOG_W)
                                      ? 1.0f / (emulatedFog.end - emulatedFog.start)
                                      : 0.0f;

        // This draw's vertices only, converted: TinyGL copies arrays into a
        // small pool of its own.
        const uint8_t *base =
            (c.buffer != NULL ? (const uint8_t *)c.buffer->vertices.data() : frame.vertices.data()) + c.firstVertexByte;
        scratch.resize(c.vertexCount);
        float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
        float wvz[4];
        if (depthFog) {
            const float *pa = &s.world._11, *pb = &s.view._11;
            for (int r = 0; r < 4; r++)
                wvz[r] = pa[r * 4] * pb[2] + pa[r * 4 + 1] * pb[6] + pa[r * 4 + 2] * pb[10] + pa[r * 4 + 3] * pb[14];
        }
        Vertex *dst = scratch.data();
        if (tl) {
            const GfxTLVertex *src = (const GfxTLVertex *)base;
            for (uint32_t i = 0; i < c.vertexCount; i++) {
                const GfxTLVertex &v = src[i];
                Vertex &o = dst[i];
                float w = v.rhw != 0.0f ? 1.0f / v.rhw : 1.0f;
                o.pos[0] = v.sx * w;
                o.pos[1] = v.sy * w;
                o.pos[2] = v.sz * w;
                o.pos[3] = w;
                o.normal[0] = o.normal[1] = o.normal[2] = 0.0f;
                Bytes(v.color, o.color);
                if (needSpec)
                    Bytes(v.specular, o.specular);
                if (fogCoord)
                    o.fog = fogKind == FOG_W ? w : 1.0f - (v.specular >> 24) * (1.0f / 255.0f);
                if (needEmulatedFog) {
                    o.fogUV[0] = emulatedFog.kind == FOG_W
                                     ? std::clamp((w - emulatedFog.start) * invFogRange, 0.0f, 1.0f)
                                     : 1.0f - (v.specular >> 24) * (1.0f / 255.0f);
                    o.fogUV[1] = 0.0f;
                }
                o.uv[0][0] = v.tu;
                o.uv[0][1] = v.tv;
                if (needStage1) {
                    o.uv[1][0] = v.tu;
                    o.uv[1][1] = v.tv;
                }
            }
        } else {
            const GfxVertex *src = (const GfxVertex *)base;
            const bool needSpecFog = needSpec || fogCoord || (needEmulatedFog && !depthFog);
            for (uint32_t i = 0; i < c.vertexCount; i++) {
                const GfxVertex &v = src[i];
                Vertex &o = dst[i];
                o.pos[0] = v.x;
                o.pos[1] = v.y;
                o.pos[2] = v.z;
                o.pos[3] = 1.0f;
                if (needBounds) {
                    if (v.x < lo[0]) lo[0] = v.x;
                    if (v.x > hi[0]) hi[0] = v.x;
                    if (v.y < lo[1]) lo[1] = v.y;
                    if (v.y > hi[1]) hi[1] = v.y;
                    if (v.z < lo[2]) lo[2] = v.z;
                    if (v.z > hi[2]) hi[2] = v.z;
                }
                o.normal[0] = v.nx;
                o.normal[1] = v.ny;
                o.normal[2] = v.nz;
                Bytes(v.diffuse, o.color);
                if (needSpecFog) {
                    if (needSpec)
                        Bytes(v.specular, o.specular);
                    float specFog = 1.0f - (v.specular >> 24) * (1.0f / 255.0f);
                    if (fogCoord)
                        o.fog = specFog;
                    if (needEmulatedFog && !depthFog) {
                        o.fogUV[0] = specFog;
                        o.fogUV[1] = 0.0f;
                    }
                }
                if (depthFog) {
                    o.fogUV[0] = std::clamp(
                        (v.x * wvz[0] + v.y * wvz[1] + v.z * wvz[2] + wvz[3] - emulatedFog.start) * invFogRange,
                        0.0f, 1.0f);
                    o.fogUV[1] = 0.0f;
                }
                o.uv[0][0] = set0 ? v.u1 : v.u0;
                o.uv[0][1] = set0 ? v.v1 : v.v0;
                if (needStage1) {
                    o.uv[1][0] = set1 ? v.u1 : v.u0;
                    o.uv[1][1] = set1 ? v.v1 : v.v0;
                }
            }
        }
        bool full = false;
        if (emissive) {
            if (*mode == 'c') {
                full = true;
            } else if (hasPointLight) {
                const float c3[3] = { (lo[0] + hi[0]) * 0.5f, (lo[1] + hi[1]) * 0.5f, (lo[2] + hi[2]) * 0.5f };
                const float dx = hi[0] - lo[0], dy = hi[1] - lo[1], dz = hi[2] - lo[2];
                full = NearPointLightSphere(s, ls, c3, 0.5f * sqrtf(dx * dx + dy * dy + dz * dz), WorldScale(s));
            }
        }
        const bool cpu = full || (emissive && laHasFlat);
        if (changed || cpu != cpuLighting || (emissive && !cpu) != pointsOff) {
            cpuLighting = cpu;
            pointsOff = emissive && !cpu;
            ApplyLighting(s, ls, tl);
            ApplyMatrices(s, tl, drawViewport);
        }
        const bool glsl = full && *mode != 'c' && LitShape(s);
        UseProgram(glsl);
        if (glsl)
            LitUniforms(s, ls, wantFade);
        else if (full)
            LightVertices(s, ls, (const GfxVertex *)base, c.vertexCount, dst);
        else if (cpu) {
            const uint8_t flatAlpha = (uint8_t)(laFlat[3] + 0.5f);
            for (uint32_t i = 0; i < c.vertexCount; i++) {
                uint8_t *col = dst[i].color;
                for (int k = 0; k < 3; k++)
                    col[k] = (uint8_t)std::min(255.0f, col[k] + laFlat[k]);
                col[3] = flatAlpha;
            }
        }
        bool cpuFaded = false;
        const bool alphaUsesDiffuse =
            (!s.lighting || cpu || (s.colorVertex && s.diffuseSource == GFX_MCS_COLOR1)) &&
            (s.stages[0].colorOp == GFX_TOP_DISABLE ||
             !(s.stages[0].alphaOp == GFX_TOP_SELECTARG1 && s.stages[0].alphaArg1 == GFX_TA_TEXTURE));
        if (wantFade && !glsl && alphaUsesDiffuse) {
            float wv[16];
            if (s.worldIdentity) {
                memcpy(wv, &s.view, sizeof(wv));
            } else {
                const float *pa = &s.world._11, *pb = &s.view._11;
                for (int r = 0; r < 4; r++)
                    for (int col = 0; col < 3; col++)
                        wv[r * 4 + col] = pa[r * 4] * pb[col] + pa[r * 4 + 1] * pb[4 + col] +
                                          pa[r * 4 + 2] * pb[8 + col] + pa[r * 4 + 3] * pb[12 + col];
            }
            const float invRange = 1.0f / (s.fadeEnd - s.fadeStart);
            const float fadeA = s.fadeEnd * invRange;
            for (uint32_t i = 0; i < c.vertexCount; i++) {
                const float x = dst[i].pos[0], y = dst[i].pos[1], z = dst[i].pos[2];
                const float ex = x * wv[0] + y * wv[4] + z * wv[8] + wv[12];
                const float ey = x * wv[1] + y * wv[5] + z * wv[9] + wv[13];
                const float ez = x * wv[2] + y * wv[6] + z * wv[10] + wv[14];
                const float dist = sqrtf(ex * ex + ey * ey + ez * ez);
                if (dist > s.fadeStart) {
                    float df = std::clamp(fadeA - dist * invRange, 0.0f, 1.0f);
                    df = df * df * (3.0f - 2.0f * df);
                    dst[i].color[3] = (uint8_t)(dst[i].color[3] * df + 0.5f);
                    cpuFaded = true;
                }
            }
        }
        SetFadeBlend(s, (wantFade && (glsl || cpuFaded)) && !s.alphaBlend);
        const GLsizei stride = sizeof(Vertex);
        const bool needReflect = !tl && ((cache.stage[0].env.kind > 0 && cache.stage[0].env.reflect) ||
                                         (cache.stage[1].env.kind > 0 && cache.stage[1].env.reflect));
        const bool needNormal = !tl && (glsl || (!cpu && s.lighting) || needReflect);
        SetArray(2, GL_NORMAL_ARRAY, needNormal);
        glVertexPointer(4, GL_FLOAT, stride, dst->pos);
        if (needNormal || vboStaleClientPtrs)
            glNormalPointer(GL_FLOAT, stride, dst->normal);
        glColorPointer(4, GL_UNSIGNED_BYTE, stride, dst->color);
        const int fogStage = needEmulatedFog ? WantedFogUnit(s) : -1;
        SetTexCoord1Array(needStage1 || fogStage == 1);
        if (fogStage != 0) {
            ClientTexUnit(0);
            glTexCoordPointer(2, GL_FLOAT, stride, dst->uv[0]);
        }
        if ((needStage1 || vboStaleClientPtrs) && fogStage != 1) {
            ClientTexUnit(1);
            glTexCoordPointer(2, GL_FLOAT, stride, dst->uv[1]);
        }
        vboStaleClientPtrs = false;
        if (needEmulatedFog || fogUnit2)
            EmulateFog(s, stride, dst);
        SetArray(0, GL_SECONDARY_COLOR_ARRAY, colorSum);
        if (colorSum)
            glSecondaryColorPointer(3, GL_UNSIGNED_BYTE, stride, dst->specular);
        SetArray(1, GL_FOG_COORDINATE_ARRAY, fogCoord);
        if (fogCoord)
            glFogCoordPointer(GL_FLOAT, stride, &dst->fog);
        if (c.firstIndex != ~0u)
            glDrawElements(PrimitiveMode(c.primitive), (GLsizei)c.indexCount, GL_UNSIGNED_SHORT,
                           &frame.indices[c.firstIndex]);
        else
            glDrawArrays(PrimitiveMode(c.primitive), 0, (GLsizei)c.vertexCount);
    }

    void Execute(GfxFrame &frame, std::vector<GfxTexture *> &, GfxReadback &readback, bool present, bool vsync,
                 bool stretch) override
    {
        if (context == nullptr)
            return;
        AdoptWindowSize(stretch);
        if (hasVBO) {
            for (GfxVertexBuffer *b : frame.buffers)
                EnsureVertexBuffer(b);
        }
        lastState = nullptr;
        for (const GfxCommand &c : frame.commands) {
            if (c.type == GFX_CMD_TARGET)
                SetTarget(c.target);
            else if (c.type == GFX_CMD_CLEAR)
                Clear(c);
            else if (c.type == GFX_CMD_DRAW)
                Draw(frame, c);
            // GFX_CMD_BACKDROP: TinyGL fades horizon geometry via back-buffer alpha blending.
        }
        UnbindVbo();
        SetTarget(NULL);
        if (present)
            Present(readback, vsync, stretch);
    }

    // A rectangle of the back buffer, Direct3D's rows (top first), 0xAARRGGBB.
    void ReadBack(int x, int y, int w, int h, std::vector<uint32_t> &out)
    {
        if (w <= 0 || h <= 0 || backW <= 0 || backH <= 0) {
            out.clear();
            return;
        }
        if (directPresent && capW > 0 && capH > 0 && (backW != capW || backH != capH)) {
            int rx0 = std::clamp(x * backW / capW, 0, backW - 1);
            int ry0 = std::clamp(y * backH / capH, 0, backH - 1);
            int rx1 = std::min(backW, std::max(rx0 + 1, (x + w) * backW / capW));
            int ry1 = std::min(backH, std::max(ry0 + 1, (y + h) * backH / capH));
            int rw = rx1 - rx0, rh = ry1 - ry0;
            pixels.resize((size_t)rw * rh * 4);
            glReadPixels(backX + rx0, backY + backH - ry0 - rh, rw, rh, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            out.resize((size_t)w * h);
            for (int row = 0; row < h; row++) {
                int srow = rh - 1 - (row * rh / h);
                const uint8_t *src = &pixels[(size_t)srow * rw * 4];
                uint32_t *dst = &out[(size_t)row * w];
                for (int col = 0; col < w; col++) {
                    const uint8_t *p = src + (size_t)(col * rw / w) * 4;
                    dst[col] = (uint32_t)p[3] << 24 | (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
                }
            }
            return;
        }
        pixels.resize((size_t)w * h * 4);
        glReadPixels(backX + x, backY + backH - y - h, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        out.resize((size_t)w * h);
        for (int row = 0; row < h; row++)
            ToWords(&pixels[(size_t)(h - 1 - row) * w * 4], &out[(size_t)row * w], w);
    }

    void Present(GfxReadback &readback, bool vsync, bool stretch)
    {
        int sw = winW, sh = winH;
        int logW = directPresent && capW > 0 ? capW : backW;
        int logH = directPresent && capH > 0 ? capH : backH;
        if (readback.requested && readback.width > 0 && readback.height > 0 && logW > 0 && logH > 0 &&
            backW > 0 && backH > 0) {
            int x = std::max(0, std::min(readback.x, logW - 1));
            int y = std::max(0, std::min(readback.y, logH - 1));
            int w = std::min(readback.width, logW - x), h = std::min(readback.height, logH - y);
            ReadBack(x, y, w, h, readback.pixels);
            readback.readyWidth = w;
            readback.readyHeight = h;
            readback.ready = true;
            readback.requested = false;
        }
        if (Gfx_FrameHashWanted() && logW > 0 && logH > 0 && backW > 0 && backH > 0) {
            std::vector<uint32_t> frame;
            ReadBack(0, 0, logW, logH, frame);
            Gfx_HashFrame((const uint8_t *)frame.data(), logW, logH);
        }
        if ((SDL_GetWindowFlags(window) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN)) || sw <= 0 || sh <= 0) {
            SDL_Delay(16);
            return;
        }
        int interval = vsync ? 1 : 0;
        if (swapInterval != interval) {
            SDL_GL_SetSwapInterval(interval);
            swapInterval = interval;
        }
        if (sw != shownW || sh != shownH) {
            Sys_Log("gfx: %dx%d shown in %dx%d pixels", backW, backH, sw, sh);
            shownW = sw;
            shownH = sh;
        }
        if (directPresent) {
            if (backX > 0 || backY > 0 || backW < sw || backH < sh) {
                glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
                if (backX > 0) {
                    glScissor(0, 0, backX, sh);
                    glClear(GL_COLOR_BUFFER_BIT);
                }
                if (backX + backW < sw) {
                    glScissor(backX + backW, 0, sw - (backX + backW), sh);
                    glClear(GL_COLOR_BUFFER_BIT);
                }
                if (backY > 0) {
                    glScissor(0, 0, sw, backY);
                    glClear(GL_COLOR_BUFFER_BIT);
                }
                if (backY + backH < sh) {
                    glScissor(0, backY + backH, sw, sh - (backY + backH));
                    glClear(GL_COLOR_BUFFER_BIT);
                }
                cache.view.scissor[0] = -1;
                lastViewportGen = 0;
                lastState = nullptr;
            }
        } else {
            PresentationRect rect = GetPresentationRect(backW, backH, sw, sh, stretch);
            if (sw != backW || sh != backH || rect.width != backW || rect.height != backH) {
                if (present == 0)
                    present = Texture2D(Pow2(backW), Pow2(backH), NULL);
                BindUnit0(GL_TEXTURE_2D, present);
                glDisable(GL_SCISSOR_TEST);
                glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, backW, backH);
                glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
                glClear(GL_COLOR_BUFFER_BIT);
                glEnable(GL_SCISSOR_TEST);
                Blit(present, Pow2(backW), Pow2(backH), backW, backH, rect.x, sh - rect.y - rect.height, rect.width,
                     rect.height, smooth);
            }
        }
        SDL_GL_SwapWindow(window);
    }
};

} // namespace

GfxExecutor *Gfx_CreateGlExecutor(void)
{
    return new Executor;
}

unsigned long long Gfx_PrepareGlWindow(void)
{
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
    return SDL_WINDOW_OPENGL;
}
