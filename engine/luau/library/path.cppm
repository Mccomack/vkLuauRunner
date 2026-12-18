module;
#include <lua.h>
#include <lualib.h>

export module luau:library.path;
import :common;
import :library.process;

import std;

export namespace luau::library {
    // 전역 Path. 능력 없이 쓰는 문자열 함수
    void registerPath(lua_State* L);
}

namespace luau::library::pathdetail {
    enum class Prefix { None, App, Data, Unknown, Malformed };

    struct Split {
        Prefix prefix = Prefix::None;
        // 접두어 뒤. 앞 구분자 제거
        std::string_view rest;
    };

#ifdef _WIN32
    constexpr bool kWindows = true;
#else
    constexpr bool kWindows = false;
#endif

    constexpr bool isSeparator(char c) {
        return c == '/' || (kWindows && c == '\\');
    }

    constexpr bool isLetter(char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    }

    // 예: data:/a -> Data, "a". Windows 드라이브 문자는 접두어 아님
    Split splitPrefix(std::string_view p) {
        std::size_t colon = p.find(':');
        if (colon == std::string_view::npos || colon == 0 || !isLetter(p[0]))
            return {Prefix::None, p};
        std::string_view name = p.substr(0, colon);
        bool schemeLike = std::ranges::all_of(name, [](char c) {
            return isLetter(c) || (c >= '0' && c <= '9') || c == '+' ||
                   c == '.' || c == '-';
        });
        if (!schemeLike || (kWindows && name.size() == 1))
            return {Prefix::None, p};

        Prefix prefix = name == "app"    ? Prefix::App
                        : name == "data" ? Prefix::Data
                                         : Prefix::Unknown;
        std::string_view rest = p.substr(colon + 1);
        bool slash = !rest.empty() && isSeparator(rest[0]);
        if (prefix != Prefix::Unknown && !slash)
            return {Prefix::Malformed, p};
        while (!rest.empty() && isSeparator(rest.front()))
            rest.remove_prefix(1);
        return {prefix, rest};
    }

    bool isAbsolute(std::string_view p) {
        if (!kWindows)
            return !p.empty() && p.front() == '/';
        if (p.size() >= 2 && isSeparator(p[0]) && isSeparator(p[1]))
            return true;
        return p.size() >= 3 && isLetter(p[0]) && p[1] == ':' &&
               isSeparator(p[2]);
    }

    // 접두어, "/", "C:/", "//server/share/"처럼 지울 수 없는 앞부분의 길이
    std::size_t rootLength(std::string_view p) {
        Split s = splitPrefix(p);
        if (s.prefix == Prefix::App || s.prefix == Prefix::Data)
            return p.size() - s.rest.size();
        if (!isAbsolute(p))
            return 0;
        if (kWindows && isLetter(p[0]))
            return 3;
        std::size_t n = 0;
        while (n < p.size() && isSeparator(p[n]))
            n++;
        return n;
    }

    std::string withSlashes(std::string s) {
        if (kWindows)
            std::ranges::replace(s, '\\', '/');
        return s;
    }

    std::string_view trimTrailing(std::string_view body) {
        while (!body.empty() && isSeparator(body.back()))
            body.remove_suffix(1);
        return body;
    }

    std::string parent(std::string_view p) {
        std::size_t root = rootLength(p);
        std::string_view body = trimTrailing(p.substr(root));
        std::size_t cut = body.find_last_of(kWindows ? "/\\" : "/");
        if (cut == std::string_view::npos)
            return withSlashes(std::string(p.substr(0, root)));
        return withSlashes(
            std::string(p.substr(0, root)) +
            std::string(trimTrailing(body.substr(0, cut)))
        );
    }

    std::string_view name(std::string_view p) {
        std::string_view body = trimTrailing(p.substr(rootLength(p)));
        std::size_t cut = body.find_last_of(kWindows ? "/\\" : "/");
        return cut == std::string_view::npos ? body : body.substr(cut + 1);
    }

    std::string_view extension(std::string_view p) {
        std::string_view n = name(p);
        std::size_t dot = n.rfind('.');
        if (dot == std::string_view::npos || dot == 0)
            return {};
        return n.substr(dot);
    }

    // . 제거, ..는 앞 조각과 상쇄. 접두어나 절대 루트 위로 가면 clamp일 때
    // 루트에 멈추고 아니면 nullopt. 상대 경로의 남는 ..는 유지
    std::optional<std::string> normalized(std::string_view p, bool clamp) {
        std::size_t root = rootLength(p);
        std::vector<std::string_view> kept;
        std::string_view body = p.substr(root);
        std::size_t i = 0;
        while (i <= body.size()) {
            std::size_t j = i;
            while (j < body.size() && !isSeparator(body[j]))
                j++;
            std::string_view part = body.substr(i, j - i);
            i = j + 1;
            if (part.empty() || part == ".")
                continue;
            if (part == "..") {
                if (!kept.empty() && kept.back() != "..")
                    kept.pop_back();
                else if (root == 0)
                    kept.push_back(part);
                else if (!clamp)
                    return std::nullopt;
                continue;
            }
            kept.push_back(part);
        }
        std::string out(p.substr(0, root));
        for (std::size_t k = 0; k < kept.size(); ++k) {
            if (k > 0)
                out += '/';
            out += kept[k];
        }
        return withSlashes(std::move(out));
    }

    std::string normalized(std::string_view p) {
        return *normalized(p, true);
    }

    // 첫 조각이 기준. 뒤 조각은 기준을 바꾸거나 그 루트 위로 못 감
    // 어기면 std::invalid_argument
    std::string join(std::span<const std::string_view> parts) {
        std::string out;
        std::string_view base;
        int index = 0;
        for (std::string_view part : parts) {
            ++index;
            if (part.empty())
                continue;
            if (out.empty()) {
                out = base = part;
                continue;
            }
            Prefix prefix = splitPrefix(part).prefix;
            if (isAbsolute(part) || prefix == Prefix::App ||
                prefix == Prefix::Data || prefix == Prefix::Malformed)
                throw std::invalid_argument(std::format(
                    "Path.Join: argument #{} '{}' is absolute or prefixed. "
                    "use Path.Resolve to replace the base",
                    index,
                    part
                ));
            if (!isSeparator(out.back()))
                out += '/';
            out += part;
        }
        std::optional<std::string> joined = normalized(out, false);
        if (!joined)
            throw std::invalid_argument(std::format(
                "Path.Join: '..' goes above the root of '{}'", base
            ));
        if (joined->empty() && !out.empty())
            return ".";
        return std::move(*joined);
    }

    // 상대 경로만 Process.Cwd 기준으로. 현재 폴더를 모르면 std::runtime_error
    std::string resolve(std::string_view p) {
        Prefix prefix = splitPrefix(p).prefix;
        if (isAbsolute(p) || prefix == Prefix::App || prefix == Prefix::Data)
            return std::string(p);
        std::optional<std::string> cwd = currentDirectory();
        if (!cwd)
            throw std::runtime_error("Path.Resolve: current directory unknown");
        return normalized(*cwd + "/" + std::string(p));
    }
}

namespace {
    namespace pd = luau::library::pathdetail;

    std::string_view stringAt(lua_State* L, int idx, const char* fn) {
        if (lua_type(L, idx) != LUA_TSTRING)
            throw std::invalid_argument(
                std::format("Path.{}: argument #{} must be a string", fn, idx)
            );
        std::size_t len;
        const char* s = lua_tolstring(L, idx, &len);
        return {s, len};
    }

    void push(lua_State* L, std::string_view s) {
        // 빈 string_view의 data()는 nullptr일 수 있음
        lua_pushlstring(L, s.empty() ? "" : s.data(), s.size());
    }

    int lJoin(lua_State* L) {
        int n = lua_gettop(L);
        if (n == 0)
            throw std::invalid_argument("Path.Join: needs at least one path");
        std::vector<std::string_view> parts;
        for (int i = 1; i <= n; ++i)
            parts.push_back(stringAt(L, i, "Join"));
        push(L, pd::join(parts));
        return 1;
    }

    int lParent(lua_State* L) {
        push(L, pd::parent(stringAt(L, 1, "Parent")));
        return 1;
    }

    int lName(lua_State* L) {
        push(L, pd::name(stringAt(L, 1, "Name")));
        return 1;
    }

    int lExtension(lua_State* L) {
        push(L, pd::extension(stringAt(L, 1, "Extension")));
        return 1;
    }

    int lIsAbsolute(lua_State* L) {
        lua_pushboolean(L, pd::isAbsolute(stringAt(L, 1, "IsAbsolute")));
        return 1;
    }

    int lResolve(lua_State* L) {
        push(L, pd::resolve(stringAt(L, 1, "Resolve")));
        return 1;
    }
}

void luau::library::registerPath(lua_State* L) {
    static constexpr std::pair<const char*, lua_CFunction> kFunctions[] = {
        {"Join", lJoin},
        {"Parent", lParent},
        {"Name", lName},
        {"Extension", lExtension},
        {"IsAbsolute", lIsAbsolute},
        {"Resolve", lResolve},
    };
    lua_createtable(L, 0, static_cast<int>(std::size(kFunctions)));
    for (const auto& [name, fn] : kFunctions) {
        lua_pushcfunction(L, fn, name);
        lua_setfield(L, -2, name);
    }
    lua_setreadonly(L, -1, true);
    lua_setglobal(L, "Path");
}
