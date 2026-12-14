module;
#include <lua.h>
#include <lualib.h>

export module luau:library.value;

import std;

export namespace luau::value {
    struct Limits {
        // 오류 메시지 접두어
        std::string_view who;
        int maxDepth = 32;
        std::size_t maxEntries = 65536;
        std::size_t maxBytes = 8 * 1024 * 1024;
    };

    struct Node {
        enum class Kind {
            Nil,
            Boolean,
            Number,
            String,
            Table,
            Buffer,
            Vector
        } kind = Kind::Nil;
        bool boolean = false;
        double number = 0;
        std::array<float, LUA_VECTOR_SIZE> vector{};
        // String, Buffer의 바이트
        std::string string;
        std::vector<Node> keys;
        std::vector<Node> values;
    };

    // 핸들러마다 새 표로 풀어 줌
    struct Message {
        std::shared_ptr<const Node> root;
        // 문자열, buffer 바이트와 항목 수 기반 추정치
        std::size_t bytes = 0;
    };

    // idx의 값을 깊은 복사
    // 허용하지 않는 값, 순환, 한도 초과는 std::invalid_argument
    Message copyValue(lua_State* L, int idx, const Limits& limits);

    // Event::fire가 ADL로 찾음
    void pushArg(lua_State* L, const Message& msg);
}

namespace {
    using luau::value::Node;

    struct CopyState {
        lua_State* L;
        const luau::value::Limits& limits;
        std::size_t entries = 0;
        std::size_t bytes = 0;
        std::vector<const void*> path;
    };

    void addBytes(CopyState& st, std::size_t n) {
        st.bytes += n;
        if (st.bytes > st.limits.maxBytes)
            throw std::invalid_argument(
                std::format("{}: message is too large", st.limits.who)
            );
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
            case LUA_TVECTOR: {
                const float* v = lua_tovector(L, idx);
                node.kind = Node::Kind::Vector;
                std::copy_n(v, LUA_VECTOR_SIZE, node.vector.begin());
                return node;
            }
            case LUA_TSTRING: {
                std::size_t len;
                const char* s = lua_tolstring(L, idx, &len);
                addBytes(st, len);
                node.kind = Node::Kind::String;
                node.string.assign(s, len);
                return node;
            }
            case LUA_TBUFFER: {
                std::size_t len;
                const void* p = lua_tobuffer(L, idx, &len);
                addBytes(st, len);
                node.kind = Node::Kind::Buffer;
                node.string.assign(static_cast<const char*>(p), len);
                return node;
            }
            case LUA_TTABLE:
                break;
            default:
                throw std::invalid_argument(std::format(
                    "{}: cannot send a value of type '{}'",
                    st.limits.who,
                    lua_typename(L, lua_type(L, idx))
                ));
        }

        if (depth >= st.limits.maxDepth)
            throw std::invalid_argument(
                std::format("{}: tables nest too deeply", st.limits.who)
            );

        const void* id = lua_topointer(L, idx);
        if (std::ranges::find(st.path, id) != st.path.end())
            throw std::invalid_argument(
                std::format("{}: cannot send a cyclic table", st.limits.who)
            );
        st.path.push_back(id);

        if (!lua_checkstack(L, 3))
            throw std::runtime_error(
                std::format("{}: stack overflow", st.limits.who)
            );

        node.kind = Node::Kind::Table;
        lua_pushnil(L);
        while (lua_next(L, idx)) {
            if (++st.entries > st.limits.maxEntries)
                throw std::invalid_argument(std::format(
                    "{}: message has too many entries", st.limits.who
                ));

            int kt = lua_type(L, -2);
            if (kt != LUA_TSTRING && kt != LUA_TNUMBER)
                throw std::invalid_argument(std::format(
                    "{}: table keys must be strings or numbers", st.limits.who
                ));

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
            case Node::Kind::Vector:
#if LUA_VECTOR_SIZE == 4
                lua_pushvector(
                    L, node.vector[0], node.vector[1], node.vector[2], node.vector[3]
                );
#else
                lua_pushvector(L, node.vector[0], node.vector[1], node.vector[2]);
#endif
                return;
            case Node::Kind::String:
                lua_pushlstring(L, node.string.data(), node.string.size());
                return;
            case Node::Kind::Buffer: {
                void* p = lua_newbuffer(L, node.string.size());
                std::memcpy(p, node.string.data(), node.string.size());
                return;
            }
            case Node::Kind::Table:
                break;
        }

        luaL_checkstack(L, 3, "message");
        lua_createtable(L, 0, static_cast<int>(node.keys.size()));
        for (std::size_t i = 0; i < node.keys.size(); i++) {
            pushNode(L, node.keys[i]);
            pushNode(L, node.values[i]);
            lua_rawset(L, -3);
        }
    }
}

luau::value::Message luau::value::copyValue(
    lua_State* L,
    int idx,
    const Limits& limits
) {
    CopyState st{L, limits};
    Message msg;
    msg.root = std::make_shared<const Node>(copyAt(st, lua_absindex(L, idx), 0));
    msg.bytes = st.bytes + (st.entries + 1) * sizeof(Node);
    return msg;
}

void luau::value::pushArg(lua_State* L, const Message& msg) {
    if (msg.root)
        pushNode(L, *msg.root);
    else
        lua_pushnil(L);
}
