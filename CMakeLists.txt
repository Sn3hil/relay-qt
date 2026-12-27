cmake_minimum_required(VERSION 3.22)
project(relay-qt VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(RELAY_BUILD_APP "Build the GUI executable (requires Qt6 Quick/Controls2)" ON)
option(RELAY_BUILD_TESTS "Build headless CTest unit tests" ON)

find_package(Qt6 REQUIRED COMPONENTS Core Network)
if(RELAY_BUILD_TESTS)
  find_package(Qt6 REQUIRED COMPONENTS Test)
endif()

if(RELAY_BUILD_APP)
  find_package(Qt6 QUIET COMPONENTS Quick QuickControls2 Qml Gui OpenGL)
  if(UNIX AND NOT APPLE)
    find_package(Qt6 QUIET COMPONENTS DBus)
  endif()
endif()

find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
  pkg_check_modules(MPV QUIET IMPORTED_TARGET mpv)
endif()

# Pure GUI-free Core Library (Qt6::Core + Qt6::Network ONLY)
add_library(relay_core STATIC
  src/core/Log.h
  src/core/Log.cpp
  src/core/SecretStore.h
  src/core/SecretStore.cpp
  src/core/Config.h
  src/core/Config.cpp
  src/core/KeybindUtils.h
  src/core/KeybindUtils.cpp
  src/core/KeybindConflictDetector.h
  src/core/KeybindConflictDetector.cpp
  src/core/MpvConfigResolver.h
  src/core/MpvConfigResolver.cpp
  src/core/PlaybackState.h
  src/core/PlayerBackend.h
  src/core/PlaybackCoordinator.h
  src/core/PlaybackCoordinator.cpp
  src/core/RelayTypes.h
  src/core/AuthManager.h
  src/core/AuthManager.cpp
  src/core/RelayClient.h
  src/core/RelayClient.cpp
  src/core/LibraryModels.h
  src/core/LibraryModels.cpp
  src/core/ThumbnailCache.h
  src/core/ThumbnailCache.cpp
)
target_include_directories(relay_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(relay_core PUBLIC Qt6::Core Qt6::Network)

# Single-Instance Local IPC (Qt6::Core + Qt6::Network ONLY)
add_library(relay_ipc STATIC
  src/ipc/SingleInstance.h
  src/ipc/SingleInstance.cpp
)
target_include_directories(relay_ipc PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(relay_ipc PUBLIC Qt6::Core Qt6::Network relay_core)

# Platform Integration Seam (Keychain / Secret Service / Idle Inhibition)
set(PLATFORM_SOURCES src/platform/FallbackPlatform.cpp)
set(PLATFORM_LIBS)

if(APPLE)
  enable_language(OBJCXX)
  set(PLATFORM_SOURCES src/platform/MacPlatform.mm)
  list(APPEND PLATFORM_LIBS "-framework Foundation" "-framework AppKit" "-framework Security" "-framework IOKit")
elseif(UNIX)
  set(PLATFORM_SOURCES src/platform/LinuxPlatform.cpp)
  if(Qt6DBus_FOUND)
    list(APPEND PLATFORM_LIBS Qt6::DBus)
    add_compile_definitions(RELAY_HAS_DBUS=1)
  endif()
endif()

if(RELAY_BUILD_APP AND Qt6Gui_FOUND AND Qt6Quick_FOUND AND Qt6QuickControls2_FOUND)
  add_library(relay_platform STATIC
    src/platform/PlatformIntegration.h
    ${PLATFORM_SOURCES}
  )
  target_include_directories(relay_platform PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(relay_platform PUBLIC Qt6::Core Qt6::Gui relay_core ${PLATFORM_LIBS})

  qt_add_executable(relay-qt
    src/main.cpp
  )
  target_link_libraries(relay-qt PRIVATE
    relay_core
    relay_ipc
    relay_platform
    Qt6::Gui
    Qt6::Quick
    Qt6::QuickControls2
  )
  if(MPV_FOUND)
    add_library(relay_player STATIC
      src/player/MpvController.h
      src/player/MpvController.cpp
      src/player/MpvItem.h
      src/player/MpvItem.cpp
    )
    target_include_directories(relay_player PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(relay_player PUBLIC relay_core Qt6::Quick Qt6::OpenGL PkgConfig::MPV)

    add_library(relay_ui STATIC
      src/ui/AppController.h
      src/ui/AppController.cpp
      src/ui/DiskCacheNetworkFactory.h
      src/ui/ThumbImageProvider.h
    )
    target_include_directories(relay_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(relay_ui PUBLIC relay_core relay_player Qt6::Gui Qt6::Quick Qt6::QuickControls2)
    qt_add_resources(relay_ui "relay_qml"
      PREFIX "/relay"
      BASE "src/qml"
      FILES
        src/qml/Main.qml
        src/qml/theme/ThemeTokens.qml
        src/qml/assets/fonts/MaterialSymbolsRounded.ttf
        src/qml/components/MaterialIcon.qml
        src/qml/components/CarouselNavButtons.qml
        src/qml/components/TopNavPill.qml
        src/qml/components/ToastBanner.qml
        src/qml/components/PosterCard.qml
        src/qml/components/RoundedImage.qml
        src/qml/components/SelectVersionDialog.qml
        src/qml/components/PluginSettingsForm.qml
        src/qml/views/SplashView.qml
        src/qml/views/AuthView.qml
        src/qml/views/BrowseView.qml
        src/qml/views/MovieDetailsView.qml
        src/qml/views/ShowDetailsView.qml
        src/qml/views/SettingsView.qml
        src/qml/views/settings/SettingsAccountPane.qml
        src/qml/views/settings/SettingsMpvPane.qml
        src/qml/views/settings/SettingsKeybindsPane.qml
        src/qml/views/settings/SettingsAppearancePane.qml
        src/qml/views/settings/SettingsPluginsPane.qml
        src/qml/player/PlayerView.qml
        src/qml/player/PlayerOsd.qml
    )

    add_library(relay_plugins STATIC
      src/plugins/PluginTypes.h
      src/plugins/PluginTypes.cpp
      src/plugins/PluginBridge.h
      src/plugins/PluginBridge.cpp
      src/plugins/ThemeManager.h
      src/plugins/ThemeManager.cpp
      src/plugins/PluginManager.h
      src/plugins/PluginManager.cpp
      src/plugins/SyncplayClient.h
      src/plugins/SyncplayClient.cpp
    )
    target_include_directories(relay_plugins PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_definitions(relay_plugins PRIVATE
      RELAY_BUILTIN_PLUGINS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/plugins"
    )
    target_link_libraries(relay_plugins PUBLIC relay_core relay_player relay_ui Qt6::Qml Qt6::Network)

    target_link_libraries(relay-qt PRIVATE relay_player relay_ui relay_plugins)
    target_compile_definitions(relay-qt PRIVATE RELAY_HAS_LIBMPV=1)
  endif()

  if(APPLE)
    set(MACOSX_BUNDLE_EXECUTABLE_NAME "Relay")
    set(MACOSX_BUNDLE_BUNDLE_NAME "Relay")
    set(MACOSX_BUNDLE_GUI_IDENTIFIER "dev.relay.client")
    set(MACOSX_BUNDLE_ICON_FILE "Relay.icns")
    set(RELAY_MACOS_ICON "${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/Relay.icns")
    set_source_files_properties("${RELAY_MACOS_ICON}" PROPERTIES
      MACOSX_PACKAGE_LOCATION "Resources"
    )
    target_sources(relay-qt PRIVATE "${RELAY_MACOS_ICON}")
    set(RELAY_MACOS_CODESIGN_IDENTITY "-" CACHE STRING "macOS code signing identity (- for ad-hoc)")
    set_target_properties(relay-qt PROPERTIES
      MACOSX_BUNDLE TRUE
      OUTPUT_NAME "Relay"
      MACOSX_BUNDLE_BUNDLE_NAME "${MACOSX_BUNDLE_BUNDLE_NAME}"
      MACOSX_BUNDLE_GUI_IDENTIFIER "${MACOSX_BUNDLE_GUI_IDENTIFIER}"
      MACOSX_BUNDLE_ICON_FILE "${MACOSX_BUNDLE_ICON_FILE}"
      MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/Info.plist.in"
    )
  endif()

  include(GNUInstallDirs)
  install(TARGETS relay-qt
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  )
  if(APPLE)
    install(DIRECTORY plugins/ DESTINATION "Relay.app/Contents/Resources/plugins")
  else()
    install(DIRECTORY plugins/ DESTINATION "${CMAKE_INSTALL_DATADIR}/relay-qt/plugins")
    install(FILES packaging/linux/dev.relay.client.desktop
            DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
    install(FILES packaging/relay.svg
            DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps"
            RENAME dev.relay.client.svg)
  endif()
  if(APPLE)
    if(COMMAND qt_generate_deploy_script)
      if(POLICY QTP0008)
        qt_policy(SET QTP0008 NEW)
      endif()
      qt_generate_deploy_script(
        TARGET relay-qt
        OUTPUT_SCRIPT deploy_script
        CONTENT "
qt_deploy_runtime_dependencies(
    EXECUTABLE \"$<TARGET_FILE_NAME:relay-qt>.app\"
    NO_OVERWRITE
    DEPLOY_TOOL_OPTIONS
        \"-qmldir=${CMAKE_CURRENT_SOURCE_DIR}/src/qml\"
        \"-no-codesign\"
)
"
      )
    else()
      qt_generate_deploy_app_script(
        TARGET relay-qt
        OUTPUT_SCRIPT deploy_script
        NO_UNSUPPORTED_PLATFORM_ERROR
        DEPLOY_TOOL_OPTIONS
          "-qmldir=${CMAKE_CURRENT_SOURCE_DIR}/src/qml"
          "-no-codesign"
      )
    endif()
    install(SCRIPT ${deploy_script})
    # macdeployqt's per-binary codesign + -always-overwrite adds ~7 minutes across
    # 130+ Qt/libmpv binaries; use NO_OVERWRITE and a single ad-hoc bundle sign.
    install(CODE "
      execute_process(
        COMMAND codesign --force --deep --sign \"${RELAY_MACOS_CODESIGN_IDENTITY}\" \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/Relay.app\"
        RESULT_VARIABLE _relay_codesign_rc
      )
      if(NOT _relay_codesign_rc EQUAL 0)
        message(FATAL_ERROR \"codesign failed with exit code \${_relay_codesign_rc}\")
      endif()
    ")
  elseif(WIN32)
    qt_generate_deploy_app_script(
      TARGET relay-qt
      OUTPUT_SCRIPT deploy_script
      NO_UNSUPPORTED_PLATFORM_ERROR
    )
    install(SCRIPT ${deploy_script})
  endif()
else()
  message(STATUS "Qt6 Quick/QuickControls2 not found or RELAY_BUILD_APP=OFF; skipping relay-qt GUI target (core + tests still enabled)")
endif()

if(RELAY_BUILD_TESTS)
  enable_testing()

  function(add_relay_unit_test target_name source_file)
    add_executable(${target_name} ${source_file})
    target_link_libraries(${target_name} PRIVATE relay_core relay_ipc Qt6::Test)
    add_test(NAME ${target_name} COMMAND ${target_name})
    set_tests_properties(${target_name} PROPERTIES
      ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
  endfunction()

  add_relay_unit_test(test_config test/unit/test_config.cpp)
  add_relay_unit_test(test_mpv_config_resolver test/unit/test_mpv_config_resolver.cpp)
  add_relay_unit_test(test_playback_state test/unit/test_playback_state.cpp)
  add_relay_unit_test(test_auth_and_client test/unit/test_auth_and_client.cpp)
  add_relay_unit_test(test_single_instance test/unit/test_single_instance.cpp)
  add_relay_unit_test(test_playback_coordinator test/unit/test_playback_coordinator.cpp)

  if(TARGET relay_player)
    add_executable(test_mpv_controller test/unit/test_mpv_controller.cpp)
    target_link_libraries(test_mpv_controller PRIVATE relay_player relay_core Qt6::Test)
    add_test(NAME test_mpv_controller COMMAND test_mpv_controller)
    set_tests_properties(test_mpv_controller PROPERTIES
      ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
  endif()

  if(TARGET relay_ui)
    add_executable(test_qml_smoke test/unit/test_qml_smoke.cpp)
    target_link_libraries(test_qml_smoke PRIVATE relay_plugins relay_ui relay_player relay_core Qt6::QuickControls2 Qt6::Test)
    add_test(NAME test_qml_smoke COMMAND test_qml_smoke)
    set_tests_properties(test_qml_smoke PROPERTIES
      ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
  endif()

  if(TARGET relay_plugins)
    add_executable(test_plugins_and_themes test/unit/test_plugins_and_themes.cpp)
    target_link_libraries(test_plugins_and_themes PRIVATE relay_plugins relay_ui relay_player relay_core Qt6::Test)
    add_test(NAME test_plugins_and_themes COMMAND test_plugins_and_themes)
    set_tests_properties(test_plugins_and_themes PROPERTIES
      ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )

    add_executable(test_syncplay_client test/unit/test_syncplay_client.cpp)
    target_link_libraries(test_syncplay_client PRIVATE relay_plugins relay_ui relay_player relay_core Qt6::Test)
    add_test(NAME test_syncplay_client COMMAND test_syncplay_client)
    set_tests_properties(test_syncplay_client PROPERTIES
      ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
  endif()
endif()
