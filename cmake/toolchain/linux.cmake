if(NOT DEFINED ENV{CC})
    set(CMAKE_C_COMPILER "clang")
endif()
if(NOT DEFINED ENV{CXX})
    set(CMAKE_CXX_COMPILER "clang++")
endif()

# engine이 -stdlib=libc++로 컴파일하므로 링크도 libc++여야 함
set(CMAKE_CXX_FLAGS_INIT "-stdlib=libc++")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-stdlib=libc++")
