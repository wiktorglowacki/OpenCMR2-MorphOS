// Opens the game's window through SDL3 and the renderer and draws for a while,
// without game data: a vertex-coloured triangle (red, green, blue corners), a
// red/blue checkerboard texture and a yellow 3D triangle on a dark blue clear.
//   gfx_smoke [seconds]
#include "port/sys.h"
#include "port/gfx.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

static void Stage(int op, int arg)
{
    Gfx_SetStageColorOp(0, op);
    Gfx_SetStageColorArg1(0, arg);
    Gfx_SetStageAlphaOp(0, op);
    Gfx_SetStageAlphaArg1(0, arg);
}

int main(int argc, char **argv)
{
    Uint64 seconds = argc > 1 ? strtoul(argv[1], NULL, 10) : 30;
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    if (!Sys_CreateWindow("OpenCMR2 gfx smoke", FALSE) || !Gfx_SetVideoMode(640, 480, FALSE)) {
        fprintf(stderr, "no window: %s\n", SDL_GetError());
        return 1;
    }
    fprintf(stderr, "renderer: %s\n", Gfx_GetRendererName());
    GfxTexture *checker = Gfx_CreateTexture(64, 64, GFX_FORMAT_BGRA8, 1, GFX_TEXTURE_RENDER_TARGET);
    GfxLockedRect rect;
    Gfx_LockTexture(checker, 0, 0, &rect);
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++)
            ((DWORD *)((BYTE *)rect.pixels + y * rect.pitch))[x] = ((x ^ y) & 8) ? 0xffff0000 : 0xff0000ff;
    Gfx_UnlockTexture(checker, 0, 0);

    const GfxTLVertex triangle[3] = {
        {60, 400, 0.5f, 1, 0xffff0000, 0, 0, 0},
        {260, 400, 0.5f, 1, 0xff00ff00, 0, 0, 0},
        {160, 120, 0.5f, 1, 0xff0000ff, 0, 0, 0},
    };
    const GfxTLVertex quad[4] = {
        {380, 120, 0.5f, 1, 0xffffffff, 0, 0, 0},
        {580, 120, 0.5f, 1, 0xffffffff, 0, 1, 0},
        {380, 320, 0.5f, 1, 0xffffffff, 0, 0, 1},
        {580, 320, 0.5f, 1, 0xffffffff, 0, 1, 1},
    };
    const GfxVertex solid[3] = {
        {-0.5f, -0.9f, 3, 0, 0, -1, 0xffffff00, 0, 0, 0, 0, 0},
        {0.5f, -0.9f, 3, 0, 0, -1, 0xffffff00, 0, 0, 0, 0, 0},
        {0, -0.4f, 3, 0, 0, -1, 0xffffff00, 0, 0, 0, 0, 0},
    };
    const GfxMatrix identity = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    // Direct3D perspective, 90 degrees, 4:3, near 1, far 100.
    const GfxMatrix projection = {0.75f, 0, 0, 0, 0, 1, 0, 0, 0, 0, 100.0f / 99, 1, 0, 0, -100.0f / 99, 0};

    unsigned frames = 0;
    for (Uint64 start = SDL_GetTicks(); SDL_GetTicks() - start < seconds * 1000; frames++) {
        SDL_PumpEvents();
        Gfx_BeginScene();
        Gfx_Clear(GFX_CLEAR_TARGET | GFX_CLEAR_ZBUFFER, 0xff203040, 1.0f);
        Gfx_SetCullMode(GFX_CULL_NONE);
        Gfx_SetDepthTest(FALSE);
        Gfx_SetLighting(FALSE);
        Gfx_SetTexture(0, NULL);
        Stage(GFX_TOP_SELECTARG1, GFX_TA_DIFFUSE);
        Gfx_DrawPrimitiveTL(GFX_TRIANGLELIST, triangle, 3);
        Gfx_SetTexture(0, checker);
        Stage(GFX_TOP_SELECTARG1, GFX_TA_TEXTURE);
        Gfx_DrawPrimitiveTL(GFX_TRIANGLESTRIP, quad, 4);
        Gfx_SetTexture(0, NULL);
        Stage(GFX_TOP_SELECTARG1, GFX_TA_DIFFUSE);
        Gfx_SetTransform(GFX_TRANSFORM_WORLD, &identity);
        Gfx_SetTransform(GFX_TRANSFORM_VIEW, &identity);
        Gfx_SetTransform(GFX_TRANSFORM_PROJECTION, &projection);
        Gfx_DrawPrimitive(GFX_TRIANGLELIST, solid, 3);
        Gfx_EndScene();
        Gfx_Present(TRUE);
    }
    fprintf(stderr, "gfx_smoke: %u frames in %u s\n", frames, (unsigned)seconds);
    Gfx_SetRenderTarget(checker);
    Gfx_PushState();
    Gfx_Clear(GFX_CLEAR_TARGET, 0xff203040, 1.0f);
    Gfx_DestroyTexture(checker);
    Gfx_PopState();
    Gfx_Present(TRUE);
    Sys_DestroyWindow();
    // A new window must get a fresh TinyGL context after the first one closes.
    if (!Sys_CreateWindow("OpenCMR2 reopen", FALSE) || !Gfx_SetVideoMode(640, 480, FALSE))
        return 1;
    Gfx_BeginScene();
    Gfx_Clear(GFX_CLEAR_TARGET, 0xff203040, 1.0f);
    Gfx_EndScene();
    Gfx_Present(TRUE);
    Sys_DestroyWindow();
    SDL_Quit();
    return 0;
}
