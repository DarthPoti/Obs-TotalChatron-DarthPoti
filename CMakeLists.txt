# TotalChatron by DarthPoti - compilacion (fase 0: Linux; Windows y Mac en la fase 1 con la plantilla comun)
cmake_minimum_required(VERSION 3.16)
project(totalchatron VERSION 0.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC OFF)
find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBOBS REQUIRED IMPORTED_TARGET libobs)
find_package(CURL REQUIRED)
find_package(ZLIB REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Core Gui)
add_library(totalchatron MODULE
  src/plugin-main.c src/conn.c src/ws.c src/http.c
  src/twitch.c src/kick.c src/youtube.c src/tiktok.c
  src/chat-source.cpp)
set_target_properties(totalchatron PROPERTIES PREFIX "")
target_link_libraries(totalchatron PRIVATE PkgConfig::LIBOBS CURL::libcurl ZLIB::ZLIB Qt6::Core Qt6::Gui)
