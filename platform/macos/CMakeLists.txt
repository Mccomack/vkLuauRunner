include(${CMAKE_SOURCE_DIR}/cmake/MacOSBundle.cmake)

add_executable(program main.cpp)

target_link_libraries(program PRIVATE engine)

if(BUILD_BUNDLE)
    macos_bundle_app(program)
endif()
