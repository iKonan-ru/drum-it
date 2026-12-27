cmake_minimum_required(VERSION 3.24)

# только Apple Silicon, macOS 15 и новее
set(CMAKE_OSX_ARCHITECTURES arm64 CACHE STRING "")
set(CMAKE_OSX_DEPLOYMENT_TARGET 15.0 CACHE STRING "")
# библиотека времени выполнения внутри плагина: на Windows ничего доустанавливать не нужно
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(DrumIT VERSION 0.1.0)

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
    core/KickTone.cpp core/Pitch.cpp core/Space.cpp core/TomBalance.cpp core/Tone.cpp)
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

target_sources(DrumIT PRIVATE plugin/Parameters.cpp plugin/Processor.cpp)
target_compile_definitions(DrumIT PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(DrumIT
    PRIVATE
        drumit_core
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# JUCE подписывает плагин до того, как добавит moduleinfo.json, и подпись становится недействительной
if(APPLE)
    add_custom_command(TARGET DrumIT_VST3 POST_BUILD
        COMMAND codesign --force --sign - "$<TARGET_BUNDLE_DIR:DrumIT_VST3>"
        VERBATIM)
endif()
