module;
#include <cstdint>
#include <cstdlib>
#include <cstring>

#define DR_WAV_IMPLEMENTATION
#define DR_WAV_NO_STDIO
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#include <dr_flac.h>
#include <dr_mp3.h>
#include <dr_wav.h>

#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include <stb_vorbis.c>

export module audioDecode;

import std;

export namespace audio {
    struct Pcm {
        int channels = 0;
        int sampleRate = 0;
        // 인터리브 16비트
        std::vector<std::int16_t> samples;

        std::size_t frames() const {
            return channels > 0 ? samples.size() / channels : 0;
        }
    };

    constexpr std::size_t kMaxDecodedBytes = 256u * 1024 * 1024;

    // WAV, FLAC, MP3, OGG Vorbis. 형식은 앞머리로 판별
    // 디코딩 결과가 maxBytes를 넘으면 읽기 전에 거절
    std::expected<Pcm, std::string> decode(
        std::string_view bytes,
        std::size_t maxBytes = kMaxDecodedBytes
    );
}

namespace {
    using audio::Pcm;
    using Result = std::expected<Pcm, std::string>;

    bool startsWith(std::string_view s, std::string_view prefix) {
        return s.substr(0, prefix.size()) == prefix;
    }

    bool looksLikeMp3(std::string_view s) {
        if (startsWith(s, "ID3"))
            return true;
        return s.size() >= 2 && static_cast<unsigned char>(s[0]) == 0xFF &&
               (static_cast<unsigned char>(s[1]) & 0xE0) == 0xE0;
    }

    Result tooLarge(std::size_t maxBytes) {
        return std::unexpected(
            std::format("decoded audio is larger than {} bytes", maxBytes)
        );
    }

    bool fits(std::uint64_t frames, int channels, std::size_t maxBytes) {
        if (channels <= 0)
            return false;
        return frames <= maxBytes / (static_cast<std::uint64_t>(channels) * 2);
    }

    Result decodeWav(std::string_view bytes, std::size_t maxBytes) {
        drwav wav;
        if (!drwav_init_memory(&wav, bytes.data(), bytes.size(), nullptr))
            return std::unexpected("invalid WAV data");
        Result out = [&]() -> Result {
            if (!fits(wav.totalPCMFrameCount, wav.channels, maxBytes))
                return tooLarge(maxBytes);
            Pcm pcm;
            pcm.channels = wav.channels;
            pcm.sampleRate = static_cast<int>(wav.sampleRate);
            pcm.samples.resize(wav.totalPCMFrameCount * wav.channels);
            drwav_uint64 got = drwav_read_pcm_frames_s16(
                &wav, wav.totalPCMFrameCount, pcm.samples.data()
            );
            pcm.samples.resize(got * wav.channels);
            return pcm;
        }();
        drwav_uninit(&wav);
        return out;
    }

    Result decodeFlac(std::string_view bytes, std::size_t maxBytes) {
        drflac* flac = drflac_open_memory(bytes.data(), bytes.size(), nullptr);
        if (!flac)
            return std::unexpected("invalid FLAC data");
        Result out = [&]() -> Result {
            if (!fits(flac->totalPCMFrameCount, flac->channels, maxBytes))
                return tooLarge(maxBytes);
            Pcm pcm;
            pcm.channels = flac->channels;
            pcm.sampleRate = static_cast<int>(flac->sampleRate);
            pcm.samples.resize(flac->totalPCMFrameCount * flac->channels);
            drflac_uint64 got = drflac_read_pcm_frames_s16(
                flac, flac->totalPCMFrameCount, pcm.samples.data()
            );
            pcm.samples.resize(got * flac->channels);
            return pcm;
        }();
        drflac_close(flac);
        return out;
    }

    Result decodeMp3(std::string_view bytes, std::size_t maxBytes) {
        drmp3 mp3;
        if (!drmp3_init_memory(&mp3, bytes.data(), bytes.size(), nullptr))
            return std::unexpected("invalid MP3 data");
        Result out = [&]() -> Result {
            drmp3_uint64 total = drmp3_get_pcm_frame_count(&mp3);
            if (total == 0)
                return std::unexpected("invalid MP3 data");
            if (!fits(total, mp3.channels, maxBytes))
                return tooLarge(maxBytes);
            Pcm pcm;
            pcm.channels = mp3.channels;
            pcm.sampleRate = static_cast<int>(mp3.sampleRate);
            pcm.samples.resize(total * mp3.channels);
            drmp3_uint64 got =
                drmp3_read_pcm_frames_s16(&mp3, total, pcm.samples.data());
            pcm.samples.resize(got * mp3.channels);
            return pcm;
        }();
        drmp3_uninit(&mp3);
        return out;
    }

    Result decodeVorbis(std::string_view bytes, std::size_t maxBytes) {
        int error = 0;
        stb_vorbis* v = stb_vorbis_open_memory(
            reinterpret_cast<const unsigned char*>(bytes.data()),
            static_cast<int>(bytes.size()),
            &error,
            nullptr
        );
        if (!v)
            return std::unexpected("invalid OGG Vorbis data");
        Result out = [&]() -> Result {
            stb_vorbis_info info = stb_vorbis_get_info(v);
            unsigned int total = stb_vorbis_stream_length_in_samples(v);
            if (total == 0)
                return std::unexpected("invalid OGG Vorbis data");
            if (!fits(total, info.channels, maxBytes))
                return tooLarge(maxBytes);
            Pcm pcm;
            pcm.channels = info.channels;
            pcm.sampleRate = static_cast<int>(info.sample_rate);
            pcm.samples.resize(static_cast<std::size_t>(total) * info.channels);
            int got = stb_vorbis_get_samples_short_interleaved(
                v,
                info.channels,
                pcm.samples.data(),
                static_cast<int>(pcm.samples.size())
            );
            pcm.samples.resize(static_cast<std::size_t>(got) * info.channels);
            return pcm;
        }();
        stb_vorbis_close(v);
        return out;
    }
}

std::expected<audio::Pcm, std::string> audio::decode(
    std::string_view bytes,
    std::size_t maxBytes
) {
    Result out = [&]() -> Result {
        if (startsWith(bytes, "RIFF"))
            return decodeWav(bytes, maxBytes);
        if (startsWith(bytes, "fLaC"))
            return decodeFlac(bytes, maxBytes);
        if (startsWith(bytes, "OggS"))
            return decodeVorbis(bytes, maxBytes);
        if (looksLikeMp3(bytes))
            return decodeMp3(bytes, maxBytes);
        return std::unexpected("unsupported audio format");
    }();
    if (out && (out->samples.empty() || out->sampleRate <= 0))
        return std::unexpected("audio has no samples");
    return out;
}
