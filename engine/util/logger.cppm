module;
#include <cstdlib>

export module logger;
import osinfo;
import projinfo;

import std;

namespace fs = std::filesystem;
namespace ch = std::chrono;

export class Logger {
    static fs::path& getPath();
    static std::string& getFileName();
    static std::ofstream& getFile();

    static std::string getCurrentTime();
    static void write(std::string_view log);
    static std::mutex& getMutex();
    static void emit(
        std::string_view log,
        std::optional<std::string_view> logLevel,
        const std::source_location& loc,
        bool console
    );

    template <typename... Args>
    struct FormatLoc {
        std::format_string<Args...> fmt;
        std::source_location loc;

        template <typename T>
            requires std::convertible_to<const T&, std::string_view>
        consteval FormatLoc(
            const T& s,
            std::source_location l = std::source_location::current()
        )
            : fmt(s),
              loc(l) {}
    };

   public:
    Logger() = delete;

    enum class Level { Trace, Debug, Error };

    static std::string shortPath(const char* file);
    static std::string format(
        std::string_view log,
        std::optional<std::string_view> logLevel,
        const std::source_location& loc
    );

    static void Log(
        std::string_view log,
        std::source_location loc = std::source_location::current()
    );
    static void Log(
        std::string_view log,
        std::string_view logLevel,
        std::source_location loc = std::source_location::current()
    );

    static void Debug(
        std::string_view log,
        std::source_location loc = std::source_location::current()
    );

    static bool traceEnabled();

    static void Log(
        Level level,
        std::string_view log,
        std::source_location loc = std::source_location::current()
    );

    template <typename... Args>
    static void Logf(
        Level level,
        FormatLoc<std::type_identity_t<Args>...> f,
        Args&&... args
    ) {
        if (level == Level::Trace && !traceEnabled())
            return;

        std::string s = std::format(f.fmt, std::forward<Args>(args)...);
        Log(level, std::string_view(s), f.loc);
    }

    template <typename... Args>
    static void Logf(
        FormatLoc<std::type_identity_t<Args>...> f,
        Args&&... args
    ) {
        std::string s = std::format(f.fmt, std::forward<Args>(args)...);
        Log(std::string_view(s), f.loc);
    }

    template <typename... Args>
    static void Debugf(
        FormatLoc<std::type_identity_t<Args>...> f,
        Args&&... args
    ) {
        std::string s = std::format(f.fmt, std::forward<Args>(args)...);
        Debug(std::string_view(s), f.loc);
    }
};

std::stringstream getFormattedDate(ch::system_clock::time_point now) {
    auto time = ch::system_clock::to_time_t(now);

    std::stringstream ss;
    ss << std::put_time(std::gmtime(&time), "%Y-%m-%d");

    return ss;
}

std::stringstream getFormattedTime(ch::system_clock::time_point now) {
    auto time = ch::system_clock::to_time_t(now);

    std::stringstream ss;
    ss << std::put_time(std::gmtime(&time), "%H:%M:%S");

    return ss;
}

std::stringstream getFormattedTimeMicrosecond(
    ch::system_clock::time_point now
) {
    auto us =
        ch::duration_cast<ch::microseconds>(now.time_since_epoch()) % 1000000;

    std::stringstream ss;
    ss << std::setfill('0') << std::setw(6) << us.count();

    return ss;
}

fs::path& Logger::getPath() {
    static fs::path path = os::appPath / "logs";

    if (!fs::exists(path))
        fs::create_directory(path);

    return path;
}

std::string& Logger::getFileName() {
    std::string buildType = project::isDebugBuild ? "Debug" : "Release";
    auto now = ch::system_clock::now();

    static std::string fileName = std::format(
        "{}_{}T{}Z_{}.log",
        project::name,
        getFormattedDate(now).str(),
        getFormattedTime(now).str(),
        buildType
    );

    return fileName;
}

std::ofstream& Logger::getFile() {
    static std::ofstream file(getPath() / getFileName(), std::ios::app);

    return file;
}

std::string Logger::getCurrentTime() {
    auto now = ch::system_clock::now();
    return std::format(
        "{}T{}.{}Z",
        getFormattedDate(now).str(),
        getFormattedTime(now).str(),
        getFormattedTimeMicrosecond(now).str()
    );
}

std::string Logger::shortPath(const char* file) {
    std::string path = file ? file : "?";
    std::ranges::replace(path, '\\', '/');  // Windows source_location

    for (std::string_view root : {"/engine/", "/platform/", "/test/"}) {
        if (auto pos = path.rfind(root); pos != std::string::npos)
            return path.substr(pos + root.size());
    }

    if (auto pos = path.find_last_of('/'); pos != std::string::npos)
        return path.substr(pos + 1);

    return path;
}

std::string Logger::format(
    std::string_view log,
    std::optional<std::string_view> logLevel,
    const std::source_location& loc
) {
    std::string LogLevel =
        logLevel.has_value() ? std::format(" {}", *logLevel) : "";

    return std::format(
        "{}{} [{}:{}]: {}\n",
        getCurrentTime(),
        LogLevel,
        shortPath(loc.file_name()),
        loc.line(),
        log
    );
}

void Logger::write(std::string_view log) {
    getFile() << log;
    getFile().flush();
}

std::mutex& Logger::getMutex() {
    static std::mutex mutex;

    return mutex;
}

// 포맷부터 출력까지 잠금 (줄 섞임 방지)
void Logger::emit(
    std::string_view log,
    std::optional<std::string_view> logLevel,
    const std::source_location& loc,
    bool console
) {
    std::scoped_lock lock(getMutex());

    std::string formattedStr = format(log, logLevel, loc);
    write(formattedStr);

    if (console)
        std::cout << formattedStr;
}

void Logger::Log(std::string_view log, std::source_location loc) {
    emit(log, std::nullopt, loc, true);
}

void Logger::Log(
    std::string_view log,
    std::string_view logLevel,
    std::source_location loc
) {
    emit(log, logLevel, loc, true);
}

void Logger::Debug(std::string_view log, std::source_location loc) {
#ifdef NDEBUG
    return;
#endif

    Log(log, "DEBUG", loc);
}

void Logger::Log(Level level, std::string_view log, std::source_location loc) {
    switch (level) {
        case Level::Trace:
            if (traceEnabled())
                emit(log, "TRACE", loc, false);
            break;
        case Level::Debug:
            Debug(log, loc);
            break;
        case Level::Error:
            Log(log, "Error", loc);
            break;
    }
}

bool Logger::traceEnabled() {
    static const bool value = [] {
        if constexpr (!project::isDebugBuild)
            return false;

        const char* env = std::getenv("VKLR_TRACE");

        return env && std::atoi(env) >= 1;
    }();

    return value;
}
