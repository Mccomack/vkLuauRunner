module;
#include <lua.h>
#include <lualib.h>

export module luau:library.ipc;
import :common;
import :object.event;
import :object.registry;
import :library.value;
import property;

import std;

export namespace luau::ipc {
    inline constexpr std::size_t kMaxNameLength = 128;
    inline constexpr std::size_t kMaxChannels = 256;
    inline constexpr int kMaxDepth = 32;
    inline constexpr std::size_t kMaxEntries = 65536;
    inline constexpr std::size_t kMaxBytes = 8 * 1024 * 1024;
    inline constexpr Capability kCap = Capability::eNone;

    inline constexpr value::Limits kLimits{
        .who = "Ipc",
        .maxDepth = kMaxDepth,
        .maxEntries = kMaxEntries,
        .maxBytes = kMaxBytes,
    };

    // 전역 Ipc. State마다 채널 묶음
    void registerIpc(lua_State* L);

    std::size_t channelCount(lua_State* main);
}

namespace {
    class Channel {
       private:
        lua_State* owner;
        Property<std::string> name;
        luau::Event message;
        luau::objRegInfo regInfo;

        static int lSend(lua_State* L) {
            auto& self = *static_cast<Channel*>(
                luau::checkObjectInstance(L, 1, "Channel")
            );
            luau::value::Message msg =
                luau::value::copyValue(L, 2, luau::ipc::kLimits);
            self.message.fire(std::move(msg));
            return 0;
        }

       public:
        Channel(lua_State* main, std::string channelName)
            : owner(main),
              message(luau::schedulerOf(main)) {
            name = std::move(channelName);

            regInfo.name = "Channel";
            regInfo.instance = this;
            regInfo.methods = {
                luau::funcRegInfo{"Send", luau::ipc::kCap, lSend},
            };
            regInfo.properties = {
                luau::prop<std::string>{
                    "Name",
                    luau::Capability::eNone,
                    luau::ipc::kCap,
                    &name,
                    true
                },
            };
            regInfo.events = {
                luau::eventProp{"Message", luau::ipc::kCap, &message},
            };
        }

        Channel(const Channel&) = delete;
        Channel& operator=(const Channel&) = delete;

        lua_State* main() const { return owner; }
        const luau::objRegInfo& info() const { return regInfo; }
    };

    using ChannelMap =
        std::map<std::pair<lua_State*, std::string>, std::unique_ptr<Channel>>;

    // 키는 (메인 State, 이름). 항목의 Channel은 그 State 스레드에서만 사용
    std::mutex channelsMutex;

    ChannelMap& channels() {
        static ChannelMap m;
        return m;
    }

    std::size_t countLocked(lua_State* main) {
        return static_cast<std::size_t>(std::ranges::count_if(
            channels(), [&](const auto& e) { return e.first.first == main; }
        ));
    }

    void closeChannelsOf(lua_State* main) {
        std::vector<std::unique_ptr<Channel>> dropped;
        std::scoped_lock lock(channelsMutex);
        std::erase_if(channels(), [&](auto& e) {
            if (e.first.first != main)
                return false;
            dropped.push_back(std::move(e.second));
            return true;
        });
    }

    int lChannel(lua_State* L) {
        if (lua_type(L, 1) != LUA_TSTRING)
            throw std::invalid_argument("Ipc.Channel: name must be a string");
        std::size_t len;
        const char* raw = lua_tolstring(L, 1, &len);
        if (len == 0 || len > luau::ipc::kMaxNameLength)
            throw std::invalid_argument(std::format(
                "Ipc.Channel: name must be 1 to {} bytes",
                luau::ipc::kMaxNameLength
            ));

        lua_State* main = lua_mainthread(L);
        auto key = std::make_pair(main, std::string(raw, len));
        const luau::objRegInfo* info;
        {
            std::scoped_lock lock(channelsMutex);
            auto& all = channels();
            auto it = all.find(key);
            if (it == all.end()) {
                if (countLocked(main) >= luau::ipc::kMaxChannels)
                    throw std::runtime_error("Ipc.Channel: too many channels");
                it = all.emplace(
                            key, std::make_unique<Channel>(main, key.second)
                )
                         .first;
            }
            info = &it->second->info();
        }

        luau::pushObject(L, *info);
        return 1;
    }
}

std::size_t luau::ipc::channelCount(lua_State* main) {
    std::scoped_lock lock(channelsMutex);
    return countLocked(main);
}

void luau::ipc::registerIpc(lua_State* L) {
    static const int key = 0;
    [[maybe_unused]] static const bool hooked = [] {
        luau::addStateCloseHook(&key, closeChannelsOf, true);
        return true;
    }();

    static constexpr funcRegInfo kMethods[] = {
        {"Channel", kCap, lChannel},
    };
    luau::registerLibrary(L, libRegInfo{"Ipc", kMethods});
}
