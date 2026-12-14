file(GLOB SOURCES "*.cpp")
file(GLOB MODULE_SOURCES "*.cppm" "*.ixx")

enable_language(RC)

# activeCodePage UTF-8: argv, getenv, fs::path의 char 문자열을 UTF-8로
add_executable(program ${SOURCES} program.rc)

if(MODULE_SOURCES)
    target_sources(program PRIVATE
        FILE_SET CXX_MODULES FILES ${MODULE_SOURCES}
    )
endif()

target_link_libraries(program PRIVATE engine)

target_link_libraries(program PRIVATE comctl32)
