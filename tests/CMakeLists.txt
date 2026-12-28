juce_add_console_app(HostTests PRODUCT_NAME "HostTests")
target_sources(HostTests PRIVATE HostTests.cpp)
list(TRANSFORM HOST_SOURCES PREPEND "${CMAKE_SOURCE_DIR}/" OUTPUT_VARIABLE sources)
target_sources(HostTests PRIVATE ${sources})
configure_host(HostTests)

# Real VST3 plugins, built here so that every platform can test hosting without third-party downloads.
function(add_test_plugin target name code)
  juce_add_plugin(${target}
    PRODUCT_NAME "${name}" COMPANY_NAME "HostTests" PLUGIN_MANUFACTURER_CODE Hsts PLUGIN_CODE ${code}
    BUNDLE_ID "com.chrishreds581.vst3host.${target}"
    FORMATS VST3 NEEDS_MIDI_INPUT TRUE COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_AUTO_MANIFEST FALSE)     # generating it would run the plugin that crashes on purpose
  target_sources(${target} PRIVATE fixtures/${target}.cpp)
  target_compile_definitions(${target} PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
  target_link_libraries(${target} PRIVATE juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags)
  add_dependencies(HostTests ${target}_VST3)
endfunction()
add_test_plugin(TestGain "Host Test Gain" Tgan)
add_test_plugin(TestCrash "Host Test Crash" Tcrs)
add_test_plugin(TestHang "Host Test Hang" Thng)

add_test(NAME HostTests COMMAND HostTests "${CMAKE_CURRENT_BINARY_DIR}")
