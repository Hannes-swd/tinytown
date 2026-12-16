cmake_minimum_required(VERSION 3.20)
project(TinyTownMusic LANGUAGES C CXX)

# Hilfsprogramm: erzeugt die Musik für TinyTown mit der MusicEngine.
# Nutzt die fertig gebaute Bibliothek der Engine (build/Release/musiccore.lib), baut sie nicht neu.
set(CMAKE_CXX_STANDARD 20)
set(MUSICENGINE_DIR "C:/Users/hanne/Cpp/MusicEngine" CACHE PATH "MusicEngine-Ordner")

add_executable(make_songs make_songs.cpp)
target_include_directories(make_songs PRIVATE
    ${MUSICENGINE_DIR}/src
    ${MUSICENGINE_DIR}/build/_deps/miniaudio-src
    ${MUSICENGINE_DIR}/build/_deps/json-src/include)
target_link_libraries(make_songs PRIVATE ${MUSICENGINE_DIR}/build/Release/musiccore.lib)
if(MSVC)
    target_compile_options(make_songs PRIVATE /utf-8)
endif()
