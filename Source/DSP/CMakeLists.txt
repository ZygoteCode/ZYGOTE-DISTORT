# zdist_dsp: every piece of signal processing lives here, independent of JUCE and of any GUI.
# The plugin, the offline tools and the tests all link this one library.

add_library(zdist_dsp STATIC
    Core/DspInfo.cpp
    Core/Fft.cpp
    Chords/ResonatorKernel.cpp
    Chords/ChordSplitter.cpp
    Filters/PartitionedConvolver.cpp
    Filters/Cabinet.cpp
    Nonlinear/Shapers.cpp
    Oversampling/FirKernels.cpp
    Oversampling/Oversampler.cpp
    Modules/ModuleBase.cpp
    Modules/DistortionModule.cpp
    Modules/DriverModule.cpp
    Modules/ExciterModule.cpp
    Modules/SaturatorModule.cpp
    Engine/EngineParams.cpp
    Engine/ParamTable.cpp
    Engine/Modulation.cpp
    Engine/BandWorkers.cpp
    Engine/ModuleGroup.cpp
    Engine/ZhiaEngine.cpp
    Engine/ZhiaEngineChords.cpp
    ZHIA/Perception.cpp
    Assist/Probe.cpp
    Assist/Adapt.cpp
    Assist/TasteModel.cpp
    Assist/Listen.cpp
)

target_include_directories(zdist_dsp PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_compile_features(zdist_dsp PUBLIC cxx_std_20)
zygote_apply_compiler_options(zdist_dsp)
set_target_properties(zdist_dsp PROPERTIES FOLDER "ZYGOTE")

# AVX2 kernels for the oversampling filters and the Clean Chords resonators (selected at run time;
# SSE2 otherwise).
if (CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|x86_64|amd64)$")
    target_sources(zdist_dsp PRIVATE Oversampling/FirKernelsAvx2.cpp Chords/ResonatorKernelAvx2.cpp)
    target_compile_definitions(zdist_dsp PRIVATE ZD_HAVE_AVX2_KERNELS=1)
    if (MSVC)
        set_source_files_properties(Oversampling/FirKernelsAvx2.cpp Chords/ResonatorKernelAvx2.cpp PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
    else()
        set_source_files_properties(Oversampling/FirKernelsAvx2.cpp Chords/ResonatorKernelAvx2.cpp PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma")
    endif()
endif()
