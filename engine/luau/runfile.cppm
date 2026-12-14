module;
#include <Luau/CodeGen.h>
#include <Luau/Compiler.h>
#include <lua.h>
#include <luacode.h>
#include <luacodegen.h>
#include <lualib.h>

export module luau:runfile;
import :common;

import std;

export namespace luau::run {
    std::string readFile(const std::filesystem::path& path);

    // 컴파일만, 실행 안 함. 실패 시 false + err
    bool loadLuau(
        lua_State* L,
        const std::string& source,
        const std::string& chunkName,
        std::string& err
    );
    void runLuau(
        lua_State* L,
        const std::string source,
        const std::string chunkName = "@anonymous"
    );
    void runLuauFile(lua_State* L, const std::filesystem::path& path);
}

std::string luau::run::readFile(const std::filesystem::path& path) {
    std::ifstream file(path);
    if (!file.is_open())
        throw std::runtime_error("cannot open file: " + path.string());

    std::ostringstream ss;
    ss << file.rdbuf();
    return ss.str();
}

bool luau::run::loadLuau(
    lua_State* L,
    const std::string& source,
    const std::string& chunkName,
    std::string& err
) {
    // 1. 컴파일 (optimizationLevel 2 권장 (codegen과 함께 쓸 때) )
    Luau::CompileOptions opts{.optimizationLevel = 2};

    // 값이 바뀌는 객체는 import 최적화 제외 (로드 때 값 고정 방지)
    std::vector<std::string> mutableNames = luau::mutableGlobalNames();
    std::vector<const char*> mutablePtrs;
    for (const std::string& n : mutableNames)
        mutablePtrs.push_back(n.c_str());
    mutablePtrs.push_back(nullptr);
    opts.mutableGlobals = mutablePtrs.data();

    const std::string bytecode = Luau::compile(source, opts);

    // 2. VM에 로드
    if (luau_load(L, chunkName.c_str(), bytecode.data(), bytecode.size(), 0) !=
        LUA_OK) {
        const char* msg = lua_tostring(L, -1);
        err = msg ? msg : "unknown error";
        lua_pop(L, 1);
        return false;
    }

    if (Luau::CodeGen::isSupported()) {
        Luau::CodeGen::CompilationOptions nativeOpts{};
        // CodeGen_OnlyNativeModules: --!native 또는 @native 붙은 함수만
        // 네이티브 컴파일 플래그 없이 두면: 청크 전체를 무조건 네이티브 컴파일
        nativeOpts.flags =
            Luau::CodeGen::CodeGenFlags::CodeGen_OnlyNativeModules;

        Luau::CodeGen::CompilationResult result =
            Luau::CodeGen::compile(L, -1, nativeOpts);
        // 실패해도 fatal은 아님. 그냥 인터프리터로 실행됨
    }

    return true;
}

void luau::run::runLuau(
    lua_State* L,
    const std::string source,
    const std::string chunkName
) {
    std::string loadErr;
    if (!loadLuau(L, source, chunkName, loadErr))
        throw std::runtime_error("luau_load failed: " + loadErr);

    // pcall 대신 resume: yield 가능해야 함 (L은 코루틴)
    ResumeSpan span(L, 0);
    int status = lua_resume(L, nullptr, 0);
    if (status != LUA_OK && status != LUA_YIELD) {
        const char* msg = lua_tostring(L, -1);
        std::string err = msg ? msg : "unknown error";
        const char* trace = lua_debugtrace(L);
        if (trace)
            err += "\n" + std::string(trace);
        lua_pop(L, 1);
        throw std::runtime_error("lua_resume failed: " + err);
    }
}

void luau::run::runLuauFile(lua_State* L, const std::filesystem::path& path) {
    const std::string source = readFile(path);
    const std::string chunkName = "@" + path.filename().string();

    return runLuau(L, source, chunkName);
}
