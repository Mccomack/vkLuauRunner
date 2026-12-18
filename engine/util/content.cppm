module;
#include <SDL3/SDL.h>
#include <nlohmann/json.hpp>

export module content;
import fsio;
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
        // [a-z0-9.-]. 앱 데이터 폴더 이름
        std::optional<std::string> id;
    };

    // 형식 오류 시 std::runtime_error
    Manifest parseManifest(std::string_view json);

    // 없거나 틀리면 std::runtime_error
    Manifest loadManifest(const VFS& vfs);

    bool isValidId(std::string_view id);

    // appData/apps/<id>/data. id 없으면 nullopt
    std::optional<fs::path> dataDir(
        const Manifest& manifest,
        const fs::path& appData = os::appPath
    );

    // 콘텐츠 루트 기준으로 숨길 경로. 루트가 appData를 품을 때만 채움
    // (디버그 빌드나 --content 없는 기본 루트)
    struct Hidden {
        // VFS, require: 다른 앱의 데이터
        std::vector<std::string> fromVfs;
        // Fs.App: 위에 더해 설정 파일과 로그
        std::vector<std::string> fromApp;
    };

    Hidden hiddenInContent(
        const fs::path& root,
        const fs::path& appData = os::appPath
    );

    // dataDir 옆. data/ 밖이라 Fs.Data로 닿지 않음
    fs::path ownerFile(const std::string& id, const fs::path& appData);

    // 다른 콘텐츠 루트가 이미 차지한 id
    struct ClaimRefused {
        // 스크립트용. 경로 없음
        std::string message;
        // 로그용. 기록된 루트와 owner.json 경로
        std::string detail;
    };

    // 처음 쓰면 contentRoot를 owner.json에 기록. 기록된 루트가 아직 app.json을
    // 가진 다른 폴더면 거절, 사라졌거나 기록이 깨졌으면 넘겨받음
    std::optional<ClaimRefused> claimData(
        const std::string& id,
        const fs::path& contentRoot,
        const fs::path& appData = os::appPath
    );

    std::optional<fs::path> contentFromArgs(std::span<const std::string_view> args);

    struct Sources {
        std::optional<fs::path> cli;
        std::optional<fs::path> env;
        std::optional<fs::path> bundled;
        fs::path fallback;
    };

    // cli, env 폴더 없으면 std::runtime_error
    fs::path locate(const Sources& sources);

    struct Launch {
        fs::path root;
        // 프로그램 이름 제외
        std::vector<std::string> args;
    };

    // 시작 때 한 번. 안 부르면 root()는 os::appPath
    Launch init(int argc, char** argv);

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

        if (j.contains("id")) {
            if (!j.at("id").is_string())
                throw std::runtime_error("app.json: \"id\" must be a string");
            m.id = j.at("id").get<std::string>();
        }
    } catch (const nlohmann::json::exception& e) {
        throw std::runtime_error(std::string("app.json has a wrong value type: ") + e.what());
    }

    if (m.main.empty())
        throw std::runtime_error("app.json: \"main\" must not be empty");

    if (m.id && !isValidId(*m.id))
        throw std::runtime_error(
            "app.json: \"id\" must use only a-z, 0-9, '.' and '-', must not "
            "start or end with '.', and must not be a reserved name"
        );

    return m;
}

bool content::isValidId(std::string_view id) {
    if (id.empty() || id.front() == '.' || id.back() == '.')
        return false;
    for (char c : id)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' ||
              c == '-'))
            return false;
    return !fsio::isWindowsReservedName(id);
}

fs::path content::ownerFile(const std::string& id, const fs::path& appData) {
    return appData / "apps" / id / "owner.json";
}

namespace {
    std::string utf8(const fs::path& p) {
        std::u8string u = p.generic_u8string();
        return std::string(u.begin(), u.end());
    }

    std::optional<fs::path> recordedRoot(const fs::path& owner) {
        std::ifstream in(owner, std::ios::binary);
        if (!in)
            return std::nullopt;
        try {
            nlohmann::json j = nlohmann::json::parse(in);
            if (!j.is_object() || !j.contains("root") || !j["root"].is_string())
                return std::nullopt;
            std::string root = j["root"].get<std::string>();
            if (root.empty())
                return std::nullopt;
            return fs::path(std::u8string(root.begin(), root.end()));
        } catch (const nlohmann::json::exception&) {
            return std::nullopt;
        }
    }

    bool isLiveContent(const fs::path& root) {
        std::error_code ec;
        return fs::is_directory(root, ec) &&
               fs::is_regular_file(root / content::kManifestName, ec);
    }
}

std::optional<content::ClaimRefused> content::claimData(
    const std::string& id,
    const fs::path& contentRoot,
    const fs::path& appData
) {
    std::error_code ec;
    fs::path root = fs::weakly_canonical(contentRoot, ec);
    if (ec)
        root = fs::absolute(contentRoot, ec).lexically_normal();
    const fs::path owner = ownerFile(id, appData);

    if (auto recorded = recordedRoot(owner)) {
        fs::path recordedCanon = fs::weakly_canonical(*recorded, ec);
        if (ec)
            recordedCanon = recorded->lexically_normal();
        if (recordedCanon == root)
            return std::nullopt;
        if (isLiveContent(recordedCanon))
            return ClaimRefused{
                std::format("id '{}' is owned by another app", id),
                std::format(
                    "id '{}' is owned by {}; remove {} to take it over",
                    id,
                    utf8(recordedCanon),
                    utf8(owner)
                )
            };
    }

    nlohmann::json j = {{"root", utf8(root)}};
    fsio::Place place{
        owner.parent_path(), {"owner.json"}, true, true, "owner.json"
    };
    auto written = fsio::write(place, j.dump());
    if (!written)
        throw std::runtime_error(std::format(
            "cannot record the owner of id '{}': {}",
            id,
            written.error().message
        ));
    return std::nullopt;
}

content::Hidden content::hiddenInContent(
    const fs::path& root,
    const fs::path& appData
) {
    std::error_code ec;
    fs::path canonRoot = fs::weakly_canonical(root, ec);
    if (ec)
        return {};
    fs::path canonData = fs::weakly_canonical(appData, ec);
    if (ec)
        return {};
    fs::path base = canonData.lexically_relative(canonRoot);
    if (base.empty() || *base.begin() == "..")
        return {};

    auto under = [&](std::string_view name) {
        std::u8string u = (base / name).lexically_normal().generic_u8string();
        return std::string(u.begin(), u.end());
    };
    Hidden h;
    h.fromVfs = {under("apps")};
    h.fromApp = {under("apps"), under("config.json"), under("logs")};
    return h;
}

std::optional<fs::path> content::dataDir(
    const Manifest& manifest,
    const fs::path& appData
) {
    if (!manifest.id)
        return std::nullopt;
    return appData / "apps" / *manifest.id / "data";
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

content::Launch content::init(int argc, char** argv) {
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

    Launch launch{
        locate(s), std::vector<std::string>(args.begin(), args.end())
    };
    gRoot = launch.root;
    gArgs = launch.args;
    gInitialized = true;
    return launch;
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
