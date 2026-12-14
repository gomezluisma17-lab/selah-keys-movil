cmake_minimum_required(VERSION 3.22)
project(SelahKeysMovil VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Qué compilar: la app (iPad; más adelante Android) y/o la prueba del motor (sin pantalla ni audio)
option(TEV_BUILD_APP   "Compilar la app" ON)
option(TEV_BUILD_TESTS "Compilar la prueba del motor" OFF)

# JUCE: usa la carpeta JUCE/ si existe; si no, la descarga (versión fija)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    add_subdirectory(JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.10
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# Marca: "selah" (Selah Keys, para la iglesia) o "sonuskey" (Sonuskey, proyectos personales)
set(TEV_BRAND "selah" CACHE STRING "Marca a compilar: selah o sonuskey")
if(TEV_BRAND STREQUAL "sonuskey")
    set(TEV_PRODUCT "Sonuskey")
    set(TEV_BUNDLE "org.luis.sonuskey.movil")
    set(TEV_ICON "${CMAKE_CURRENT_SOURCE_DIR}/resources/sonuskey-512.png")
else()
    set(TEV_PRODUCT "Selah Keys")
    set(TEV_BUNDLE "org.esenciaband.selahkeys.movil")
    set(TEV_ICON "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon-512.png")
endif()
set(TEV_BUILD_NUMBER "1" CACHE STRING "Número de compilación (TestFlight exige que suba en cada envío)")

set(TEV_CORE_SOURCES
    Source/core/Engine.cpp
    Source/core/SoundFont.cpp)

set(TEV_JUCE_DEFS
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_PLUGINHOST_VST3=0
    JUCE_PLUGINHOST_AU=0)

if(TEV_BUILD_APP)
    juce_add_gui_app(SelahKeysMovil
        PRODUCT_NAME "${TEV_PRODUCT}"
        COMPANY_NAME "Luis"
        BUNDLE_ID "${TEV_BUNDLE}"
        VERSION ${PROJECT_VERSION}
        BUILD_VERSION ${TEV_BUILD_NUMBER}
        ICON_BIG "${TEV_ICON}"
        NEEDS_WEB_BROWSER TRUE
        # iPad
        TARGETED_DEVICE_FAMILY "2"
        IPAD_SCREEN_ORIENTATIONS UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
        IPHONE_SCREEN_ORIENTATIONS UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
        REQUIRES_FULL_SCREEN TRUE
        STATUS_BAR_HIDDEN TRUE
        BACKGROUND_AUDIO_ENABLED TRUE
        FILE_SHARING_ENABLED TRUE
        DOCUMENT_BROWSER_ENABLED TRUE
        MICROPHONE_PERMISSION_ENABLED FALSE
        LOCAL_NETWORK_PERMISSION_ENABLED TRUE
        LOCAL_NETWORK_PERMISSION_TEXT "Para conectar TouchOSC u otros equipos por la sesión de red MIDI."
        PLIST_TO_MERGE "<plist><dict><key>NSBonjourServices</key><array><string>_apple-midi._udp</string></array><key>ITSAppUsesNonExemptEncryption</key><false/></dict></plist>")

    juce_generate_juce_header(SelahKeysMovil)
    juce_add_binary_data(TevUi SOURCES ui/index.html ui/icon.svg)

    target_sources(SelahKeysMovil PRIVATE Source/Main.cpp ${TEV_CORE_SOURCES})
    if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
        target_sources(SelahKeysMovil PRIVATE Source/platform/Platform_ios.mm)
        set_target_properties(SelahKeysMovil PROPERTIES
            XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET "15.0"
            XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "2")
    else()
        target_sources(SelahKeysMovil PRIVATE Source/platform/Platform_other.cpp)
    endif()
    if(TEV_BRAND STREQUAL "sonuskey")
        target_compile_definitions(SelahKeysMovil PRIVATE TEV_SONUSKEY=1)
    endif()

    target_compile_definitions(SelahKeysMovil PRIVATE ${TEV_JUCE_DEFS} JUCE_WEB_BROWSER=1
        JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:SelahKeysMovil,JUCE_PRODUCT_NAME>"
        JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:SelahKeysMovil,JUCE_VERSION>")

    target_link_libraries(SelahKeysMovil
        PRIVATE
            TevUi
            juce::juce_audio_utils
            juce::juce_dsp
            juce::juce_gui_extra
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endif()

if(TEV_BUILD_TESTS)
    juce_add_console_app(EngineTest PRODUCT_NAME "EngineTest")
    target_sources(EngineTest PRIVATE tests/EngineTest.cpp ${TEV_CORE_SOURCES})
    target_compile_definitions(EngineTest PRIVATE ${TEV_JUCE_DEFS} JUCE_WEB_BROWSER=0)
    target_link_libraries(EngineTest
        PRIVATE
            juce::juce_audio_devices
            juce::juce_audio_formats
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
endif()
