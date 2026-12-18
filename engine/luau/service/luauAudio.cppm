module;
#include <lua.h>
#include <lualib.h>

export module luau:service.luauAudio;
import :common;
import :object.event;
import :object.registry;
import :service.audio;
import property;
import signal_safe;

import std;

export namespace luau::object {
    class AudioObject : public Audio {
       private:
        Property<float> masterVolume;
        Property<bool> availableProp;

        Event endedEvent;
        SafeSignal<VoiceId>::Connection endedLink =
            relay(voiceEnded, endedEvent);

        objRegInfo regInfo;

        static AudioObject& self(lua_State* L) {
            return *static_cast<AudioObject*>(
                checkObjectInstance(L, 1, "Audio")
            );
        }

        static int lLoad(lua_State* L);
        static int lUnload(lua_State* L);
        static int lGetSoundInfo(lua_State* L);
        static int lPlay(lua_State* L);
        static int lStop(lua_State* L);
        static int lPause(lua_State* L);
        static int lResume(lua_State* L);
        static int lIsPlaying(lua_State* L);
        static int lSetVoice(lua_State* L);
        static int lSetListener(lua_State* L);

       public:
        explicit AudioObject(AudioBackend& impl);

        const objRegInfo& info() const { return regInfo; }
    };
}

using luau::object::AudioObject;
using namespace luau::object;

namespace {
    std::string_view checkBytes(lua_State* L, int idx) {
        if (lua_isbuffer(L, idx)) {
            std::size_t len = 0;
            void* p = lua_tobuffer(L, idx, &len);
            return {static_cast<const char*>(p), len};
        }
        if (lua_type(L, idx) != LUA_TSTRING)
            luaL_typeerror(L, idx, "string or buffer");
        std::size_t len = 0;
        const char* s = lua_tolstring(L, idx, &len);
        return {s, len};
    }

    Vec3 checkVec3(lua_State* L, int idx) {
        const float* v = luaL_checkvector(L, idx);
        return {v[0], v[1], v[2]};
    }

    double numberOption(lua_State* L, int idx, const char* name) {
        if (lua_type(L, idx) != LUA_TNUMBER)
            throw std::invalid_argument(
                std::format("{} must be a number", name)
            );
        return lua_tonumber(L, idx);
    }

    bool boolOption(lua_State* L, int idx, const char* name) {
        if (lua_type(L, idx) != LUA_TBOOLEAN)
            throw std::invalid_argument(
                std::format("{} must be a boolean", name)
            );
        return lua_toboolean(L, idx);
    }

    Vec3 vectorOption(lua_State* L, int idx, const char* name) {
        if (lua_type(L, idx) != LUA_TVECTOR)
            throw std::invalid_argument(
                std::format("{} must be a vector", name)
            );
        const float* v = lua_tovector(L, idx);
        return {v[0], v[1], v[2]};
    }

    // 모르는 키는 오류. 값 검사는 호출한 쪽
    template <typename F>
    void eachOption(lua_State* L, int tableIdx, F handle) {
        luaL_checktype(L, tableIdx, LUA_TTABLE);
        lua_pushnil(L);
        while (lua_next(L, tableIdx) != 0) {
            if (lua_type(L, -2) != LUA_TSTRING)
                throw std::invalid_argument("option names must be strings");
            std::string_view key = lua_tostring(L, -2);
            handle(key, lua_gettop(L));
            lua_pop(L, 1);
        }
    }

    [[noreturn]] void unknownOption(std::string_view key) {
        throw std::invalid_argument(std::format("unknown option '{}'", key));
    }

    // 한 번에 둘 다 줄 때만 비교. 따로 바꾸는 경우의 순서는 호출한 쪽 몫
    void checkGainOrder(std::optional<float> lo, std::optional<float> hi) {
        if (lo && hi && *lo > *hi)
            throw std::invalid_argument("MinGain must not exceed MaxGain");
    }

    std::size_t loadMaxBytes(lua_State* L, int idx) {
        std::size_t out = kDefaultMaxSoundBytes;
        if (lua_isnoneornil(L, idx))
            return out;
        eachOption(L, idx, [&](std::string_view key, int value) {
            if (key != "MaxBytes")
                unknownOption(key);
            double v = numberOption(L, value, "MaxBytes");
            if (!(v >= 1 && v == std::floor(v) &&
                  v <= static_cast<double>(kMaxSoundBytes)))
                throw std::invalid_argument(
                    std::format(
                        "MaxBytes must be an integer between 1 and {}",
                        kMaxSoundBytes
                    )
                );
            out = static_cast<std::size_t>(v);
        });
        return out;
    }

    PlayOptions playOptions(lua_State* L, int idx) {
        PlayOptions out;
        if (lua_isnoneornil(L, idx))
            return out;
        eachOption(L, idx, [&](std::string_view key, int value) {
            if (key == "Volume")
                out.volume = checkVolume(numberOption(L, value, "Volume"));
            else if (key == "Speed")
                out.speed = checkSpeed(numberOption(L, value, "Speed"));
            else if (key == "Loop")
                out.loop = boolOption(L, value, "Loop");
            else if (key == "MinGain")
                out.minGain = checkGainLimit(
                    numberOption(L, value, "MinGain"), "MinGain"
                );
            else if (key == "MaxGain")
                out.maxGain = checkGainLimit(
                    numberOption(L, value, "MaxGain"), "MaxGain"
                );
            else if (key == "Position")
                out.position = vectorOption(L, value, "Position");
            else
                unknownOption(key);
        });
        checkGainOrder(out.minGain, out.maxGain);
        return out;
    }

    VoiceUpdate voiceUpdate(lua_State* L, int idx) {
        VoiceUpdate out;
        eachOption(L, idx, [&](std::string_view key, int value) {
            if (key == "Volume")
                out.volume = checkVolume(numberOption(L, value, "Volume"));
            else if (key == "Speed")
                out.speed = checkSpeed(numberOption(L, value, "Speed"));
            else if (key == "Loop")
                out.loop = boolOption(L, value, "Loop");
            else if (key == "MinGain")
                out.minGain = checkGainLimit(
                    numberOption(L, value, "MinGain"), "MinGain"
                );
            else if (key == "MaxGain")
                out.maxGain = checkGainLimit(
                    numberOption(L, value, "MaxGain"), "MaxGain"
                );
            else if (key == "Position") {
                if (lua_type(L, value) == LUA_TBOOLEAN &&
                    !lua_toboolean(L, value))
                    out.position = std::optional<Vec3>{};
                else
                    out.position = vectorOption(L, value, "Position");
            } else
                unknownOption(key);
        });
        checkGainOrder(out.minGain, out.maxGain);
        return out;
    }

    int pushFailure(lua_State* L, const std::string& reason) {
        lua_pushnil(L);
        lua_pushlstring(L, reason.data(), reason.size());
        return 2;
    }
}

AudioObject::AudioObject(AudioBackend& impl)
    : Audio(impl) {
    masterVolume.bindGet([this](const float&) { return audio.masterVolume(); });
    masterVolume.bindSet([this](const float&, const float& req) {
        audio.setMasterVolume(checkVolume(req));
        return audio.masterVolume();
    });
    availableProp.bindGet([this](const bool&) { return audio.available(); });

    constexpr Capability kCap = Capability::eAudio;

    regInfo.name = "Audio";
    regInfo.instance = this;

    regInfo.methods = {
        funcRegInfo{"Load", kCap, lLoad},
        funcRegInfo{"Unload", kCap, lUnload},
        funcRegInfo{"GetSoundInfo", kCap, lGetSoundInfo},
        funcRegInfo{"Play", kCap, lPlay},
        funcRegInfo{"Stop", kCap, lStop},
        funcRegInfo{"Pause", kCap, lPause},
        funcRegInfo{"Resume", kCap, lResume},
        funcRegInfo{"IsPlaying", kCap, lIsPlaying},
        funcRegInfo{"SetVoice", kCap, lSetVoice},
        funcRegInfo{"SetListener", kCap, lSetListener},
    };

    regInfo.properties = {
        prop<float>{"MasterVolume", kCap, kCap, &masterVolume},
        prop<bool>{"Available", kCap, kCap, &availableProp, true},
    };

    regInfo.events = {
        eventProp{"Ended", kCap, &endedEvent},
    };
}

int AudioObject::lLoad(lua_State* L) {
    AudioObject& obj = self(L);
    std::string_view bytes = checkBytes(L, 2);
    std::size_t maxBytes = loadMaxBytes(L, 3);
    if (!obj.audio.available())
        return pushFailure(L, obj.audio.unavailableReason());
    auto id = obj.audio.load(bytes, maxBytes);
    if (!id)
        return pushFailure(L, id.error());
    lua_pushinteger(L, *id);
    return 1;
}

int AudioObject::lUnload(lua_State* L) {
    AudioObject& obj = self(L);
    lua_pushboolean(
        L, obj.audio.unload(static_cast<SoundId>(luaL_checkinteger(L, 2)))
    );
    return 1;
}

int AudioObject::lGetSoundInfo(lua_State* L) {
    AudioObject& obj = self(L);
    auto info =
        obj.audio.soundInfo(static_cast<SoundId>(luaL_checkinteger(L, 2)));
    if (!info) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, 0, 3);
    lua_pushnumber(L, info->duration);
    lua_setfield(L, -2, "Duration");
    lua_pushinteger(L, info->channels);
    lua_setfield(L, -2, "Channels");
    lua_pushinteger(L, info->sampleRate);
    lua_setfield(L, -2, "SampleRate");
    return 1;
}

int AudioObject::lPlay(lua_State* L) {
    AudioObject& obj = self(L);
    SoundId sound = static_cast<SoundId>(luaL_checkinteger(L, 2));
    PlayOptions options = playOptions(L, 3);
    if (!obj.audio.available())
        return pushFailure(L, obj.audio.unavailableReason());
    auto id = obj.audio.play(sound, options);
    if (!id)
        return pushFailure(L, id.error());
    lua_pushinteger(L, *id);
    return 1;
}

int AudioObject::lStop(lua_State* L) {
    AudioObject& obj = self(L);
    lua_pushboolean(
        L, obj.audio.stop(static_cast<VoiceId>(luaL_checkinteger(L, 2)))
    );
    return 1;
}

int AudioObject::lPause(lua_State* L) {
    AudioObject& obj = self(L);
    lua_pushboolean(
        L, obj.audio.pause(static_cast<VoiceId>(luaL_checkinteger(L, 2)))
    );
    return 1;
}

int AudioObject::lResume(lua_State* L) {
    AudioObject& obj = self(L);
    lua_pushboolean(
        L, obj.audio.resume(static_cast<VoiceId>(luaL_checkinteger(L, 2)))
    );
    return 1;
}

int AudioObject::lIsPlaying(lua_State* L) {
    AudioObject& obj = self(L);
    lua_pushboolean(
        L, obj.audio.isPlaying(static_cast<VoiceId>(luaL_checkinteger(L, 2)))
    );
    return 1;
}

int AudioObject::lSetVoice(lua_State* L) {
    AudioObject& obj = self(L);
    VoiceId id = static_cast<VoiceId>(luaL_checkinteger(L, 2));
    VoiceUpdate update = voiceUpdate(L, 3);
    lua_pushboolean(L, obj.audio.update(id, update));
    return 1;
}

int AudioObject::lSetListener(lua_State* L) {
    AudioObject& obj = self(L);
    Listener listener;
    listener.position = checkVec3(L, 2);
    if (!lua_isnoneornil(L, 3))
        listener.forward = checkVec3(L, 3);
    if (!lua_isnoneornil(L, 4))
        listener.up = checkVec3(L, 4);
    obj.audio.setListener(listener);
    return 0;
}
