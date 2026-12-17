// MorphOS: no SDL_GPU, no menu shortcut, no network play.
#include "render/gfx_internal.h"
#include "platform/platform.h"
#include "platform/morphos_version.h"
#include "port/net.h"

extern "C" int __stack = 4 * 1024 * 1024;
__attribute__((used)) static const char s_version[] =
    "$VER: " OPENCMR2_MORPHOS_NAME " " OPENCMR2_MORPHOS_VERSION " (17.12.2026)";

GfxExecutor *Gfx_CreateGpuExecutor(void) { return Gfx_CreateNullExecutor(); }
bool Gfx_GpuIsAvailable(void) { return false; }

bool Shortcut_IsSupported(void) { return false; }
const char *Shortcut_MenuName(void) { return ""; }
bool Shortcut_Update(bool) { return false; }

extern "C" {
HRESULT Net_EnumProviders(NetProviderCallback, void *) { return NET_OK; }
HRESULT Net_InitializeConnection(int) { return NET_ERR_INVALIDPARAMS; }
HRESULT Net_EnumSessions(const NetGuid *, DWORD, NetSessionCallback, void *) { return NET_ERR_UNINITIALIZED; }
HRESULT Net_Open(const NetSessionDesc *, DWORD) { return NET_ERR_UNINITIALIZED; }
HRESULT Net_Close(void) { return NET_OK; }
HRESULT Net_GetSessionDesc(NetSessionDesc *) { return NET_ERR_NOCONNECTION; }
HRESULT Net_SetSessionDesc(const NetSessionDesc *) { return NET_ERR_NOCONNECTION; }
HRESULT Net_CreatePlayer(NetPlayerID *, const NetName *, const void *, DWORD) { return NET_ERR_NOCONNECTION; }
HRESULT Net_DestroyPlayer(NetPlayerID) { return NET_ERR_INVALIDPLAYER; }
HRESULT Net_EnumPlayers(NetPlayerCallback, void *) { return NET_ERR_NOCONNECTION; }
HRESULT Net_SetPlayerData(NetPlayerID, const void *, DWORD) { return NET_ERR_NOCONNECTION; }
HRESULT Net_Send(NetPlayerID, NetPlayerID, BOOL, const void *, DWORD) { return NET_ERR_NOCONNECTION; }
HRESULT Net_Receive(NetPlayerID *, NetPlayerID *, void *, DWORD *) { return NET_ERR_NOMESSAGES; }
}
