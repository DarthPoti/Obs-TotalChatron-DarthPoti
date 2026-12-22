# TotalChatron by DarthPoti - compilacion rapida en Linux para desarrollo
# (las versiones se hacen con scripts/build-*.sh, igual que el resto de la gama Tron)
cmake_minimum_required(VERSION 3.16)
project(totalchatron VERSION 0.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC OFF)
find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBOBS REQUIRED IMPORTED_TARGET libobs)
find_package(CURL REQUIRED)
find_package(ZLIB REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)
if(NOT WIN32)
  add_compile_definitions(TC_UPDATER_POSIX)
endif()
add_library(totalchatron MODULE
  src/plugin-main.c src/conn.c src/ws.c src/http.c
  src/twitch.c src/kick.c src/youtube.c src/tiktok.c src/starvios.c src/emotes3p.c src/poll.c src/extra-sources.c
  src/chat-source.c src/qtbridge.c src/raster-qt.cpp
  src/config.c src/hub.c src/ui-core.c src/voice.c src/emote-img.c src/guide.c src/updater.c src/guide-qt.cpp src/panel-qt.cpp)
set_target_properties(totalchatron PROPERTIES PREFIX "")
target_link_libraries(totalchatron PRIVATE PkgConfig::LIBOBS CURL::libcurl ZLIB::ZLIB Qt6::Core Qt6::Gui Qt6::Widgets)
