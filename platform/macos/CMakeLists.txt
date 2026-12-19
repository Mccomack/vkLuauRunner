include(${CMAKE_SOURCE_DIR}/cmake/MacOSBundle.cmake)

file(GLOB SOURCES "*.cpp" "*.mm")
file(GLOB MODULE_SOURCES "*.cppm" "*.ixx")

add_executable(program ${SOURCES})

if(MODULE_SOURCES)
    target_sources(program PRIVATE
        FILE_SET CXX_MODULES FILES ${MODULE_SOURCES}
    )
endif()

target_compile_options(program PRIVATE
    $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>
)

target_link_libraries(program PRIVATE "-framework Cocoa")
target_link_libraries(program PRIVATE "-framework Carbon")
target_link_libraries(program PRIVATE "-framework UserNotifications")
target_link_libraries(program PRIVATE "-framework QuartzCore")

target_link_libraries(program PRIVATE engine)

if(BUILD_BUNDLE)
    macos_bundle_app(program)
endif()
