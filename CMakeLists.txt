cmake_minimum_required(VERSION 3.20)
project(AudioThreadingDemo CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(AudioThreadingDemo WIN32
    src/main.cpp
    src/GameThread.cpp
    src/MusicStreamThread.cpp
    src/AudioThread.cpp
    src/Display.cpp
    src/SoundBank.cpp
    src/MiniaudioImplementation.cpp
)
target_include_directories(AudioThreadingDemo PRIVATE src third_party)
target_link_libraries(AudioThreadingDemo PRIVATE gdiplus)
target_compile_definitions(AudioThreadingDemo PRIVATE
    UNICODE _UNICODE NOMINMAX
    # Parts of the audio library this program does not use.
    MA_NO_ENGINE MA_NO_NODE_GRAPH MA_NO_RESOURCE_MANAGER MA_NO_GENERATION
)

add_executable(MailboxTest tests/MailboxTest.cpp)
target_include_directories(MailboxTest PRIVATE src)

if(MSVC)
    target_compile_options(AudioThreadingDemo PRIVATE /W4 /permissive- /utf-8)
    target_compile_options(MailboxTest PRIVATE /W4 /permissive- /utf-8)
    # The library is not ours: do not report warnings for it.
    set_source_files_properties(src/MiniaudioImplementation.cpp PROPERTIES COMPILE_OPTIONS "/w")
endif()

enable_testing()
add_test(NAME MailboxTest COMMAND MailboxTest)
