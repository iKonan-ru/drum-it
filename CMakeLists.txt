cmake_minimum_required(VERSION 3.24)

# macOS 15 и новее; x86_64 - для Cubase, запущенного через Rosetta, и для Mac с Intel
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
set(CMAKE_OSX_DEPLOYMENT_TARGET 15.0 CACHE STRING "")
# библиотека времени выполнения внутри плагина: на Windows ничего доустанавливать не нужно
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# X.Y.Z или X.Y.Z-beta.N; меняет tools/release.sh. DAW показывает только числа
set(DRUMIT_VERSION 1.0.0-beta.5)
string(REGEX REPLACE "-.*" "" DRUMIT_NUMBERS "${DRUMIT_VERSION}")
project(DrumIT VERSION ${DRUMIT_NUMBERS})

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)

include(FetchContent)
# JUCE 9.0.7
FetchContent_Declare(JUCE
    URL https://github.com/juce-framework/JUCE/archive/ae9ad0d7bc5f7a96d11c69b23c1560132aadb99a.tar.gz)
FetchContent_MakeAvailable(JUCE)

# обработка звука: без JUCE, чтобы её же использовал прогон WAV без DAW
add_library(drumit_core STATIC core/AutoGain.cpp core/DynamicBand.cpp core/Dynamics.cpp core/Engine.cpp
    core/HitLevel.cpp core/KickTone.cpp core/Layers.cpp core/Pitch.cpp core/SnareRing.cpp core/Sound.cpp core/Space.cpp
    core/Squeeze.cpp core/TomBalance.cpp core/Tone.cpp core/Trigger.cpp)
# SYSTEM: у плагина строже предупреждения JUCE, ядро проверяется своими
target_include_directories(drumit_core PRIVATE core)
target_include_directories(drumit_core SYSTEM INTERFACE core)
set_target_properties(drumit_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_options(drumit_core PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall;-Wextra;-Wconversion>)

# коды производителя и плагина после первого релиза не менять: по ним DAW находит плагин в проекте
juce_add_plugin(DrumIT
    PRODUCT_NAME DrumIT
    COMPANY_NAME Miligany
    BUNDLE_ID com.miligany.drumit
    PLUGIN_MANUFACTURER_CODE Mlgn
    PLUGIN_CODE Drit
    FORMATS VST3
    VST3_CATEGORIES Fx Dynamics)

juce_add_binary_data(DrumITAssets HEADER_NAME BinaryData.h NAMESPACE BinaryData SOURCES
    design/dark/body2.jpg design/dark/body4.jpg design/dark/plain2.jpg design/dark/plain4.jpg
    plugin/assets/light.bin plugin/assets/OpenSans-Light.ttf plugin/assets/OpenSans-Regular.ttf
    plugin/assets/OpenSans-SemiBold.ttf)
set_target_properties(DrumITAssets PROPERTIES POSITION_INDEPENDENT_CODE ON)

target_sources(DrumIT PRIVATE plugin/Parameters.cpp plugin/Presets.cpp plugin/Processor.cpp plugin/SampleFile.cpp
    plugin/Samples.cpp plugin/Updates.cpp plugin/ui/Artwork.cpp plugin/ui/Controls.cpp plugin/ui/Editor.cpp plugin/ui/Graphs.cpp plugin/ui/LayerPanel.cpp
    plugin/ui/Theme.cpp)
# русские подсказки в исходниках
target_compile_options(DrumIT PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
target_compile_definitions(DrumIT PRIVATE DRUMIT_VERSION="${DRUMIT_VERSION}")
target_compile_definitions(DrumIT PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(DrumIT
    PRIVATE
        drumit_core
        DrumITAssets
        juce::juce_audio_utils
        juce::juce_cryptography
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# прогон WAV через обработку без DAW; собирается отдельно: cmake --build build --target drumit-render
juce_add_console_app(drumit-render PRODUCT_NAME drumit-render)
target_sources(drumit-render PRIVATE tools/render.cpp plugin/SampleFile.cpp)
target_include_directories(drumit-render PRIVATE plugin)
target_compile_options(drumit-render PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
target_compile_definitions(drumit-render PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(drumit-render PRIVATE drumit_core juce::juce_audio_formats juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
set_target_properties(drumit-render PROPERTIES EXCLUDE_FROM_ALL ON)

# JUCE подписывает плагин до того, как добавит moduleinfo.json, и подпись становится недействительной
if(APPLE)
    add_custom_command(TARGET DrumIT_VST3 POST_BUILD
        COMMAND codesign --force --sign - "$<TARGET_BUNDLE_DIR:DrumIT_VST3>"
        VERBATIM)
endif()
