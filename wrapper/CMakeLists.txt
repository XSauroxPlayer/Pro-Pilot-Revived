cmake_minimum_required(VERSION 3.24)
project(propilot_wrapper C)
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "The game is 32-bit: configure with -A Win32")
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Flight.exe imports DirectInputCreateA from dinput.dll, so Windows loads this dinput.dll from the game folder before
# the game starts: it passes DirectInput on to the system's dinput.dll and hooks the game's window and drawing.
add_library(dinput SHARED src/main.c src/game.c src/present.c src/input.c src/files.c src/log.c src/dinput.def)
set_target_properties(dinput PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/out ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/out)
target_compile_definitions(dinput PRIVATE WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS WINVER=0x0A00 _WIN32_WINNT=0x0A00)
target_compile_options(dinput PRIVATE /W3 /utf-8)
target_link_libraries(dinput PRIVATE dxguid psapi winmm d3d11 dxgi)
