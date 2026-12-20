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
)
target_include_directories(zdist_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(zdist_tests PRIVATE zdist_dsp Catch2::Catch2WithMain)
zygote_apply_compiler_options(zdist_tests)
set_target_properties(zdist_tests PROPERTIES FOLDER "ZYGOTE/Tests")
catch_discover_tests(zdist_tests DISCOVERY_MODE PRE_TEST)
