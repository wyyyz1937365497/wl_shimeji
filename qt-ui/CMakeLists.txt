cmake_minimum_required(VERSION 3.20)
project(wl_shimeji_qt LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Network)
find_package(LayerShellQt REQUIRED)
find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)

set(REL_PTR_XML "/usr/share/wayland-protocols/unstable/relative-pointer/relative-pointer-unstable-v1.xml")
set(REL_PTR_H "${CMAKE_CURRENT_BINARY_DIR}/relative-pointer-unstable-v1-client-protocol.h")
set(REL_PTR_C "${CMAKE_CURRENT_BINARY_DIR}/relative-pointer-unstable-v1-protocol.c")

add_custom_command(
    OUTPUT "${REL_PTR_H}"
    COMMAND "${WAYLAND_SCANNER}" client-header "${REL_PTR_XML}" "${REL_PTR_H}"
    DEPENDS "${REL_PTR_XML}"
    COMMENT "Generating relative-pointer-unstable-v1 client header"
)
add_custom_command(
    OUTPUT "${REL_PTR_C}"
    COMMAND "${WAYLAND_SCANNER}" private-code "${REL_PTR_XML}" "${REL_PTR_C}"
    DEPENDS "${REL_PTR_XML}"
    COMMENT "Generating relative-pointer-unstable-v1 protocol code"
)

add_executable(wl-shimeji-qt
    main.cpp
    theme.h
    theme.cpp
    noctalia_widgets.h
    shimeji_bridge.h
    shimeji_bridge.cpp
    focus_manager.h
    focus_manager.cpp
    media_controller.h
    media_controller.cpp
    gpu_monitor.h
    gpu_monitor.cpp
    gpu_widget.h
    gpu_widget.cpp
    bubble_menu.h
    bubble_menu.cpp
    focus_pill.h
    focus_pill.cpp
    pet_toast_bubble.h
    pet_toast_bubble.cpp
    umbriel_controller.h
    umbriel_controller.cpp
    config_window.h
    config_window.cpp
    "${REL_PTR_H}"
    "${REL_PTR_C}"
)

target_include_directories(wl-shimeji-qt PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

target_link_libraries(wl-shimeji-qt PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Network
    LayerShellQt::Interface
    wayland-client
)

target_compile_options(wl-shimeji-qt PRIVATE -Wall -Wextra)

install(TARGETS wl-shimeji-qt RUNTIME DESTINATION bin)
