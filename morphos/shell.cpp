#include "platform/platform.h"
#include <cstdio>
#include <proto/dos.h>

// libnix opens this device before main when Ambient starts the tool.
extern "C" { char __stdiowin[] = "NIL:"; }

int Platform_InitMorphOS()
{
    enum { Data, UserDir, Demo, Debug, GameGauge, Count };
    LONG values[Count] = {};
    RDArgs *args = nullptr;
    if (Cli()) {
        args = ReadArgs("DATA/K,USERDIR/K,DEMO/K/N,DEBUG/S,GAMEGAUGE/S", values, nullptr);
        if (!args) {
            PrintFault(IoErr(), "opencmr2");
            return RETURN_FAIL;
        }
    }

    PlatformOptions options;
    char seconds[16];
    if (values[Demo]) {
        LONG n = *reinterpret_cast<LONG *>(values[Demo]);
        if (n < 0) {
            std::fprintf(stderr, "DEMO requires a non-negative number of seconds.\n");
            FreeArgs(args);
            return RETURN_FAIL;
        }
        std::snprintf(seconds, sizeof(seconds), "%ld", (long)n);
        options.demoSeconds = seconds;
    }
    if (values[Data])
        options.dataDir = reinterpret_cast<const char *>(values[Data]);
    if (values[UserDir])
        options.userDir = reinterpret_cast<const char *>(values[UserDir]);
    if (values[GameGauge])
        options.gameArgs = "gamegauge";
    if (!values[Debug]) {
        std::freopen("NIL:", "w", stdout);
        std::freopen("NIL:", "w", stderr);
    }

    bool started = Platform_Init(options);
    if (args)
        FreeArgs(args);
    return started ? RETURN_OK : RETURN_ERROR;
}
