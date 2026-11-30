file(GLOB SOURCES "*.cpp")
file(GLOB MODULE_SOURCES "*.cppm" "*.ixx")

add_executable(program ${SOURCES})

if(MODULE_SOURCES)
    target_sources(program PRIVATE
        FILE_SET CXX_MODULES FILES ${MODULE_SOURCES}
    )
endif()

target_link_libraries(program PRIVATE engine)

target_link_libraries(program PRIVATE comctl32)
