module;
#include <SDL3/SDL.h>

export module luauProcessImpl;
import luau;

import std;

namespace {
    // SDL 전역 환경의 지연 생성과 getenv, setenv 동시 호출 보호
    std::mutex envMutex;

    class SdlChildProcess final : public luau::library::ChildProcess {
       private:
        SDL_Process* proc;
        SDL_IOStream* in;
        SDL_IOStream* out;
        SDL_IOStream* err;

       public:
        SdlChildProcess(SDL_Process* proc, bool stdinPipe)
            : proc(proc),
              in(stdinPipe ? SDL_GetProcessInput(proc) : nullptr),
              out(SDL_GetProcessOutput(proc)),
              err(static_cast<SDL_IOStream*>(SDL_GetPointerProperty(
                  SDL_GetProcessProperties(proc),
                  SDL_PROP_PROCESS_STDERR_POINTER,
                  nullptr
              ))) {}

        SdlChildProcess(const SdlChildProcess&) = delete;
        SdlChildProcess& operator=(const SdlChildProcess&) = delete;

        ~SdlChildProcess() override { SDL_DestroyProcess(proc); }

        std::int64_t pid() const override {
            return SDL_GetNumberProperty(
                SDL_GetProcessProperties(proc), SDL_PROP_PROCESS_PID_NUMBER, 0
            );
        }

        std::optional<std::size_t>
        read(bool isStderr, std::span<char> buf) override {
            SDL_IOStream* s = isStderr ? err : out;
            if (!s)
                return std::nullopt;
            std::size_t n = SDL_ReadIO(s, buf.data(), buf.size());
            if (n == 0) {
                SDL_IOStatus st = SDL_GetIOStatus(s);
                if (st == SDL_IO_STATUS_EOF || st == SDL_IO_STATUS_ERROR)
                    return std::nullopt;
            }
            return n;
        }

        std::optional<std::size_t> write(std::string_view data) override {
            if (!in)
                return std::nullopt;
            std::size_t n = SDL_WriteIO(in, data.data(), data.size());
            if (n == 0 && SDL_GetIOStatus(in) == SDL_IO_STATUS_ERROR)
                return std::nullopt;
            return n;
        }

        void closeStdin() override {
            if (in)
                SDL_CloseIO(in);
            in = nullptr;
        }

        bool kill(bool force) override { return SDL_KillProcess(proc, force); }

        std::optional<int> wait(bool block) override {
            int code = 0;
            if (!SDL_WaitProcess(proc, block, &code))
                return std::nullopt;
            return code;
        }
    };

    // 현재 SDL 환경(SetEnv 반영) 복사 뒤 덮어씀
    SDL_Environment* buildEnvironment(const luau::library::SpawnSpec& spec) {
        SDL_Environment* env = SDL_CreateEnvironment(false);
        if (!env)
            throw std::runtime_error(SDL_GetError());

        std::unique_lock lock(envMutex);
        if (char** vars = SDL_GetEnvironmentVariables(SDL_GetEnvironment())) {
            for (char** p = vars; *p; p++) {
                std::string_view entry(*p);
                // Windows의 "=C:=C:\..." 항목은 이름이 '='로 시작
                std::size_t eq = entry.find('=', 1);
                if (eq == std::string_view::npos)
                    continue;
                std::string name(entry.substr(0, eq));
                std::string value(entry.substr(eq + 1));
                SDL_SetEnvironmentVariable(env, name.c_str(), value.c_str(), true);
            }
            SDL_free(vars);
        }
        lock.unlock();

        for (const auto& [name, value] : spec.env) {
            if (value)
                SDL_SetEnvironmentVariable(env, name.c_str(), value->c_str(), true);
            else
                SDL_UnsetEnvironmentVariable(env, name.c_str());
        }
        return env;
    }

    SDL_Process* startProcess(const luau::library::SpawnSpec& spec) {
        std::vector<const char*> argv;
        for (const std::string& a : spec.args)
            argv.push_back(a.c_str());
        argv.push_back(nullptr);

        SDL_Environment* env = spec.hasEnv ? buildEnvironment(spec) : nullptr;

        SDL_PropertiesID props = SDL_CreateProperties();
        SDL_SetPointerProperty(
            props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data()
        );
        if (env)
            SDL_SetPointerProperty(
                props, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, env
            );
        if (spec.cwd)
            SDL_SetStringProperty(
                props,
                SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING,
                spec.cwd->c_str()
            );
        SDL_SetNumberProperty(
            props,
            SDL_PROP_PROCESS_CREATE_STDIN_NUMBER,
            spec.stdinPipe ? SDL_PROCESS_STDIO_APP : SDL_PROCESS_STDIO_NULL
        );
        SDL_SetNumberProperty(
            props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP
        );
        if (spec.mergeStderr)
            SDL_SetBooleanProperty(
                props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true
            );
        else
            SDL_SetNumberProperty(
                props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_APP
            );

        SDL_Process* proc = SDL_CreateProcessWithProperties(props);
        std::string error = proc ? "" : SDL_GetError();
        SDL_DestroyProperties(props);
        if (env)
            SDL_DestroyEnvironment(env);

        if (!proc)
            throw std::runtime_error(
                std::format("cannot start '{}': {}", spec.args[0], error)
            );
        return proc;
    }
}

export class LuauProcessImpl : public luau::library::ProcessBackend {
   public:
    std::unique_ptr<luau::library::ChildProcess>
    spawn(const luau::library::SpawnSpec& spec) override {
        return std::make_unique<SdlChildProcess>(
            startProcess(spec), spec.stdinPipe
        );
    }

    std::optional<std::string> getEnv(const char* name) override {
        std::scoped_lock lock(envMutex);
        if (const char* v =
                SDL_GetEnvironmentVariable(SDL_GetEnvironment(), name))
            return v;
        return std::nullopt;
    }

    std::optional<std::string> setEnv(
        const std::string& name, const std::optional<std::string>& value
    ) override {
        std::scoped_lock lock(envMutex);
        SDL_Environment* env = SDL_GetEnvironment();
        bool ok = value ? SDL_SetEnvironmentVariable(
                              env, name.c_str(), value->c_str(), true
                          )
                        : SDL_UnsetEnvironmentVariable(env, name.c_str());
        if (ok)
            return std::nullopt;
        return SDL_GetError();
    }
};
