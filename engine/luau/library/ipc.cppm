module;
#include <lua.h>
#include <lualib.h>

export module luau:library.ipc;
import :common;
import :object.event;
import :object.registry;
import property;

import std;

export namespace luau::ipc {
    inline constexpr std::size_t kMaxNameLength = 128;
    inline constexpr std::size_t kMaxChannels = 256;
    inline constexpr int kMaxDepth = 32;
    inline constexpr std::size_t kMaxEntries = 65536;
    inline constexpr std::size_t kMaxBytes = 8 * 1024 * 1024;
    inline constexpr SecurityType kLevel = SecurityType::eDefault;

    struct Node {
        enum class Kind { Nil, Boolean, Number, String, Table } kind = Kind::Nil;
        bool boolean = false;
        double number = 0;
        std::string string;
        std::vector<Node> keys;
        std::vector<Node> values;
    };

    // 핸들러마다 새 표로 풀어 줌
    struct Message {
        std::shared_ptr<const Node> root;
    };

    // idx의 값을 깊은 복사. 허용하지 않는 값, 순환, 한도 초과는 std::invalid_argument
    Message copyValue(lua_State* L, int idx);

    // Event::fire가 ADL로 찾음
    void pushArg(lua_State* L, const Message& msg);

    // 전역 Ipc. State마다 채널 묶음
    void registerIpc(lua_State* L);

    std::size_t channelCount(lua_State* main);
}

namespace {
    using luau::ipc::Node;

    struct CopyState {
        lua_State* L;
        std::size_t entries = 0;
        std::size_t bytes = 0;
        std::vector<const void*> path;
    };

    void addBytes(CopyState& st, std::size_t n) {
        st.bytes += n;
        if (st.bytes > luau::ipc::kMaxBytes)
            throw std::invalid_argument("Ipc: message is too large");
    }

    Node copyAt(CopyState& st, int idx, int depth) {
        lua_State* L = st.L;
        Node node;

        switch (lua_type(L, idx)) {
            case LUA_TNIL:
            case LUA_TNONE:
                return node;
            case LUA_TBOOLEAN:
                node.kind = Node::Kind::Boolean;
                node.boolean = lua_toboolean(L, idx) != 0;
                return node;
            case LUA_TNUMBER:
                node.kind = Node::Kind::Number;
                node.number = lua_tonumber(L, idx);
                return node;
            case LUA_TSTRING: {
                std::size_t len;
                const char* s = lua_tolstring(L, idx, &len);
                addBytes(st, len);
                node.kind = Node::Kind::String;
                node.string.assign(s, len);
                return node;
            }
            case LUA_TTABLE:
                break;
            default:
                throw std::invalid_argument(std::format(
                    "Ipc: cannot send a value of type '{}'",
                    lua_typename(L, lua_type(L, idx))
                ));
        }

        if (depth >= luau::ipc::kMaxDepth)
            throw std::invalid_argument("Ipc: tables nest too deeply");

        const void* id = lua_topointer(L, idx);
        if (std::ranges::find(st.path, id) != st.path.end())
            throw std::invalid_argument("Ipc: cannot send a cyclic table");
        st.path.push_back(id);

        if (!lua_checkstack(L, 3))
            throw std::runtime_error("Ipc: stack overflow");

        node.kind = Node::Kind::Table;
        lua_pushnil(L);
        while (lua_next(L, idx)) {
            if (++st.entries > luau::ipc::kMaxEntries)
                throw std::invalid_argument("Ipc: message has too many entries");

            int kt = lua_type(L, -2);
            if (kt != LUA_TSTRING && kt != LUA_TNUMBER)
                throw std::invalid_argument(
                    "Ipc: table keys must be strings or numbers"
                );

            int top = lua_gettop(L);
            node.keys.push_back(copyAt(st, top - 1, depth + 1));
            node.values.push_back(copyAt(st, top, depth + 1));
            lua_pop(L, 1);
        }

        st.path.pop_back();
        return node;
    }

    void pushNode(lua_State* L, const Node& node) {
        switch (node.kind) {
            case Node::Kind::Nil:
                lua_pushnil(L);
                return;
            case Node::Kind::Boolean:
                lua_pushboolean(L, node.boolean);
                return;
            case Node::Kind::Number:
                lua_pushnumber(L, node.number);
                return;
            case Node::Kind::String:
                lua_pushlstring(L, node.string.data(), node.string.size());
                return;
            case Node::Kind::Table:
                break;
        }

        luaL_checkstack(L, 3, "Ipc message");
        lua_createtable(L, 0, static_cast<int>(node.keys.size()));
        for (std::size_t i = 0; i < node.keys.size(); i++) {
            pushNode(L, node.keys[i]);
            pushNode(L, node.values[i]);
            lua_rawset(L, -3);
        }
    }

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
            luau::ipc::Message msg = luau::ipc::copyValue(L, 2);
            self.message.fire(std::move(msg));
            return 0;
        }

       public:
        Channel(lua_State* main, std::string channelName)
            : owner(main) {
            name = std::move(channelName);

            regInfo.name = "Channel";
            regInfo.instance = this;
            regInfo.methods = {
                luau::funcRegInfo{"Send", luau::ipc::kLevel, lSend},
            };
            regInfo.properties = {
                luau::prop<std::string>{
                    "Name", luau::SecurityType::eNone, luau::ipc::kLevel, &name, true
                },
            };
            regInfo.events = {
                luau::eventProp{"Message", luau::ipc::kLevel, &message},
            };
        }

        Channel(const Channel&) = delete;
        Channel& operator=(const Channel&) = delete;

        lua_State* main() const { return owner; }
        const luau::objRegInfo& info() const { return regInfo; }
    };

    // 메인 스레드에서만 접근. 키는 (메인 State, 이름)
    std::map<std::pair<lua_State*, std::string>, std::unique_ptr<Channel>>&
    channels() {
        static std::map<std::pair<lua_State*, std::string>, std::unique_ptr<Channel>>
            m;
        return m;
    }

    void closeChannelsOf(lua_State* main) {
        std::erase_if(channels(), [&](const auto& e) {
            return e.first.first == main;
        });
    }

    // luaL_error 금지: std::string 소멸자가 건너뛰어짐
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
        auto& all = channels();
        auto it = all.find(key);
        if (it == all.end()) {
            if (luau::ipc::channelCount(main) >= luau::ipc::kMaxChannels)
                throw std::runtime_error("Ipc.Channel: too many channels");
            it = all.emplace(key, std::make_unique<Channel>(main, key.second))
                     .first;
        }

        luau::pushObject(L, it->second->info());
        return 1;
    }
}

luau::ipc::Message luau::ipc::copyValue(lua_State* L, int idx) {
    CopyState st{L};
    Message msg;
    msg.root = std::make_shared<const Node>(copyAt(st, lua_absindex(L, idx), 0));
    return msg;
}

void luau::ipc::pushArg(lua_State* L, const Message& msg) {
    if (msg.root)
        pushNode(L, *msg.root);
    else
        lua_pushnil(L);
}

std::size_t luau::ipc::channelCount(lua_State* main) {
    return static_cast<std::size_t>(std::ranges::count_if(
        channels(), [&](const auto& e) { return e.first.first == main; }
    ));
}

void luau::ipc::registerIpc(lua_State* L) {
    static bool hooked = false;
    if (!hooked) {
        hooked = true;
        static const int key = 0;
        luau::addStateCloseHook(&key, closeChannelsOf);
    }

    static constexpr funcRegInfo kMethods[] = {
        {"Channel", kLevel, lChannel},
    };
    luau::registerLibrary(L, libRegInfo{"Ipc", kMethods});
}
