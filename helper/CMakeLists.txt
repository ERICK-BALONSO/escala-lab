# monoboy_midi: programa aparte que pasa una canción completa a MIDI (motor Dettato, Apache-2.0).
# Va en el paquete de IA, no dentro del plugin. Necesita C++23. En Windows se compila con clang-cl y Ninja.
cmake_minimum_required(VERSION 3.24)
project(monoboy_midi LANGUAGES C CXX)

# Un solo .exe que no pide instalar nada de Microsoft
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(GGS_VULKAN OFF CACHE BOOL "")
set(GGS_METAL OFF CACHE BOOL "")
set(GGS_CPU_VARIANTS ON CACHE BOOL "")   # escoge solo la versión más rápida para cada procesador

include(FetchContent)
FetchContent_Declare(dettato
    GIT_REPOSITORY https://github.com/DamRsn/dettato.cpp.git
    GIT_TAG 5a04338780e11aa3d291f6d5fcac955beedf212b
    SOURCE_SUBDIR cpp)
FetchContent_MakeAvailable(dettato)

add_executable(monoboy_midi main.cpp)
target_link_libraries(monoboy_midi PRIVATE dettato_ggml)

# Licencias que hay que entregar junto con el programa
file(COPY_FILE ${dettato_SOURCE_DIR}/LICENSE ${CMAKE_BINARY_DIR}/LICENSE-dettato.txt)
file(COPY_FILE ${dettato_SOURCE_DIR}/NOTICE ${CMAKE_BINARY_DIR}/NOTICE-dettato.txt)
file(COPY_FILE ${dettato_SOURCE_DIR}/cpp/third_party/pocketfft/LICENSE.md ${CMAKE_BINARY_DIR}/LICENSE-pocketfft.txt)
file(COPY_FILE ${dettato_SOURCE_DIR}/licenses/SciPy.txt ${CMAKE_BINARY_DIR}/LICENSE-scipy.txt)
FetchContent_GetProperties(ggml SOURCE_DIR ggml_src)
if(ggml_src AND EXISTS ${ggml_src}/LICENSE)
    file(COPY_FILE ${ggml_src}/LICENSE ${CMAKE_BINARY_DIR}/LICENSE-ggml.txt)
endif()
