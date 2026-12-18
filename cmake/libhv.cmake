set(BUILD_SHARED ON CACHE BOOL "" FORCE)
set(BUILD_STATIC OFF CACHE BOOL "" FORCE)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_UNITTEST OFF CACHE BOOL "" FORCE)
set(WITH_OPENSSL ON CACHE BOOL "" FORCE)

# net.cppm이 #embed로 cacert.pem을 넣음. clang 19부터 지원
if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND
   CMAKE_CXX_COMPILER_VERSION VERSION_LESS 19)
    message(FATAL_ERROR
        "net needs #embed (clang 19 or newer), found "
        "${CMAKE_CXX_COMPILER_VERSION}")
endif()

if(APPLE)
    if(NOT OPENSSL_ROOT_DIR)
        find_path(OPENSSL_ROOT_DIR include/openssl/ssl.h
            PATHS /opt/homebrew/opt/openssl@4 /opt/homebrew/opt/openssl@3
                  /usr/local/opt/openssl@4 /usr/local/opt/openssl@3
            NO_DEFAULT_PATH
        )
    endif()
endif()

# 없으면 libhv가 TLS 라이브러리 이름만 링크하려다 늦게 실패함
find_package(OpenSSL 1.1 REQUIRED)

add_subdirectory(external/libhv)
set_target_properties(hv PROPERTIES
    CXX_STANDARD 17
    CXX_SCAN_FOR_MODULES OFF
    CXX_MODULE_STD OFF
)
target_compile_definitions(hv PUBLIC HV_DYNAMICLIB)
