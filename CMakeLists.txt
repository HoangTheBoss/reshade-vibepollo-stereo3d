cmake_minimum_required(VERSION 3.16)
project(reshade_vibepollo_stereo3d LANGUAGES CXX)

option(RESHADE_VIBEPOLLO_BUILD_TESTS "Build portable protocol unit tests" ON)
option(RESHADE_VIBEPOLLO_BUILD_ADDON "Build ReShade .addon binary (Windows/MinGW only)" ${WIN32})

add_library(stereo3d_bridge_protocol INTERFACE)
target_include_directories(stereo3d_bridge_protocol INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_compile_features(stereo3d_bridge_protocol INTERFACE cxx_std_17)

if(RESHADE_VIBEPOLLO_BUILD_ADDON)
    if(NOT WIN32)
        message(FATAL_ERROR "RESHADE_VIBEPOLLO_BUILD_ADDON requires Windows or MinGW cross-compilation")
    endif()
    add_library(vibepollo_stereo3d SHARED src/addon_main.cpp)
    target_link_libraries(vibepollo_stereo3d PRIVATE stereo3d_bridge_protocol ws2_32)
    target_include_directories(vibepollo_stereo3d PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/reshade/include"
    )
    if(MINGW)
        target_include_directories(vibepollo_stereo3d PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party/reshade/mingw_compat"
        )
    endif()
    target_compile_features(vibepollo_stereo3d PRIVATE cxx_std_17)
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set_target_properties(vibepollo_stereo3d PROPERTIES PREFIX "" SUFFIX ".addon64")
    else()
        set_target_properties(vibepollo_stereo3d PROPERTIES PREFIX "" SUFFIX ".addon32")
    endif()
    if(MINGW)
        target_link_options(vibepollo_stereo3d PRIVATE -static-libgcc -static-libstdc++ -static)
    endif()
endif()

if(RESHADE_VIBEPOLLO_BUILD_TESTS)
    include(CTest)
    if(BUILD_TESTING)
        add_executable(addon_protocol_tests tests/test_addon_protocol.cpp)
        target_link_libraries(addon_protocol_tests PRIVATE stereo3d_bridge_protocol)
        target_compile_features(addon_protocol_tests PRIVATE cxx_std_17)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(addon_protocol_tests PRIVATE -Wall -Wextra -Werror)
        endif()
        add_test(NAME addon_protocol_tests COMMAND addon_protocol_tests)
    endif()
endif()
