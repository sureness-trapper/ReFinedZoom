cmake_minimum_required(VERSION 3.21)

if (DEFINED ENV{VCPKG_ROOT} AND NOT DEFINED CMAKE_TOOLCHAIN_FILE)
	set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE STRING "")
endif ()

set(VCPKG_TARGET_TRIPLET "x64-windows-static-md" CACHE STRING "")
set(Boost_USE_STATIC_LIBS ON CACHE BOOL "")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL" CACHE STRING "")

project(
	fine_zoom_3
	VERSION 0.1.0
	LANGUAGES CXX
)

include(FetchContent)

FetchContent_Declare(
	CommonLibF4
	GIT_REPOSITORY https://github.com/Ryan-rsm-McKenzie/CommonLibF4.git
	GIT_TAG 67173f8d44b9a928dbab983d25e576ac5f1e83ac
	GIT_SHALLOW FALSE
	SOURCE_SUBDIR CommonLibF4
)

FetchContent_MakeAvailable(CommonLibF4)

find_package(fmt REQUIRED CONFIG)
find_package(spdlog REQUIRED CONFIG)

add_library(
	${PROJECT_NAME}
	SHARED
	src/PCH.h
	src/main.cpp
	src/ZoomController.h
	src/ZoomController.cpp
	src/NodeDebugUI.h
	src/NodeDebugUI.cpp
)

target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_20)
target_compile_definitions(${PROJECT_NAME} PRIVATE _UNICODE)
target_include_directories(${PROJECT_NAME} PRIVATE src)
target_link_libraries(
	${PROJECT_NAME}
	PRIVATE
		CommonLibF4::CommonLibF4
		fmt::fmt
		spdlog::spdlog
)
target_precompile_headers(${PROJECT_NAME} PRIVATE src/PCH.h)
set_target_properties(${PROJECT_NAME} PROPERTIES PREFIX "")
