cmake_minimum_required(VERSION 3.25)
project(EditorIDFinder VERSION 1.0.2 LANGUAGES CXX)

add_library(${PROJECT_NAME} SHARED src/main.cpp)
target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_23)

if(NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "Set GEODE_SDK to your Geode SDK directory.")
endif()
add_subdirectory("$ENV{GEODE_SDK}" geode-sdk)
setup_geode_mod(${PROJECT_NAME})
