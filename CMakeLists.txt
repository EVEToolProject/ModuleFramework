cmake_minimum_required(VERSION 3.20)
project(ModuleFramework LANGUAGES CXX)

add_library(ModuleFrameworkInterfaces INTERFACE)
add_library(ModuleFramework::Interfaces ALIAS ModuleFrameworkInterfaces)
target_include_directories(ModuleFrameworkInterfaces INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(ModuleFrameworkInterfaces INTERFACE cxx_std_20)

add_library(ModuleFrameworkCore SHARED src/ModuleManager.cpp src/DynamicLibrary.cpp src/LinuxNativeLibrary.cpp)
add_library(ModuleFramework::Core ALIAS ModuleFrameworkCore)
target_link_libraries(ModuleFrameworkCore PUBLIC ModuleFramework::Interfaces PRIVATE ${CMAKE_DL_LIBS})
