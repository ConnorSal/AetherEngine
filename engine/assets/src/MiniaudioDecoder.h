#pragma once

#include <aether/core/Types.h>

#include <span>
#include <string>

namespace aether::assets::detail
{

// Reads the format and length of an encoded sound (WAV, OGG Vorbis, MP3, FLAC) with miniaudio's decoders.
bool ProbeAudio(std::span<const u8> encoded, u32& channels, u32& sampleRate, u64& frameCount,
                std::string& error);

} // namespace aether::assets::detail
