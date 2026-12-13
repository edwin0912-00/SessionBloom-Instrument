cmake_minimum_required(VERSION 3.22)
project(SessionBloom VERSION 1.0.0 LANGUAGES C CXX OBJC OBJCXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET 12.0 CACHE STRING "Minimum macOS")
set(CMAKE_POLICY_VERSION_MINIMUM 3.5 CACHE STRING "Bundled older libraries")
set(SFIZZ_JACK OFF CACHE BOOL "" FORCE)
set(SFIZZ_RENDER OFF CACHE BOOL "" FORCE)
set(SFIZZ_SHARED OFF CACHE BOOL "" FORCE)
set(ENABLE_LTO OFF CACHE BOOL "" FORCE)
add_subdirectory(vendor/sfizz-1.2.3 EXCLUDE_FROM_ALL)
add_subdirectory(vendor/JUCE-8.0.15 EXCLUDE_FROM_ALL)

juce_add_plugin(SessionBloom
    COMPANY_NAME "SessionBloom Lab"
    BUNDLE_ID "org.sessionbloom.instrument"
    PLUGIN_MANUFACTURER_CODE SBlm
    PLUGIN_CODE Sb01
    PRODUCT_NAME "SessionBloom"
    DESCRIPTION "Four-layer sample and synthesis instrument"
    FORMATS VST3 AU Standalone
    IS_SYNTH TRUE NEEDS_MIDI_INPUT TRUE NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Synth Sampler
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "SessionBloom uses your selected audio device for playback.")
target_sources(SessionBloom PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_include_directories(SessionBloom PUBLIC Source vendor/sfizz-1.2.3/src)
target_compile_definitions(SessionBloom PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1)
target_link_libraries(SessionBloom PUBLIC juce::juce_audio_utils juce::juce_dsp
    PRIVATE sfizz::sfizz juce::juce_recommended_config_flags)
juce_add_console_app(RenderCheck PRODUCT_NAME "SessionBloom RenderCheck")
target_sources(RenderCheck PRIVATE tests/RenderCheck.cpp)
target_link_libraries(RenderCheck PRIVATE SessionBloom sfizz::sfizz)
