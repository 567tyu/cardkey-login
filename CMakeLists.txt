cmake_minimum_required(VERSION 3.18)
project(cardlogin CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui)

add_executable(cardlogin
    src/main.cpp
    src/ui.cpp
    src/touch.cpp
    src/scan.cpp
    src/shot.cpp
    src/stb_impl.cpp
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
)

target_include_directories(cardlogin PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/modules
    ${CMAKE_CURRENT_SOURCE_DIR}/includes
    ${IMGUI_DIR}
    ${IMGUI_DIR}/backends
)

target_compile_definitions(cardlogin PRIVATE IMGUI_IMPL_OPENGL_ES3 IMGUI_DEFINE_MATH_OPERATORS)
target_compile_options(cardlogin PRIVATE -fno-rtti)
target_link_options(cardlogin PRIVATE -s)

find_library(EGL_LIB EGL)
find_library(GLES_LIB GLESv3)
find_library(LOG_LIB log)
find_library(ANDROID_LIB android)
find_library(DL_LIB dl)

target_link_libraries(cardlogin ${EGL_LIB} ${GLES_LIB} ${LOG_LIB} ${ANDROID_LIB} ${DL_LIB})
