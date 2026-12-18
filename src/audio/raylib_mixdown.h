#pragma once

// What the engine adds to raylib's audio (raylib_mixdown.c): the mix pulled block by block, with
// no sound device, as a recording needs it. Every other audio call of raylib works as it does on a
// device.

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Opens raylib's audio on no device, mixing at `sampleRate` in interleaved float stereo. Nothing
// plays by itself: the mix moves on only as RenderAudioMix asks for it. IsAudioDeviceReady says
// whether it opened; CloseAudioDevice closes it.
void InitAudioMixdown(unsigned int sampleRate);

// The next `frameCount` frames of the mix, as the device would have played them: every stream
// that plays, through its processors, then the mixed processors, at the master volume.
void RenderAudioMix(float *frames, unsigned int frameCount);

// The frames a second the opened device mixes at (a mixdown's, as it was asked for): what the
// effects are tuned by, so a cutoff and a reverb mean the same on every device. 0 when none is open.
unsigned int RedgemAudioSampleRate(void);

// sizeof(ma_device) + sizeof(ma_device_config) as raylib's audio module was compiled: what
// includes miniaudio's header elsewhere must read it with the same options (editor/voice/microphone.cpp).
size_t RedgemMiniaudioDeviceBytes(void);

#ifdef __cplusplus
}
#endif
