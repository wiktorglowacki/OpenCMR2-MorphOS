// Process entry point: sets up the platform and runs the game's main loop
// (CMain::Initialize, which was WinMain's body).

#include "platform/platform.h"
#include "port/sys.h"
#include "diagnostics/timing.h"
#include "main.h"

// On Android, SDLActivity calls SDL_main, which SDL_main.h renames main to.
#ifndef __ANDROID__
#define SDL_MAIN_HANDLED
#endif
#include <SDL3/SDL_main.h>
#ifdef __MORPHOS__
#include <stdio.h>
#include <stdlib.h>
#endif

int main(int argc, char **argv)
{
#ifdef __MORPHOS__
    // Suppress libnix's CON: output window when launched from Ambient.
    if (argc == 0 && getenv("OPENCMR2_DEBUG") == NULL) {
        (void)freopen("NIL:", "w", stdout);
        (void)freopen("NIL:", "w", stderr);
    }
#endif
    SDL_SetMainReady();
#ifdef __MORPHOS__
    int result = Platform_InitMorphOS();
    if (result != 0)
        return Platform_WasSetupCanceled() ? 0 : result;
#else
    if (!Platform_Init(argc, argv))
        return Platform_WasSetupCanceled() ? 0 : 1;
#endif
    Diagnostics::StartProfileFromEnvironment();
    unsigned int code = CMain::Initialize(Sys_GetCommandLine());
    Diagnostics::StopProfile();
    Platform_Shutdown();
    return (int)code;
}
