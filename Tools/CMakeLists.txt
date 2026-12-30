# zdist_render: offline renderer used by the Python measurement harness and the preset authoring script.
add_executable(zdist_render
    RenderTool/Main.cpp
    RenderTool/WavFile.cpp
)
target_link_libraries(zdist_render PRIVATE zdist_dsp)
zygote_apply_compiler_options(zdist_render)
set_target_properties(zdist_render PROPERTIES FOLDER "ZYGOTE")

# zdist_features: the ZHIA source classifier over a list of files (training and evaluation data).
add_executable(zdist_features
    FeatureTool/Main.cpp
    RenderTool/WavFile.cpp
)
target_include_directories(zdist_features PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(zdist_features PRIVATE zdist_dsp)
zygote_apply_compiler_options(zdist_features)
set_target_properties(zdist_features PROPERTIES FOLDER "ZYGOTE")

# zdist_perf: CPU cost measurement of the engine.
add_executable(zdist_perf PerfTool/Main.cpp)
target_link_libraries(zdist_perf PRIVATE zdist_dsp)
zygote_apply_compiler_options(zdist_perf)
set_target_properties(zdist_perf PROPERTIES FOLDER "ZYGOTE")

# zdist_host_render: any VST3 plugin over a WAV file (comparison and blind-test kit).
if (ZYGOTE_BUILD_PLUGIN)
    add_executable(zdist_host_render HostRenderTool/Main.cpp RenderTool/WavFile.cpp)
    target_include_directories(zdist_host_render PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_definitions(zdist_host_render PRIVATE
        JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=0)
    target_link_libraries(zdist_host_render PRIVATE juce::juce_audio_processors juce::juce_recommended_config_flags)
    set_target_properties(zdist_host_render PROPERTIES FOLDER "ZYGOTE")
endif()

# zdist_ui_snapshot: renders the editor off-screen to a PNG (UI review without a host).
if (ZYGOTE_BUILD_PLUGIN AND TARGET zdist_plugin_shared)
    add_executable(zdist_ui_snapshot UISnapshot/Main.cpp)
    target_link_libraries(zdist_ui_snapshot PRIVATE zdist_plugin_shared)
    set_target_properties(zdist_ui_snapshot PROPERTIES FOLDER "ZYGOTE")
endif()

# zdist_assist: ADAPT and LISTEN on a WAV file (measurements and tests of the search).
add_executable(zdist_assist AssistTool/Main.cpp RenderTool/WavFile.cpp)
target_include_directories(zdist_assist PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(zdist_assist PRIVATE zdist_dsp)
zygote_apply_compiler_options(zdist_assist)
set_target_properties(zdist_assist PROPERTIES FOLDER "ZYGOTE")
