include(${CMAKE_SOURCE_DIR}/cmake/VulkanModule.cmake)

# shader 컴파일
# file(GLOB_RECURSE GLSL_FILES "shaders/*.vert" "shaders/*.frag" "shaders/*.comp")

# foreach(GLSL ${GLSL_FILES})
#     get_filename_component(FILE_NAME ${GLSL} NAME)
#     set(SPV "${CMAKE_SOURCE_DIR}/build/shaders/${FILE_NAME}.spv")

#     add_custom_command(
#         OUTPUT ${SPV}
#         COMMAND glslc ${GLSL} -o ${SPV}
#         DEPENDS ${GLSL}
#     )

#     list(APPEND SPV_FILES ${SPV})
# endforeach()

file(GLOB_RECURSE SLANG_FILES "shaders/*.slang")

foreach(SLANG ${SLANG_FILES})
    get_filename_component(FILE_NAME ${SLANG} NAME)
    set(SPV "${CMAKE_SOURCE_DIR}/build/shaders/${FILE_NAME}.spv")

    add_custom_command(
        OUTPUT ${SPV}
        COMMAND slangc ${SLANG} -target spirv -profile spirv_1_4 -emit-spirv-directly -fvk-use-entrypoint-name -entry vertMain -entry fragMain -o ${SPV}
        DEPENDS ${SLANG}
    )

    list(APPEND SPV_FILES ${SPV})
endforeach()

add_custom_target(shaders ALL DEPENDS ${SPV_FILES})

# 소스코드
file(GLOB_RECURSE SOURCES "*.cpp")
if(APPLE)
    file(GLOB_RECURSE OBJCXX_SOURCES "*.mm")
    list(APPEND SOURCES ${OBJCXX_SOURCES})
endif()
file(GLOB_RECURSE MODULE_SOURCES "*.cppm" "*.ixx")

if(NOT SOURCES AND NOT MODULE_SOURCES)
    message(WARNING "No source files found in src/ directory")
endif()

# add_executable(program ${SOURCES})
add_library(engine STATIC ${SOURCES})

target_compile_options(engine PRIVATE
    $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>
)

if(MODULE_SOURCES)
    target_sources(engine PUBLIC
        FILE_SET CXX_MODULES FILES ${MODULE_SOURCES}
    )

    set_target_properties(engine PROPERTIES CXX_SCAN_FOR_MODULES ON)

    # foreach(module_file ${MODULE_SOURCES})
    #     set_source_files_properties(${module_file} PROPERTIES
    #         COMPILE_FLAGS "-x c++-module"
    #     )
    # endforeach()
endif()

#  projectinfo 정의
execute_process(
    COMMAND git rev-parse --short HEAD
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    OUTPUT_VARIABLE GIT_HASH
    OUTPUT_STRIP_TRAILING_WHITESPACE
)

target_compile_definitions(engine PUBLIC
    GIT_HASH="${GIT_HASH}"

    APP_VERSION="${PROJECT_VERSION}"
    APP_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
    APP_VERSION_MINOR=${PROJECT_VERSION_MINOR}
    APP_VERSION_PATCH=${PROJECT_VERSION_PATCH}

    VULKAN_HPP_CPPM_MODULE
)

target_include_directories(engine PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/external/json/include
    ${CMAKE_SOURCE_DIR}/external/SDL/include
    ${CMAKE_SOURCE_DIR}/external/glm
    ${CMAKE_SOURCE_DIR}/external/luau/VM/include
    ${CMAKE_SOURCE_DIR}/external/luau/Compiler/include
    ${CMAKE_SOURCE_DIR}/external/luau/CodeGen/include
    ${CMAKE_SOURCE_DIR}/external/luau/Common/include
    ${CMAKE_SOURCE_DIR}/external/stb
    ${CMAKE_SOURCE_DIR}/external/dr_libs

    ${CMAKE_SOURCE_DIR}/includes
)

target_compile_features(engine PUBLIC cxx_std_23)

target_link_libraries(engine PUBLIC
    Vulkan::Vulkan
    VulkanModule

    # glfw
    SDL3::SDL3
    OpenAL

    luau
)

if(APPLE)
    target_link_libraries(engine PUBLIC "-framework QuartzCore")
endif()

target_compile_options(engine PUBLIC
    -stdlib=libc++
    # $<$<CXX_COMPILER_ID:GNU>:-fmodules-ts>
    # $<$<CXX_COMPILER_ID:Clang>:-fmodules>
    # $<$<CXX_COMPILER_ID:MSVC>:/experimental:module>

    $<$<AND:$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>,$<CONFIG:Debug>>:-g -O0>
    $<$<AND:$<CXX_COMPILER_ID:MSVC>,$<CONFIG:Debug>>:/Zi /Od>
)
