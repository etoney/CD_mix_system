# Vocals: the vocals chain of the Castle Danger Mix System (from Siren)
juce_add_plugin(Vocals
    COMPANY_NAME "Castle Danger"
    PRODUCT_NAME "Vocals"
    BUNDLE_ID com.castledanger.mix.vocals
    PLUGIN_MANUFACTURER_CODE Cdgr
    PLUGIN_CODE Mxv1
    FORMATS VST3 AU
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx EQ Dynamics
    AU_MAIN_TYPE kAudioUnitType_Effect)

target_sources(Vocals PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_include_directories(Vocals PRIVATE Source ${CDMS_SHARED})
target_compile_definitions(Vocals PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(Vocals
    PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

# offline DSP + Oracle checks (no JUCE)
add_executable(vocals_dsp_test test/dsp_test.cpp)
target_include_directories(vocals_dsp_test PRIVATE Source)
add_executable(vocals_oracle_probe test/oracle_probe.cpp)
target_include_directories(vocals_oracle_probe PRIVATE Source)

# headless GUI snapshot (CI renders the editor to a PNG for review)
juce_add_console_app(VocalsSnapshot PRODUCT_NAME "VocalsSnapshot")
target_sources(VocalsSnapshot PRIVATE test/snapshot.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_include_directories(VocalsSnapshot PRIVATE Source ${CDMS_SHARED})
target_compile_definitions(VocalsSnapshot PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 "JucePlugin_VersionString=\"${PROJECT_VERSION}\"")
target_link_libraries(VocalsSnapshot PRIVATE juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)

# Vocals on the real link outside a DAW: Overlord's end-to-end tests drive it (overlord/tests/test_mix_system_e2e.py)
juce_add_console_app(VocalsLinkHost PRODUCT_NAME "VocalsLinkHost")
target_sources(VocalsLinkHost PRIVATE test/linkhost.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_include_directories(VocalsLinkHost PRIVATE Source ${CDMS_SHARED})
target_compile_definitions(VocalsLinkHost PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 "JucePlugin_VersionString=\"${PROJECT_VERSION}\"")
target_link_libraries(VocalsLinkHost PRIVATE juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)
