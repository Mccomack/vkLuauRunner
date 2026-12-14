cmake_minimum_required(VERSION 3.30)

# 값은 Source/cmExperimental.cxx 기준, 4.5부터 실험 기능 아님
if(CMAKE_VERSION VERSION_LESS 3.31.8)
    set(CMAKE_EXPERIMENTAL_CXX_IMPORT_STD "0e5b6991-d74f-4b3d-a41c-cf096e0b2508")
elseif(CMAKE_VERSION VERSION_LESS 4.0)
    set(CMAKE_EXPERIMENTAL_CXX_IMPORT_STD "d0edc3af-4c50-42ea-a356-e2862fe7a444")
elseif(CMAKE_VERSION VERSION_LESS 4.0.3)
    set(CMAKE_EXPERIMENTAL_CXX_IMPORT_STD "a9e1cf81-9932-4810-974b-6eccaf14e457")
elseif(CMAKE_VERSION VERSION_LESS 4.3)
    set(CMAKE_EXPERIMENTAL_CXX_IMPORT_STD "d0edc3af-4c50-42ea-a356-e2862fe7a444")
elseif(CMAKE_VERSION VERSION_LESS 4.4)
    set(CMAKE_EXPERIMENTAL_CXX_IMPORT_STD "451f2fe2-a8a2-47c3-bc32-94786d8fc91b")
elseif(CMAKE_VERSION VERSION_LESS 4.5)
    set(CMAKE_EXPERIMENTAL_CXX_IMPORT_STD "f35a9ac6-8463-4d38-8eec-5d6008153e7d")
endif()
set(CMAKE_CXX_MODULE_STD ON)

# set(CMAKE_CXX_SCAN_FOR_MODULES ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

project(vkLuauRunner VERSION 0.5.0)

if(CMAKE_VERSION VERSION_LESS 4.5 AND
   NOT "23" IN_LIST CMAKE_CXX_COMPILER_IMPORT_STD)
    message(FATAL_ERROR
        "CMake ${CMAKE_VERSION} cannot provide `import std` for C++23 "
        "with this toolchain and generator "
        "(${CMAKE_CXX23_COMPILER_IMPORT_STD_NOT_FOUND_MESSAGE}). "
        "If CMake warned about CMAKE_EXPERIMENTAL_CXX_IMPORT_STD above, "
        "this CMake build uses a different UUID: copy it from "
        "Help/dev/experimental.rst of that version into CMakeLists.txt, "
        "or use CMake 4.5 or newer. See docs/building.md.")
endif()

if(APPLE)
    enable_language(OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED True)
set(CMAKE_CXX_EXTENSIONS OFF)

# git submodule 초기화
find_package(Git QUIET)
if(GIT_FOUND AND EXISTS "${PROJECT_SOURCE_DIR}/.git")
    option(GIT_SUBMODULE "Check submodules during build" ON)

    if(GIT_SUBMODULE)
        message(STATUS "Submodule update")
        execute_process(
            COMMAND ${GIT_EXECUTABLE} submodule update --recursive
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            RESULT_VARIABLE GIT_SUBMOD_RESULT
        )

        if(NOT GIT_SUBMOD_RESULT EQUAL "0")
            message(STATUS "Submodule init")
            execute_process(
                COMMAND ${GIT_EXECUTABLE} submodule update --init --recursive
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                RESULT_VARIABLE GIT_SUBMOD_RESULT
            )
            if(NOT GIT_SUBMOD_RESULT EQUAL "0")
                message(FATAL_ERROR "git submodule update --init failed: ${GIT_SUBMOD_RESULT}")
            endif()
        endif()
    endif()
endif()

# 외부 라이브러리 설정
# set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
# set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
# set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
# set(GLFW_VULKAN_STATIC OFF CACHE BOOL "" FORCE)

set(SDL_SHARED OFF CACHE BOOL "" FORCE)   # static 빌드
set(SDL_STATIC ON  CACHE BOOL "" FORCE)
set(SDL_TEST   OFF CACHE BOOL "" FORCE)   # 테스트 제외
set(SDL_TESTS  OFF CACHE BOOL "" FORCE)

set(LUAU_BUILD_CLI OFF CACHE BOOL "" FORCE)
set(LUAU_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LUAU_BUILD_WEB OFF CACHE BOOL "" FORCE)

# 라이브러리
# add_subdirectory(external/glfw)
add_subdirectory(external/SDL)
add_subdirectory(external/luau)

foreach(t SDL3-static SDL3_test)
    if(TARGET ${t})
        set_target_properties(${t} PROPERTIES
            CXX_SCAN_FOR_MODULES OFF
            CXX_MODULE_STD OFF
        )
    endif()
endforeach()

set(LUAU_TARGETS
    Luau.Common Luau.Ast Luau.Bytecode Luau.Compiler
    Luau.Config Luau.Analysis Luau.CodeGen Luau.VM
    Luau.Require Luau.Inliner Luau.CLI.lib
)
foreach(t ${LUAU_TARGETS})
    if(TARGET ${t})
        set_target_properties(${t} PROPERTIES
            CXX_STANDARD 17
            CXX_STANDARD_REQUIRED ON
            CXX_SCAN_FOR_MODULES OFF
            CXX_MODULE_STD OFF
        )

        target_compile_options(${t} PRIVATE
            -include "${CMAKE_SOURCE_DIR}/cmake/luau_header_patch.h"
        )
    endif()
endforeach()

# 메인
add_subdirectory(engine)

option(BUILD_BUNDLE "Build macOS .app bundle" OFF)
add_subdirectory(platform)

option(BUILD_TEST "Build test" ON)
if(BUILD_TEST)
    enable_testing()
    add_subdirectory(test)
endif()
