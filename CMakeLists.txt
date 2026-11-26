cmake_minimum_required(VERSION 3.22)
project(HuaiDJMasherVST3 VERSION 0.4.6 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
  add_compile_options(/utf-8)
endif()

option(HUAIDJ_BUILD_VST3 "Build the five VST3 effects with a local JUCE checkout" OFF)
set(HUAIDJ_JUCE_PATH "" CACHE PATH "Path to the pinned JUCE 9.0.1 checkout")

add_library(huaidj_dsp STATIC Source/MasherDsp.cpp)
set_target_properties(huaidj_dsp PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(huaidj_dsp PUBLIC Source)

include(CTest)
if(BUILD_TESTING)
  foreach(test_name IN ITEMS dsp_tests dsp_regressions home_dsp_tests motif_dsp_tests
      fragment_position_tests dub_dsp_tests tape_dsp_tests)
    add_executable("huaidj_${test_name}" "tests/${test_name}.cpp")
    target_link_libraries("huaidj_${test_name}" PRIVATE huaidj_dsp)
    add_test(NAME "huaidj_${test_name}" COMMAND "huaidj_${test_name}")
  endforeach()
endif()

if(HUAIDJ_BUILD_VST3)
  if(NOT HUAIDJ_JUCE_PATH OR NOT EXISTS "${HUAIDJ_JUCE_PATH}/CMakeLists.txt")
    message(FATAL_ERROR "Set HUAIDJ_JUCE_PATH to the JUCE 9.0.1 source checkout described in README.md")
  endif()
  add_subdirectory("${HUAIDJ_JUCE_PATH}" "${CMAKE_CURRENT_BINARY_DIR}/JUCE" EXCLUDE_FROM_ALL)

  function(huaidj_effect target product code mode)
    juce_add_plugin(${target}
      COMPANY_NAME "HuaiDJ"
      BUNDLE_ID "local.masher.${target}"
      VERSION ${PROJECT_VERSION}
      PLUGIN_MANUFACTURER_CODE Mshr
      PLUGIN_CODE ${code}
      FORMATS VST3
      PRODUCT_NAME "${product}"
      IS_SYNTH FALSE
      NEEDS_MIDI_INPUT FALSE
      NEEDS_MIDI_OUTPUT FALSE
      COPY_PLUGIN_AFTER_BUILD FALSE
      VST3_CATEGORIES Fx Other)
    target_sources(${target} PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    target_compile_definitions(${target} PRIVATE
      MASHER_MODE=${mode} JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
    target_link_libraries(${target} PRIVATE
      huaidj_dsp juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra
      PUBLIC juce::juce_recommended_config_flags)
    add_custom_command(TARGET ${target}_VST3 POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:${target}_VST3>/../Resources"
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/licenses/OFL-MartianMono.txt"
        "$<TARGET_FILE_DIR:${target}_VST3>/../Resources/OFL-MartianMono.txt"
      VERBATIM)
  endfunction()

  huaidj_effect(MasherSampleMorph "HuaiDJ Sample Morph" Msmp 0)
  huaidj_effect(MasherDeepCurrent "HuaiDJ Deep Current" Mcur 1)
  huaidj_effect(MasherFragmentReply "HuaiDJ Fragment Reply" Mfrg 2)
  huaidj_effect(MasherDubRelay "HuaiDJ Dub Relay" Mdub 3)
  huaidj_effect(MasherTapeLoom "HuaiDJ Tape Loom" Mtpl 4)
endif()
