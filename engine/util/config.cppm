module;
#include <nlohmann/json.hpp>

export module Config;
import logger;
import osinfo;

import std;

namespace fs = std::filesystem;

export class Config {
    Config();

    bool loaded;
    const fs::path path;

    nlohmann::json j;

   public:
    explicit Config(fs::path Path);
    ~Config();

    Config(const Config&) = delete;
    Config& operator=(const Config&) = delete;

    static Config& getInstance();

    bool New();

    bool Load();
    bool Save();

    template <typename configType>
    configType Get(std::string_view index) {
        return j[index].get<configType>();
    }

    template <typename configType>
    configType Get(std::string_view index, configType defaultValue) {
        if (!j.contains(index)) {
            this->Set(index, defaultValue);

            return defaultValue;
        }

        try {
            return j[index].get<configType>();
        } catch (const nlohmann::json::exception& e) {
            Logger::Log(
                std::format("config key '{}': {}", index, e.what()), "Warn"
            );
            return defaultValue;
        }
    }

    template <typename configType>
    void Set(std::string_view index, configType value) {
        j[index] = value;
    }
};

Config::Config()
    : loaded(false),
      path(os::appPath / "config.json"),
      j(nullptr) {}

Config::Config(fs::path Path)
    : loaded(false),
      path(Path),
      j(nullptr) {}

Config::~Config() {
    if (loaded) {
        this->Save();
    }
}

Config& Config::getInstance() {
    static Config instance;

    return instance;
}

// create config file if not exists.
bool Config::New() {
    if (fs::exists(path))
        return false;

    std::ofstream file(path, std::ios::out);

    if (!file.is_open()) {
        std::cerr << std::format(
                         "Error opening {}", fs::absolute(path).string()
                     )
                  << std::endl;

        return false;
    }

    file << std::setw(4) << "{\n\t\n}\n" << std::endl;

    file.close();
    return true;
}

bool Config::Load() {
    if (loaded)
        std::cout << "Reloading config" << std::endl;

    std::ifstream file(path, std::ios::in);

    if (!file.is_open()) {
        std::cerr << std::format(
                         "Error opening {}", fs::absolute(path).string()
                     )
                  << std::endl;

        return false;
    }

    auto parsed = nlohmann::json::parse(file, nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object()) {
        Logger::Log(
            std::format(
                "Invalid config {}, using defaults", fs::absolute(path).string()
            ),
            "Error"
        );

        // 깨진 파일을 종료 시 덮어쓰지 않도록 저장 끔
        loaded = false;
        j = nlohmann::json::object();
        return false;
    }

    loaded = true;
    j = std::move(parsed);

    return true;
}

bool Config::Save() {
    if (!loaded)
        return false;

    std::ofstream file(path, std::ios::out);

    if (!file.is_open()) {
        std::cerr << std::format(
                         "Error opening {}", fs::absolute(path).string()
                     )
                  << std::endl;

        return false;
    }

    file << std::setw(4) << j << std::endl;

    file.close();
    return true;
}