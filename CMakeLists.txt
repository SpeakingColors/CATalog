cmake_minimum_required(VERSION 3.22)
project(catalog VERSION 0.4.0 LANGUAGES C CXX)

include(FetchContent)
FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.16-security GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(juce)
FetchContent_Declare(cat_ui GIT_REPOSITORY https://github.com/SpeakingColors/cat-ui GIT_TAG 70a235c3f3f776b9c88fdafc9f8453554aae7de2)
FetchContent_MakeAvailable(cat_ui)

juce_add_binary_data(S87Fonts HEADER_NAME S87Fonts.h NAMESPACE s87fonts SOURCES assets/fonts/BarlowCondensed-SemiBold.ttf assets/fonts/BarlowCondensed-Bold.ttf assets/fonts/JetBrainsMono-Regular.ttf)
set_target_properties(S87Fonts PROPERTIES POSITION_INDEPENDENT_CODE ON)
# Two plugins from the same code, because DAWs keep instruments and effects apart: CATalog sits on its own instrument track (keys play the
# selected sample), CATalog FX goes on any track or the master (the sound passes through untouched, the preview is added on top).
function(catalog_plugin target product code synth categories formats fx)
  juce_add_plugin(${target}
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/packaging/icon/catalog-512.png" ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/packaging/icon/catalog-256.png"
    COMPANY_NAME "Studio 87"
    PLUGIN_MANUFACTURER_CODE Spco
    PLUGIN_CODE ${code}
    FORMATS ${formats}
    PRODUCT_NAME "${product}"
    VST3_CATEGORIES ${categories}
    IS_SYNTH ${synth} NEEDS_MIDI_INPUT ${synth})
  target_sources(${target} PRIVATE src/Plugins.cpp src/catalog/CATalog.cpp src/catalog/CATalogEditor.cpp)
  target_include_directories(${target} PRIVATE src)
  target_compile_features(${target} PUBLIC cxx_std_17)
  target_compile_definitions(${target} PUBLIC CATALOG_FX=${fx} JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_USE_MP3AUDIOFORMAT=1)
  target_link_libraries(${target} PRIVATE S87Fonts cat_ui juce::juce_audio_utils juce::juce_dsp juce::juce_audio_formats juce::juce_gui_extra
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
  # the same plugin without a DAW: sound, folders and window (tests/plugin_test.cpp)
  juce_add_console_app(${target}_test PRODUCT_NAME "${target}_test")
  target_sources(${target}_test PRIVATE tests/plugin_test.cpp src/catalog/CATalog.cpp src/catalog/CATalogEditor.cpp)
  target_include_directories(${target}_test PRIVATE src)
  target_compile_features(${target}_test PRIVATE cxx_std_17)
  target_compile_definitions(${target}_test PRIVATE CATALOG_FX=${fx} JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_MP3AUDIOFORMAT=1 JUCE_MODAL_LOOPS_PERMITTED=1)
  target_link_libraries(${target}_test PRIVATE S87Fonts cat_ui juce::juce_audio_utils juce::juce_dsp juce::juce_audio_formats juce::juce_gui_extra juce::juce_recommended_config_flags)
  if(UNIX AND NOT APPLE)
    target_link_libraries(${target}_test PRIVATE X11)
  endif()
  set_target_properties(${target}_test PROPERTIES EXCLUDE_FROM_ALL TRUE)
endfunction()
catalog_plugin(CATalog "CATalog" Ctlg TRUE "Instrument;Sampler" "VST3;Standalone" 0)
catalog_plugin(CATalogFX "CATalog FX" CtlF FALSE "Fx;Tools" "VST3" 1)
