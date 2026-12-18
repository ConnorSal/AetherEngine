// The implementations of the single-file libraries the importers use. Compiled in its own target without the
// engine's warning flags (they are not our code).
#define STB_IMAGE_IMPLEMENTATION
#define STBI_FAILURE_USERMSG
#include <stb_image.h>

#define STB_IMAGE_RESIZE_IMPLEMENTATION
#include <stb_image_resize2.h>

#define STB_RECT_PACK_IMPLEMENTATION
#include <stb_rect_pack.h>

#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>

#define CGLTF_IMPLEMENTATION
#include <cgltf.h>

// miniaudio decodes Vorbis through stb_vorbis: the declarations first, the implementation after miniaudio.
#define STB_VORBIS_HEADER_ONLY
#include <stb_vorbis.c>

// Only the decoders: playback (milestone 7) moves this into the audio module with device I/O enabled.
#define MA_NO_DEVICE_IO
#define MA_NO_ENGINE
#define MA_NO_NODE_GRAPH
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_GENERATION
#define MA_NO_ENCODING
#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>

#undef STB_VORBIS_HEADER_ONLY
#include "MiniaudioDecoder.h"
#include <stb_vorbis.c>

#include <format>

namespace aether::assets::detail
{

bool ProbeAudio(std::span<const u8> encoded, u32& channels, u32& sampleRate, u64& frameCount,
                std::string& error)
{
    ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, 0);
    ma_decoder decoder;
    const ma_result result = ma_decoder_init_memory(encoded.data(), encoded.size(), &config, &decoder);
    if (result != MA_SUCCESS)
    {
        error = std::format("not a readable WAV, OGG Vorbis, MP3 or FLAC file ({})",
                            ma_result_description(result));
        return false;
    }
    ma_uint64 length = 0;
    ma_decoder_get_length_in_pcm_frames(&decoder, &length);
    channels = decoder.outputChannels;
    sampleRate = decoder.outputSampleRate;
    frameCount = length;
    ma_decoder_uninit(&decoder);
    if (channels == 0 || sampleRate == 0)
    {
        error = "the sound has no channels or no sample rate";
        return false;
    }
    return true;
}

} // namespace aether::assets::detail
