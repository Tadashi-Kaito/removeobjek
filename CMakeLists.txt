cmake_minimum_required(VERSION 3.22.1)
project(DamzMapEditor LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(IMGUI_DIR "${CMAKE_SOURCE_DIR}/third_party/imgui")
set(AML_DIR "${CMAKE_SOURCE_DIR}/third_party/aml")

add_library(DamzMapEditor SHARED
    src/remove_storage.cpp
    src/remove_ui.cpp
    src/actor_system.cpp
    src/vehicle_system.cpp
    src/main.cpp
)

set_target_properties(DamzMapEditor PROPERTIES OUTPUT_NAME "DamzRemoveObject64")

target_include_directories(DamzMapEditor PRIVATE
    src
    ${AML_DIR}
)

if(EXISTS "${IMGUI_DIR}/imgui.cpp")
    target_sources(DamzMapEditor PRIVATE
        ${IMGUI_DIR}/imgui.cpp
        ${IMGUI_DIR}/imgui_draw.cpp
        ${IMGUI_DIR}/imgui_tables.cpp
        ${IMGUI_DIR}/imgui_widgets.cpp
        ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
    )
    target_include_directories(DamzMapEditor PRIVATE
        ${IMGUI_DIR}
        ${IMGUI_DIR}/backends
    )
    target_compile_definitions(DamzMapEditor PRIVATE
        DAMZ_HAS_IMGUI=1
        IMGUI_IMPL_OPENGL_ES3
        IMGUI_DISABLE_DEMO_WINDOWS
    )
else()
    target_compile_definitions(DamzMapEditor PRIVATE
        DAMZ_HAS_IMGUI=0
    )
endif()

if(EXISTS "${AML_DIR}/mod/amlmod.h")
    target_compile_definitions(DamzMapEditor PRIVATE DAMZ_HAS_AML=1)
else()
    target_compile_definitions(DamzMapEditor PRIVATE DAMZ_HAS_AML=0)
endif()

target_link_libraries(DamzMapEditor PRIVATE
    android
    log
    EGL
    GLESv3
)

target_compile_options(DamzMapEditor PRIVATE
    -Os
    -ffunction-sections
    -fdata-sections
    -fvisibility=hidden
    -Wall
    -Wextra
)

target_link_options(DamzMapEditor PRIVATE
    -Wl,--gc-sections
    -Wl,--strip-all
)
