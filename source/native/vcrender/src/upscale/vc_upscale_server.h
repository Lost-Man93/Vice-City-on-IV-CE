// Native x64 bridge-side temporal upscale service. Project integration, MIT.
#pragma once
#include <windows.h>
#include <d3d9.h>
#include "vc_upscale_wire.h"

// Called only by the bridge's ordered device FIFO. All objects are real,
// server-local DXVK D3D9 interfaces. A successful result contains this frame's
// output, never the previous frame. The frame RPC carries no Vulkan handle.
// VCB_ServerFg* is the exception: the helper's pipe and its ack handles live in this
// process, and the game relays whole frame-generation messages through them.
HRESULT VCB_ServerUpscaleFrame(const VCBConfig&, const VCBFrame&,
    IDirect3DDevice9*, IDirect3DTexture9* scene, IDirect3DTexture9* home,
    IDirect3DTexture9* depth, IDirect3DTexture9* mv, VCBResult&);

// Call BEFORE Reset/ResetEx/final device Release, and at server shutdown.
// nullptr tears down the active device. This function never runs from DllMain.
bool VCB_ServerUpscaleShutdown(IDirect3DDevice9* device);

// A server device with unretired custom GPU work must not be forcibly released
// by the bridge's release-until-zero cleanup. Leave it to process teardown.
bool VCB_ServerUpscaleDeviceQuarantined(IDirect3DDevice9* device);

// VCRender: where the service's lines go (the host log). Optional.
void VCB_ServerUpscaleSetLog(void (*log)(const char*));

// Frame generation relay. All three take the same lock as VCB_ServerUpscaleFrame.
// Query: zeros when the helper is not up. helperOut is a process handle in the game.
bool VCB_ServerFgQuery(uint64_t* caps, uint32_t* fast, uint32_t* handleType, uint64_t* helperInClient);
// late: 0 ok, 1 deadline, 2 broken. A failed call still reports late when the pointer is set.
bool VCB_ServerFgIo(const void* write, uint32_t writeBytes, void* read, uint32_t readBytes, uint32_t timeoutMs, uint32_t* late);
void VCB_ServerFgClose(uint64_t hostHandle);

// Frame generation in this process (VCRender, 2026-12-05). The game side cannot run it on this path: DXVK is here, not
// in the game. When fg=1 and the helper offers it, VCB_ServerFgQuery reports FEED_CAP_FG_RENDERER instead of the
// relay's caps, and the host drives the helper itself:
// - doPresent calls VCB_ServerFgPresent with the frame's final picture before its own readback. True: a generated frame
//   that goes BEFORE this one is queued. *generated is the service's render target holding it once the GPU has run the
//   queued work (read it back first, then the real frame), and *pair is its number.
// - the client calls VCB_ServerFgHudless once a frame, before the first 3D overlay that is not the scene camera
//   (the phone) or, when that draw does not come, before the first blended interface draw. The host copies the
//   picture as it stands. Generated frames keep the real frame's pixel wherever the two differ: the overlay and the
//   interface. 1 copied, 0 not ready (ask again next frame), 2 do not ask again this session.
// - after that readback completed, the copier asks VCB_ServerFgAnswer(pair): 1 the helper generated it, 0 it did not
//   (the image is stale and must not be shown), -1 not known. Safe from any thread.
bool VCB_ServerFgPresent(IDirect3DDevice9* device, IDirect3DSurface9* picture, IDirect3DSurface9** generated, uint64_t* pair);
uint32_t VCB_ServerFgHudless();
// The settings menu's switch (Settings > Graphics > Frame Generation; the game side saves it as fg in DLSS-IV.cfg). Off stops
// the pairs at once; on starts them once the rate allows. Returns VCB_FG_SWITCH_LIVE, or VCB_FG_SWITCH_NEXT where frame
// generation cannot run in this session. Takes the same lock.
enum : uint32_t { VCB_FG_SWITCH_LIVE = 1, VCB_FG_SWITCH_NEXT = 2 };   // vcr_proto.h's VCR_FG_SWITCH_*
uint32_t VCB_ServerFgSwitch(bool on);
int VCB_ServerFgAnswer(uint64_t pair);
