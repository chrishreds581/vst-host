cmake_minimum_required(VERSION 3.22)

# Set these before project(): they decide what the macOS compiler targets.
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Oldest macOS version the app runs on")
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Debug or Release")
endif()

project(VST3Host VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(MSVC)  # no Visual C++ redistributable needed on the player's machine
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option(VST3HOST_BUILD_TESTS "Build the test program and its test plugins" ON)
set(VST3HOST_FLAVOUR "development" CACHE STRING "Build name shown in logs")
set(JUCE_DIR_OVERRIDE "" CACHE PATH "Use this JUCE checkout instead of downloading one")

if(JUCE_DIR_OVERRIDE)
  add_subdirectory("${JUCE_DIR_OVERRIDE}" JUCE EXCLUDE_FROM_ALL)
else()
  include(FetchContent)
  FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.15
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)
endif()

set(HOST_SOURCES
  src/Common.cpp
  src/Diagnostics.cpp
  src/engine/AudioEngine.cpp
  src/engine/DeviceController.cpp
  src/host/Configuration.cpp
  src/host/PluginBinaryInfo.cpp
  src/host/PluginHost.cpp
  src/host/PluginScanner.cpp
  src/host/SelfTest.cpp
  src/ui/MainComponent.cpp
  src/ui/Windows.cpp)

function(configure_host target)
  target_compile_definitions(${target} PRIVATE
    VSTHOST_VERSION="${PROJECT_VERSION}"
    VSTHOST_BUILD_FLAVOUR="${VST3HOST_FLAVOUR}"
    JUCE_PLUGINHOST_VST3=1
    JUCE_ASIO=$<BOOL:${WIN32}>
    JUCE_WASAPI=$<BOOL:${WIN32}>
    JUCE_DIRECTSOUND=0
    JUCE_JACK=$<BOOL:${LINUX_JACK}>
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0)
  target_link_libraries(${target} PRIVATE
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_audio_processors
    juce::juce_audio_utils
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
endfunction()

if(UNIX AND NOT APPLE)
  set(LINUX_JACK ON)
endif()

juce_add_gui_app(VST3HostApp
  PRODUCT_NAME "VST3 Host"
  COMPANY_NAME "chrishreds581"
  BUNDLE_ID "com.chrishreds581.vst3host"
  ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/packaging/icon.png"
  MICROPHONE_PERMISSION_ENABLED TRUE
  MICROPHONE_PERMISSION_TEXT "VST3 Host needs audio input so that your guitar can reach the plugin."
  DOCUMENT_EXTENSIONS vsthost)
target_sources(VST3HostApp PRIVATE src/Main.cpp ${HOST_SOURCES})
configure_host(VST3HostApp)

if(VST3HOST_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
