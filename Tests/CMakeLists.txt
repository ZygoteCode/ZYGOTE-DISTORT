include(Catch)

# ------------------------------------------------------------------------------
#  DSP tests: unit, harmonic, aliasing, stability and real-time tests of the JUCE-independent
#  library (docs/MEASUREMENT_PROTOCOL.md)
# ------------------------------------------------------------------------------
add_executable(zdist_tests
    Support/AllocationCounter.cpp
    Unit/OversamplerTests.cpp
    Unit/ShaperTests.cpp
    Unit/ModuleTests.cpp
    Unit/EngineTests.cpp
    Unit/ParamTableTests.cpp
    Unit/FilterTests.cpp
    Unit/PerceptionTests.cpp
    Unit/ModulationTests.cpp
    Unit/ChordTests.cpp
    Unit/AssistTests.cpp
)
target_include_directories(zdist_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(zdist_tests PRIVATE zdist_dsp Catch2::Catch2WithMain)
zygote_apply_compiler_options(zdist_tests)
set_target_properties(zdist_tests PROPERTIES FOLDER "ZYGOTE/Tests")
catch_discover_tests(zdist_tests DISCOVERY_MODE PRE_TEST)

# ------------------------------------------------------------------------------
#  Plugin integration tests: processor, parameters, state, routing, presets (JUCE side)
# ------------------------------------------------------------------------------
if (ZYGOTE_BUILD_PLUGIN AND TARGET zdist_plugin_shared)
    add_executable(zdist_plugin_tests
        Integration/PluginTests.cpp
        Integration/PresetTests.cpp
        Integration/AssistPluginTests.cpp
    )
    target_link_libraries(zdist_plugin_tests PRIVATE zdist_plugin_shared Catch2::Catch2WithMain)
    set_target_properties(zdist_plugin_tests PROPERTIES FOLDER "ZYGOTE/Tests")
    catch_discover_tests(zdist_plugin_tests DISCOVERY_MODE PRE_TEST)

    # Real VST3 hosting of the built bundle (JUCE's VST3 host implementation).
    add_executable(zdist_vst3_host_tests Integration/Vst3HostTests.cpp)
    target_compile_definitions(zdist_vst3_host_tests PRIVATE
        JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=0
        ZYGOTE_VST3_PATH="${CMAKE_BINARY_DIR}/Source/ZygoteDistort_artefacts/$<CONFIG>/VST3/ZYGOTE DISTORT.vst3")
    target_link_libraries(zdist_vst3_host_tests PRIVATE
        juce::juce_audio_processors juce::juce_recommended_config_flags Catch2::Catch2WithMain)
    add_dependencies(zdist_vst3_host_tests ZygoteDistort_VST3)
    set_target_properties(zdist_vst3_host_tests PROPERTIES FOLDER "ZYGOTE/Tests")
    catch_discover_tests(zdist_vst3_host_tests DISCOVERY_MODE PRE_TEST)
endif()
