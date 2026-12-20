# zdist_dsp: every piece of signal processing lives here, independent of JUCE and of any GUI.
# The plugin, the offline tools and the tests all link this one library.

add_library(zdist_dsp STATIC
    Core/DspInfo.cpp
    Nonlinear/Shapers.cpp
    Oversampling/Oversampler.cpp
    Modules/ModuleBase.cpp
    Modules/DistortionModule.cpp
    Modules/DriverModule.cpp
    Modules/ExciterModule.cpp
    Modules/SaturatorModule.cpp
    Engine/EngineParams.cpp
    Engine/ParamTable.cpp
    Engine/ModuleGroup.cpp
    Engine/ZhiaEngine.cpp
)

target_include_directories(zdist_dsp PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_compile_features(zdist_dsp PUBLIC cxx_std_20)
zygote_apply_compiler_options(zdist_dsp)
set_target_properties(zdist_dsp PROPERTIES FOLDER "ZYGOTE")
