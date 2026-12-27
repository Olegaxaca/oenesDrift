cmake_minimum_required(VERSION 3.25)
project(oenesDrift VERSION 0.1.1 LANGUAGES C CXX)

set(vst3sdk_SOURCE_DIR "" CACHE PATH "Path to the VST3 SDK")
if(NOT vst3sdk_SOURCE_DIR)
    message(FATAL_ERROR "Set -Dvst3sdk_SOURCE_DIR=<path to vst3sdk>")
endif()

# Окно плагина собирается на Windows и macOS.
if(WIN32 OR APPLE)
    set(DRIFT_UI ON)
else()
    set(DRIFT_UI OFF)
endif()
set(SMTG_ENABLE_VSTGUI_SUPPORT ${DRIFT_UI} CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES OFF CACHE BOOL "" FORCE)
# Рантайм C++ внутри плагина: у тестеров не понадобится Visual C++ Redistributable.
set(SMTG_USE_STATIC_CRT ON CACHE BOOL "" FORCE)
add_subdirectory(${vst3sdk_SOURCE_DIR} ${PROJECT_BINARY_DIR}/vst3sdk)
smtg_enable_vst3_sdk()

smtg_add_vst3plugin(oenesDrift
    source/synth.cpp
    ${vst3sdk_SOURCE_DIR}/public.sdk/source/vst/vstsinglecomponenteffect.cpp
)
target_link_libraries(oenesDrift PRIVATE sdk)
target_compile_features(oenesDrift PRIVATE cxx_std_17)
if(DRIFT_UI)
    target_compile_definitions(oenesDrift PRIVATE DRIFT_HAS_UI)
    target_link_libraries(oenesDrift PRIVATE vstgui_support)
endif()
if(APPLE)
    smtg_target_set_bundle(oenesDrift
        BUNDLE_IDENTIFIER "com.oenes.drift"
        COMPANY_NAME "oenes"
    )
endif()
