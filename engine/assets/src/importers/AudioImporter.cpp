#include "Importers.h"

#include "../MiniaudioDecoder.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>

// WAV, OGG Vorbis, MP3 and FLAC. The file is checked by decoding its header with miniaudio and kept encoded;
// the audio system (milestone 7) decodes it when it is loaded or while it plays.
namespace aether::assets::detail
{
namespace
{

constexpr std::array<std::string_view, 4> kAudioExtensions = {"wav", "ogg", "mp3", "flac"};

AudioCodec CodecOf(std::string_view path)
{
    std::string lower(path);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
    if (lower.ends_with(".ogg"))
    {
        return AudioCodec::Ogg;
    }
    if (lower.ends_with(".mp3"))
    {
        return AudioCodec::Mp3;
    }
    if (lower.ends_with(".flac"))
    {
        return AudioCodec::Flac;
    }
    return AudioCodec::Wav;
}

class AudioImporter final : public IAssetImporter
{
public:
    std::string_view GetName() const override { return "Audio"; }
    u32 GetVersion() const override { return 1; }
    std::span<const std::string_view> GetExtensions() const override { return kAudioExtensions; }
    AssetType GetMainType() const override { return AssetType::Audio; }
    const refl::TypeInfo* GetSettingsType() const override
    {
        return refl::TypeRegistry::Global().Get<AudioImportSettings>();
    }

    bool Import(ImportContext& context) const override
    {
        AudioData audio;
        audio.codec = CodecOf(context.GetAssetPath());
        std::string error;
        if (!ProbeAudio(context.GetSource(), audio.channels, audio.sampleRate, audio.frameCount, error))
        {
            context.Fail(error);
            return false;
        }
        audio.streaming = context.GetSettings<AudioImportSettings>().streaming;
        audio.encoded.assign(context.GetSource().begin(), context.GetSource().end());
        context.AddAsset("", AssetType::Audio, Encode(audio));
        return true;
    }
};

// Scene files are assets too (they get a GUID, so builds can list them), but nothing is converted: the
// editor and the player read the text file.
class SceneImporter final : public IAssetImporter
{
public:
    std::string_view GetName() const override { return "Scene"; }
    u32 GetVersion() const override { return 1; }
    std::span<const std::string_view> GetExtensions() const override
    {
        static constexpr std::array<std::string_view, 1> kExtensions = {"scene"};
        return kExtensions;
    }
    AssetType GetMainType() const override { return AssetType::Scene; }
    bool Import(ImportContext& /*context*/) const override { return true; }
};

} // namespace

std::unique_ptr<IAssetImporter> CreateAudioImporter()
{
    return std::make_unique<AudioImporter>();
}

std::unique_ptr<IAssetImporter> CreateSceneImporter()
{
    return std::make_unique<SceneImporter>();
}

} // namespace aether::assets::detail
