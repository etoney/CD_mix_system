# Drums: the drums chain of the Castle Danger Mix System (from Makara)
juce_add_plugin(Drums
    COMPANY_NAME "Castle Danger"
    PRODUCT_NAME "Drums"
    BUNDLE_ID com.castledanger.mix.drums
    PLUGIN_MANUFACTURER_CODE Cdgr
    PLUGIN_CODE Mxd1
    FORMATS VST3 AU
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx EQ Dynamics
    AU_MAIN_TYPE kAudioUnitType_Effect)

target_sources(Drums PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_include_directories(Drums PRIVATE Source ${CDMS_SHARED})
target_compile_definitions(Drums PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(Drums
    PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

# offline DSP + Oracle checks (no JUCE)
add_executable(drums_dsp_test test/dsp_test.cpp)
target_include_directories(drums_dsp_test PRIVATE Source)
add_executable(drums_oracle_probe test/oracle_probe.cpp)
target_include_directories(drums_oracle_probe PRIVATE Source)

# headless GUI snapshot (CI renders the editor to a PNG for review)
juce_add_console_app(DrumsSnapshot PRODUCT_NAME "DrumsSnapshot")
target_sources(DrumsSnapshot PRIVATE test/snapshot.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_include_directories(DrumsSnapshot PRIVATE Source ${CDMS_SHARED})
target_compile_definitions(DrumsSnapshot PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 "JucePlugin_VersionString=\"${PROJECT_VERSION}\"")
target_link_libraries(DrumsSnapshot PRIVATE juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)
