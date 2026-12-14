module;
#include <SDL3/SDL.h>
#include <nlohmann/json.hpp>

export module content;
import osinfo;
import vfs;

import std;

namespace fs = std::filesystem;

export namespace content {
    inline constexpr std::string_view kManifestName = "app.json";
    inline constexpr const char* kEnvName = "VKLR_CONTENT";

    struct Manifest {
        std::string name;
        std::string version;
        std::string main;
        std::vector<std::string> permissions;
    };

    // 형식 오류 시 std::runtime_error
    Manifest parseManifest(std::string_view json);

    // 없거나 틀리면 std::runtime_error
    Manifest loadManifest(const VFS& vfs);

    std::optional<fs::path> contentFromArgs(std::span<const std::string_view> args);

    struct Sources {
        std::optional<fs::path> cli;
        std::optional<fs::path> env;
        std::optional<fs::path> bundled;
        fs::path fallback;
    };

    // cli, env 폴더 없으면 std::runtime_error
    fs::path locate(const Sources& sources);

    // 시작 때 한 번. 안 부르면 root()는 os::appPath
    void init(int argc, char** argv);

    void reset();

    const fs::path& root();

    // init에 받은 명령줄 인자 (프로그램 이름 제외)
    const std::vector<std::string>& args();
}

namespace {
    fs::path gRoot;
    bool gInitialized = false;
    std::vector<std::string> gArgs;

    fs::path explicitDir(const fs::path& p) {
        std::error_code ec;
        fs::path abs = fs::absolute(p, ec);
        if (ec || !fs::is_directory(abs, ec))
            throw std::runtime_error(
                "content directory not found: " + p.string()
            );
        return abs;
    }
}

content::Manifest content::parseManifest(std::string_view json) {
    nlohmann::json j;
    try {
        j = nlohmann::json::parse(json);
    } catch (const nlohmann::json::exception& e) {
        throw std::runtime_error(std::string("app.json is not valid JSON: ") + e.what());
    }

    if (!j.is_object())
        throw std::runtime_error("app.json must be a JSON object");

    Manifest m;
    try {
        m.name = j.value("name", std::string{});
        m.version = j.value("version", std::string{});

        if (!j.contains("main"))
            throw std::runtime_error("app.json: \"main\" is required");
        m.main = j.at("main").get<std::string>();

        if (j.contains("permissions")) {
            const nlohmann::json& p = j.at("permissions");
            if (!p.is_array())
                throw std::runtime_error(
                    "app.json: \"permissions\" must be an array of strings"
                );
            for (const nlohmann::json& e : p) {
                if (!e.is_string())
                    throw std::runtime_error(
                        "app.json: \"permissions\" must be an array of strings"
                    );
                m.permissions.push_back(e.get<std::string>());
            }
        }
    } catch (const nlohmann::json::exception& e) {
        throw std::runtime_error(std::string("app.json has a wrong value type: ") + e.what());
    }

    if (m.main.empty())
        throw std::runtime_error("app.json: \"main\" must not be empty");

    return m;
}

content::Manifest content::loadManifest(const VFS& vfs) {
    auto text = vfs.readFile(std::string("/") + std::string(kManifestName));
    if (!text)
        throw std::runtime_error(
            std::string(kManifestName) + " not found in the content root"
        );

    Manifest m = parseManifest(*text);

    if (!vfs.isFile("/" + m.main))
        throw std::runtime_error("main script not found: " + m.main);

    return m;
}

std::optional<fs::path> content::contentFromArgs(
    std::span<const std::string_view> args
) {
    constexpr std::string_view flag = "--content";

    for (std::size_t i = 0; i < args.size(); i++) {
        std::string_view a = args[i];

        if (a == flag) {
            if (i + 1 >= args.size() || args[i + 1].empty())
                throw std::runtime_error("--content needs a directory");
            return fs::path(std::string(args[i + 1]));
        }

        if (a.starts_with("--content=")) {
            std::string_view v = a.substr(flag.size() + 1);
            if (v.empty())
                throw std::runtime_error("--content needs a directory");
            return fs::path(std::string(v));
        }
    }

    return std::nullopt;
}

fs::path content::locate(const Sources& s) {
    if (s.cli)
        return explicitDir(*s.cli);

    if (s.env && !s.env->empty())
        return explicitDir(*s.env);

    if (s.bundled) {
        std::error_code ec;
        if (fs::is_regular_file(*s.bundled / kManifestName, ec))
            return fs::absolute(*s.bundled);
    }

    return s.fallback;
}

void content::init(int argc, char** argv) {
    std::vector<std::string_view> args;
    for (int i = 1; i < argc; i++)
        args.emplace_back(argv[i]);

    Sources s;
    s.cli = contentFromArgs(args);

    if (const char* env = std::getenv(kEnvName))
        s.env = fs::path(env);

    // SDL은 항상 UTF-8: char 경로는 Windows에서 ANSI로 해석
    if (const char* base = SDL_GetBasePath())
        s.bundled = fs::path(reinterpret_cast<const char8_t*>(base));

    s.fallback = os::appPath;

    gRoot = locate(s);
    gArgs.assign(args.begin(), args.end());
    gInitialized = true;
}

void content::reset() {
    gInitialized = false;
    gRoot.clear();
    gArgs.clear();
}

const fs::path& content::root() {
    return gInitialized ? gRoot : os::appPath;
}

const std::vector<std::string>& content::args() {
    return gArgs;
}
