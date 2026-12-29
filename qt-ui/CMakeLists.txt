cmake_minimum_required(VERSION 3.20)
project(wl_shimeji_qt LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui GuiPrivate Widgets)
find_package(LayerShellQt REQUIRED)

add_executable(wl-shimeji-qt
    main.cpp
    theme.h
    noctalia_widgets.h
    shimeji_bridge.h
    shimeji_bridge.cpp
    focus_manager.h
    focus_manager.cpp
    media_controller.h
    media_controller.cpp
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
)

target_link_libraries(wl-shimeji-qt PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::GuiPrivate
    Qt6::Widgets
    LayerShellQt::Interface
    wayland-client
)

target_compile_options(wl-shimeji-qt PRIVATE -Wall -Wextra)

install(TARGETS wl-shimeji-qt RUNTIME DESTINATION bin)
