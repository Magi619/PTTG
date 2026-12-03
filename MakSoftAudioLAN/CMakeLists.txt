cmake_minimum_required(VERSION 3.20)

project(MakSoftAudioLAN VERSION 0.3.0 LANGUAGES C)

add_executable(MakSoftAudioLAN WIN32
    src/MakSoftAudioLAN.c
)

set_target_properties(MakSoftAudioLAN PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED YES
    C_EXTENSIONS NO
)

target_compile_definitions(MakSoftAudioLAN PRIVATE
    UNICODE
    _UNICODE
    _WIN32_WINNT=0x0A00
    _CRT_SECURE_NO_WARNINGS
)

target_link_libraries(MakSoftAudioLAN PRIVATE
    ws2_32
    ole32
    uuid
    shell32
    advapi32
    comctl32
)
