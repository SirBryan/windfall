// SPDX-License-Identifier: MIT
#pragma once
// RDNA4 (GFX12) bring-up for windfall-amdgpu: Navi 48 from posted to a compute shader.
// As with Navi 32, everything it touches lives in VRAM: no bus mastering, no interrupts.
#include "gfx10.hpp"
#include "video_block.hpp"

namespace windfall::amdgpu {

// Radeon RX 9070 XT; the RX 9070 has the same chip and the same ID.
inline bool is_navi48(uint16_t deviceId) { return deviceId == 0x7550; }

// These do what their gfx11 counterparts do.
uint32_t gfx12_memsize(const Bus &bus);
bool gfx12_wait_boot(const Bus &bus);
int gfx12_status(const Bus &bus);
int gfx12_firmware_check(const char *fwDir);
int gfx12_ring_test(const Bus &bus, const char *fwDir, const Gfx10Vbios &vbios, const Gfx10Power &power = {});
int gfx12_run_kernel(const Bus &bus, const char *fwDir, const Gfx10Vbios &vbios, const char *path, const char *check);
int gfx12_init(const Bus &bus, const char *fwDir, const Gfx10Vbios &vbios, const Gfx10Power &power, Handoff &out);
bool gfx12_write_card(const Bus &bus, const char *fwDir, const Gfx10Vbios &vbios, const char *path);
// restore: gives the card its PCI configuration back. With it, 0 means that the card is as after power-on.
int gfx12_reset(const Bus &bus, const std::function<bool()> &restore = {});
// Whether the card's security processor runs: a start needs a reset then. Only for a card that is posted.
bool gfx12_started(const Bus &bus);
int gfx12_modeset(const Bus &bus, const char *fwDir, const Gfx10Vbios &vbios, const ModeRequest &want, wf_display *follow = nullptr);
int gfx12_display_port(const Bus &bus, const Gfx10Vbios &vbios);
bool gfx12_sound_connected(const Bus &bus, bool &dp);
int gfx12_display_watch(const Bus &bus, const char *fwDir, const Gfx10Vbios &vbios, const DisplayHost &host, unsigned rounds);
bool gfx12_screen(const Bus &bus, const Gfx10Vbios &vbios, Gfx10Screen &out);
// A number that stays the same for one monitor, from its EDID (FNV-1a). 0: it can't be read.
uint32_t gfx12_monitor_id(const Bus &bus, const Gfx10Vbios &vbios);
extern const ScreenCalls kGfx12ScreenCalls;
std::unique_ptr<displays::Heads> gfx12_heads(const Bus &bus, const char *fwDir, const Gfx10Vbios &vbios, Fill fill);
void gfx12_flush(const Bus &bus); // makes what the CPU wrote to VRAM visible to the card
int gfx12_display_status(const Bus &bus);
int gfx12_display_edid(const Bus &bus, const Gfx10Vbios &vbios);
std::unique_ptr<VideoBlock> gfx12_video(const Bus &bus, const char *fwDir);
int gfx12_clocks(const Bus &bus, int sclkMHz, int mclkMHz, int profile);
bool gfx12_load(const Bus &bus, int &percent, int &celsius);

} // namespace windfall::amdgpu
