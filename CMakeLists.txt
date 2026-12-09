cmake_minimum_required(VERSION 3.22)
project(zalos VERSION 1.5.2 LANGUAGES CXX)
option(BUILD_TESTING "Build unit tests" ON)
set(ZALOS_SANITIZE "" CACHE STRING "Sanitizers for every target (for example address;undefined or thread)")
option(ZALOS_COVERAGE "Instrument every target for gcov coverage" OFF)
if(ZALOS_SANITIZE)
    string(REPLACE ";" "," ZALOS_SANITIZE_FLAG "${ZALOS_SANITIZE}")
    add_compile_options(-fsanitize=${ZALOS_SANITIZE_FLAG} -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=${ZALOS_SANITIZE_FLAG})
endif()
if(ZALOS_COVERAGE)
    add_compile_options(--coverage -O0 -g)
    add_link_options(--coverage)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-ffunction-sections -fdata-sections -fstack-protector-strong)
    if(CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo)$")
        add_compile_options(-U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=2)
    endif()
    add_link_options(-Wl,--gc-sections)
    find_program(ZALOS_MOLD_LINKER mold)
    if(ZALOS_MOLD_LINKER)
        include(CheckLinkerFlag)
        check_linker_flag(CXX "-fuse-ld=mold" zalos_mold_ok)
        if(zalos_mold_ok)
            add_link_options(-fuse-ld=mold)
        endif()
    endif()
endif()

if(NOT "$ENV{ZALOS_EMULATED}" STREQUAL "1"
   AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$"
   AND CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo)$")
    include(CheckIPOSupported)
    check_ipo_supported(RESULT zalos_ipo_ok)
    if(zalos_ipo_ok)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
    endif()
endif()

if(ANDROID)
    add_compile_definitions(ZALOS_PLATFORM_ANDROID)
endif()

set(ZALOS_QT_COMPONENTS Core Gui Qml Quick QuickTemplates2 Network Svg Sql WebSockets Multimedia)
if(ANDROID)
    # QFileDialog (native SAF picker) lives in Widgets
    list(APPEND ZALOS_QT_COMPONENTS Widgets)
else()
    list(APPEND ZALOS_QT_COMPONENTS DBus)
endif()
find_package(Qt6 6.8 REQUIRED COMPONENTS ${ZALOS_QT_COMPONENTS})
qt_standard_project_setup()

find_package(OpenSSL REQUIRED)
find_package(ZLIB REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(LZMA REQUIRED liblzma)
pkg_check_modules(ZSTD REQUIRED IMPORTED_TARGET libzstd)

include(CheckIncludeFileCXX)
if(ANDROID)
    set(ZALOS_ANDROID_PREFIX "/opt/zalos-android-sysroot" CACHE PATH "Prefix of the prebuilt Android dependency sysroot")
    set(CMAKE_REQUIRED_INCLUDES "${ZALOS_ANDROID_PREFIX}/include")
    include_directories(SYSTEM "${ZALOS_ANDROID_PREFIX}/include")
    link_directories("${ZALOS_ANDROID_PREFIX}/lib")
endif()
check_include_file_cxx(wels/codec_api.h ZALOS_HAVE_OPENH264)
if(ZALOS_HAVE_OPENH264)
    add_compile_definitions(ZALOS_HAVE_OPENH264)
else()
    message(WARNING "OpenH264 headers (wels/codec_api.h) not found: call video will be unavailable")
endif()


if(ANDROID)
    set(ZALOS_TRAY_SRC src/core/platform/android/system_tray_android.cpp)
    set(ZALOS_MEDIA_CONTROLS_SRC src/core/platform/android/media_controls_android.cpp)
    set(ZALOS_NOTIFICATIONS_SRC src/core/platform/android/desktop_notifications_android.cpp)
    set(ZALOS_FILE_PICKER_SRC src/core/platform/android/file_picker_android.cpp)
    set(ZALOS_PORTALS_SRC src/core/platform/android/portals_android.cpp
                          src/core/platform/android/android_platform.cpp
                          src/core/platform/android/android_bridge.cpp)
    set(ZALOS_SCREENSHOT_SRC src/core/platform/screenshot_service.h src/core/platform/screenshot_service.cpp)
else()
    set(ZALOS_TRAY_SRC src/core/platform/system_tray.cpp)
    set(ZALOS_MEDIA_CONTROLS_SRC src/core/platform/media_controls.cpp)
    set(ZALOS_NOTIFICATIONS_SRC src/core/platform/desktop_notifications.cpp)
    set(ZALOS_FILE_PICKER_SRC src/core/platform/file_picker.cpp)
    set(ZALOS_PORTALS_SRC src/core/call/portal_screen_cast.cpp
                                                                      src/core/platform/browser_session_reader.cpp)
    set(ZALOS_SCREENSHOT_SRC src/core/platform/screenshot_service.h src/core/platform/screenshot_service.cpp)
endif()

include(GNUInstallDirs)

set(ZALOS_COMMON_SOURCES
    src/core/crypto/db_cross.h
    src/core/crypto/db_cross.cpp
    src/core/fs/file_utils.h
    src/core/fs/file_utils.cpp
    src/core/media/media_utils.h
    src/core/media/media_utils.cpp
    src/core/call/zcall_engine.h
    src/core/call/zcall_engine.cpp
    src/core/call/camera_sender.h
    src/core/call/camera_sender.cpp
    src/core/call/h264_codec.h
    src/core/call/h264_codec.cpp
    src/core/call/peer_video.h
    src/core/call/peer_video.cpp
    src/core/call/portal_screen_cast.h
    ${ZALOS_PORTALS_SRC}
    src/core/platform/single_instance.h
    src/core/platform/single_instance.cpp
    src/core/network/message_scheduler.h
    src/core/network/message_scheduler.cpp
    src/core/media/voice_recorder.h
    src/core/media/voice_recorder.cpp
    src/core/media/voice_playback.h
    src/core/media/voice_playback.cpp
    src/core/platform/shortcut_map.h
    src/core/platform/shortcut_map.cpp
    src/core/platform/wheel_boost.h
    src/core/platform/wheel_boost.cpp
    src/core/platform/swipe_back.h
    src/core/platform/swipe_back.cpp
    src/core/platform/wheel_zoom.h
    src/core/platform/wheel_zoom.cpp
    src/core/platform/middle_autoscroll.h
    src/core/platform/middle_autoscroll.cpp
    src/core/platform/input_activity.h
    src/core/platform/input_activity.cpp
    src/core/platform/input_method_control.h
    src/core/platform/input_method_control.cpp
    src/core/platform/app_lock.h
    src/core/platform/app_lock.cpp
    src/core/platform/background_portal.h
    src/core/platform/print_portal.h
    src/core/platform/media_controls.h
    ${ZALOS_MEDIA_CONTROLS_SRC}
    src/core/platform/storage_manager.h
    src/core/platform/storage_manager.cpp
    src/core/platform/app_settings.h
    src/core/platform/app_settings.cpp
    src/core/platform/window_frame.h
    src/core/platform/window_frame.cpp
    src/core/network/error_catalog.h
    src/core/network/error_catalog.cpp
    src/core/network/url_policy.h
    src/core/network/url_policy.cpp
    src/core/network/guarded_network_access_manager.h
    src/core/network/guarded_network_access_manager.cpp
    src/core/network/epoch_time.h
    src/core/network/timeouts.h
    src/core/network/vietqr.h
    src/core/network/vietqr.cpp
    src/core/network/bank_catalog.h
    src/core/network/bank_catalog.cpp
    src/core/network/bank_directory.h
    src/core/network/bank_directory.cpp
    src/core/network/bounded_hash.h
    src/core/network/hidden_chats.h
    src/core/network/hidden_chats.cpp
    src/core/network/deep_link.h
    src/core/network/deep_link.cpp
    src/core/models/message_search_model.h
    src/core/models/message_search_model.cpp
    src/core/models/emoji_catalog.h
    src/core/models/emoji_catalog.cpp
    src/core/models/rich_composer.h
    src/core/models/rich_composer.cpp
    src/core/sync/v2/sync_v2_crypto.cpp
    src/core/sync/v2/sync_v2_frames.cpp
    src/core/network/zalo_crypto.h
    src/core/network/zalo_crypto.cpp
    src/core/network/qr_encoder.h
    src/core/network/qr_encoder.cpp
    src/core/models/list_diff.h
    src/core/models/conversation_model.h
    src/core/models/conversation_model.cpp
    src/core/models/message_model.h
    src/core/models/message_model.cpp
    src/core/models/contact_model.h
    src/core/models/contact_model.cpp
    src/core/models/poll_view.cpp
    src/core/views/label_views.h
    src/core/views/label_views.cpp
    src/core/views/bank_views.h
    src/core/views/bank_views.cpp
    src/core/views/settings_views.h
    src/core/views/settings_views.cpp
    src/core/views/social_views.h
    src/core/views/social_views.cpp
    src/core/views/media_views.h
    src/core/views/media_views.cpp
    src/core/views/message_extra_views.h
    src/core/views/message_extra_views.cpp
    src/core/views/chat_pin_views.h
    src/core/views/chat_pin_views.cpp
    src/core/views/chat_reaction_views.h
    src/core/views/chat_reaction_views.cpp
    src/core/views/chat_suggest_views.h
    src/core/views/chat_suggest_views.cpp
    src/core/views/chat_composer_views.h
    src/core/views/chat_composer_views.cpp
    src/core/platform/browser_session_reader.h
    src/core/platform/system_tray.h
    ${ZALOS_TRAY_SRC}
    src/core/platform/sound_engine.h
    src/core/platform/sound_engine.cpp
    src/core/platform/render_profile.cpp
    src/core/platform/vulkan_probe.h
    src/core/platform/vulkan_probe.cpp
    src/core/platform/multimedia_support.cpp
    src/core/platform/app_updater.cpp
    src/core/platform/avatar_image_provider.h
    src/core/platform/avatar_image_provider.cpp
    src/core/offline/pc_backup.h
    src/core/offline/pc_backup.cpp
)

add_library(zalos_core_common STATIC ${ZALOS_COMMON_SOURCES})
if(ANDROID)
    set_target_properties(zalos_core_common PROPERTIES AUTOUIC OFF)
endif()
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(zalos_core_common PRIVATE $<$<CONFIG:Release>:-Os>)
endif()
target_include_directories(zalos_core_common PUBLIC
    src/core/models src/core/call src/core/offline src/core/network src/core/platform src/core/media
    src
    src/core
    ${LZMA_INCLUDE_DIRS}
)
target_compile_definitions(zalos_core_common PRIVATE ZALOS_APP_VERSION="${PROJECT_VERSION}")
target_precompile_headers(zalos_core_common PRIVATE src/core/pch.h)
qt_extract_metatypes(zalos_core_common)
if(NOT ANDROID)
    list(APPEND ZALOS_LINK_DBUS Qt6::DBus)
endif()
target_link_libraries(zalos_core_common PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickTemplates2
    Qt6::Network
    Qt6::Svg
    Qt6::Sql
    Qt6::WebSockets
    Qt6::Multimedia
    OpenSSL::Crypto
    ZLIB::ZLIB
    ${LZMA_LIBRARIES}
    PkgConfig::ZSTD
    ${CMAKE_DL_LIBS}
    ${ZALOS_LINK_DBUS}
)

set(ZALOS_APP_SOURCES
    src/core/call/call_bridge.h
    src/core/call/call_bridge.cpp
    src/core/call/call_views.h
    src/core/call/call_views.cpp
    src/core/platform/desktop_notifications.h
    ${ZALOS_NOTIFICATIONS_SRC}
    src/core/media/software_video_item.h
    src/core/media/software_video_item.cpp
    src/core/network/service_hooks.h
    src/core/network/group_admin.h
    src/core/network/group_admin.cpp
    src/core/network/label_manager.h
    src/core/network/label_manager.cpp
    src/core/network/business_tools.h
    src/core/network/business_tools.cpp
    src/core/platform/ui_state.h
    src/core/platform/ui_state.cpp
    ${ZALOS_SCREENSHOT_SRC}
    src/core/network/sticker_store.h
    src/core/network/sticker_store.cpp
    src/core/network/pin_board.h
    src/core/network/pin_board.cpp
    src/core/sync/mobile_history_sync.cpp
    src/core/offline/offline_store.h
    src/core/offline/offline_store.cpp
    src/core/offline/media_archive.h
    src/core/offline/media_archive.cpp
    src/core/offline/data_transfer.h
    src/core/offline/data_transfer.cpp
    src/core/offline/pc_backup_store.cpp
    src/core/network/zalo_api_client.h
    src/core/network/zalo_api_client.cpp
    src/core/network/zalo_session.h
    src/core/network/zalo_session.cpp
    src/core/network/zalo_session_api.cpp
    src/core/network/zalo_session_realtime.cpp
    src/core/network/zalo_client.h
    src/core/network/zalo_client.cpp
    src/core/network/zalo_client_messages.cpp
    src/core/network/zalo_client_files.cpp
    src/core/network/zalo_client_message_helpers.cpp
    src/core/network/zalo_client_threads.cpp
    src/core/network/zalo_client_sync.cpp
    src/core/network/zalo_client_cache.cpp
    src/core/network/zalo_client_conversations.cpp
    src/core/network/zalo_client_profile.cpp
    src/core/network/update_controller.h
    src/core/network/update_controller.cpp
    src/core/network/zalo_client_social.cpp
    src/core/network/zalo_client_polls.cpp
    src/core/platform/theme_manager.h
    src/core/platform/theme_manager.cpp
    src/core/platform/text_utils.cpp
    src/core/platform/icon_image_provider.h
    src/core/platform/qr_image_provider.h
    src/core/platform/qr_image_provider.cpp
    src/core/platform/icon_image_provider.cpp
    src/core/platform/dependency_report.cpp
    src/core/platform/file_picker.h
    ${ZALOS_FILE_PICKER_SRC}
    src/core/platform/qml_singletons.h
)

if(ANDROID)
endif()
qt_add_library(zalos_app STATIC ${ZALOS_APP_SOURCES})
if(ANDROID)
    set_target_properties(zalos_app PROPERTIES AUTOUIC OFF)
endif()
set_target_properties(zalos_app PROPERTIES INTERPROCEDURAL_OPTIMIZATION OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(zalos_app PRIVATE $<$<CONFIG:Release>:-Os>)
endif()

set_source_files_properties(src/qml/common/Theme.qml src/qml/common/I18n.qml src/qml/common/ImageViewerState.qml src/qml/common/UiWindow.qml src/qml/common/MediaSource.qml src/qml/common/JsonField.qml
    PROPERTIES
        QT_QML_SINGLETON_TYPE TRUE
)

set(ZALOS_QML_MODULE_OPTIONS)
if(NOT BUILD_TESTING AND Qt6_VERSION VERSION_GREATER_EQUAL 6.10)
    list(APPEND ZALOS_QML_MODULE_OPTIONS DISCARD_QML_CONTENTS)
endif()

file(GLOB ZALOS_BANK_LOGOS CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/assets/banks/*.png")
qt_add_qml_module(zalos_app
    URI Zalos
    VERSION 1.0
    CLASS_NAME ZalosPlugin
    DEPENDENCIES QtQuick
    ${ZALOS_QML_MODULE_OPTIONS}
    QML_FILES
        src/qml/Main.qml
        src/qml/sidebar/NavigationRail.qml
        src/qml/sidebar/Sidebar.qml
        src/qml/sidebar/ConversationRow.qml
        src/qml/auth/WelcomeArea.qml
        src/qml/chat/ChatArea.qml
        src/qml/chat/ChatSuggestPopup.qml
        src/qml/chat/ChatComposerToolbar.qml
        src/qml/chat/ComposerSendButtons.qml
        src/qml/chat/ChatHeaderBar.qml
        src/qml/chat/ChatPinOverlay.qml
        src/qml/chat/ChatSearchBar.qml
        src/qml/chat/ChatMessageRow.qml
        src/qml/chat/ChatQuickMessagePopup.qml
        src/qml/chat/DrawingBackgroundPopup.qml
        src/qml/chat/ChatReminderPopup.qml
        src/qml/chat/ChatMessageMenu.qml
        src/qml/chat/ChatContactCard.qml
        src/qml/chat/ChatLinkCard.qml
        src/qml/chat/ChatBankCard.qml
        src/qml/chat/ChatLocationCard.qml
        src/qml/chat/ChatVoiceCard.qml
        src/qml/chat/ChatCallCard.qml
        src/qml/common/Theme.qml
        src/qml/common/UiWindow.qml
        src/qml/auth/LoginView.qml
        src/qml/settings/SettingsModal.qml
        src/qml/settings/SettingsStorageTab.qml
        src/qml/settings/SettingsSyncTab.qml
        src/qml/settings/SettingsAboutTab.qml
        src/qml/settings/SettingsNavigationTab.qml
        src/qml/settings/SettingsGeneralTab.qml
        src/qml/settings/SettingsAppearanceTab.qml
        src/qml/settings/SettingsChatTab.qml
        src/qml/settings/SettingsNotificationsTab.qml
        src/qml/settings/SettingsPrivacyTab.qml
        src/qml/settings/SettingsSecurityTab.qml
        src/qml/settings/SettingsSectionTitle.qml
        src/qml/settings/SettingsSectionHint.qml
        src/qml/settings/SettingsRow.qml
        src/qml/settings/SettingsToggleRow.qml
        src/qml/settings/SettingsSegmentedOption.qml
        src/qml/settings/SettingsPreviewOption.qml
        src/qml/settings/SettingsSoundPicker.qml
        src/qml/modals/ScreenshotPreviewModal.qml
        src/qml/modals/UserProfileModal.qml
        src/qml/common/ZConfirmDialog.qml
        src/qml/modals/AddFriendModal.qml
        src/qml/modals/CreateGroupModal.qml
        src/qml/modals/GroupCallPickerModal.qml
        src/qml/chat/ConversationInfoPanel.qml
        src/qml/chat/EmojiPickerPopup.qml
        src/qml/sidebar/ContactsView.qml
        src/qml/common/ZIcon.qml
        src/qml/common/BankLogo.qml
        src/qml/common/BankLogoImage.qml
        src/qml/common/ZQrCode.qml
        src/qml/common/ZAvatar.qml
        src/qml/call/CallOverlay.qml
        src/qml/common/ZMaskEffect.qml
        src/qml/common/ZBlurEffect.qml
        src/qml/chat/ChatJumpDownButton.qml
        src/qml/chat/ChatReactionJumpButton.qml
        src/qml/chat/ChatUnreadBar.qml
        src/qml/chat/ChatPollBlock.qml
        src/qml/auth/LockScreen.qml
        src/qml/common/ZButton.qml
        src/qml/common/ZIconButton.qml
        src/qml/sidebar/SearchHitRow.qml
        src/qml/common/ZModalScrim.qml
        src/qml/common/ZEmptyState.qml
        src/qml/settings/ShortcutsDialog.qml
        src/qml/common/ZTextField.qml
        src/qml/common/ZEditMenu.qml
        src/qml/common/ZComboBox.qml
        src/qml/modals/SyncPromptDialog.qml
        src/qml/modals/ForwardMessageModal.qml
        src/qml/modals/CreatePollModal.qml
        src/qml/modals/PollVoteDialog.qml
        src/qml/common/ZVideoView.qml
        src/qml/modals/GroupManageModal.qml
        src/qml/modals/GroupJoinModal.qml
        src/qml/modals/LabelManageModal.qml
        src/qml/common/UpdateBanner.qml
        src/qml/common/WindowTitleBar.qml
        src/qml/common/WindowResizeFrame.qml
        src/qml/common/I18n.qml
        src/qml/common/ZMenuRow.qml
        src/qml/common/ZMenuDivider.qml
        src/qml/common/ZMenuHeader.qml
        src/qml/common/ZPopupMenu.qml
        src/qml/common/ZPopup.qml
        src/qml/common/ZScrollBar.qml
        src/qml/common/ZScrollView.qml
        src/qml/common/ZBusyIndicator.qml
        src/qml/common/ZSlider.qml
        src/qml/common/ZProgressBar.qml
        src/qml/common/ZTextArea.qml
        src/qml/common/ZTip.qml
        src/qml/common/ZKeyList.qml
        src/qml/chat/ImageViewer.qml
        src/qml/common/ImageViewerState.qml
        src/qml/common/ZSwitch.qml
        src/qml/common/ZCheckBox.qml
        src/qml/common/ZRadio.qml
        src/qml/common/ZRoundedImage.qml
        src/qml/common/MediaSource.qml
        src/qml/common/JsonField.qml
        src/qml/common/ZSticker.qml
        src/qml/common/PopupHost.qml
        src/qml/chat/PinDetailHost.qml
        src/qml/modals/AppLinkPopup.qml
        src/qml/chat/HiddenPinPopup.qml
        src/qml/chat/PinMenuHost.qml
        src/qml/chat/PinTopicRow.qml
        src/qml/chat/PinMoreButton.qml
        src/qml/sidebar/CloudView.qml
        src/qml/modals/KikiView.qml
        src/qml/modals/BankAccountsModal.qml
        src/qml/modals/BusinessToolsModal.qml
    RESOURCES
        assets/icons/zalos.svg
        assets/icons/zalos-symbolic.svg
        assets/icons/cool-laugh.svg
        assets/icons/pacman.svg
        assets/banks/banks.json
        ${ZALOS_BANK_LOGOS}
)

target_include_directories(zalos_app PUBLIC
    src/core/models src/core/call src/core/offline src/core/network src/core/platform src/core/media
    src
    src/core
    ${LZMA_INCLUDE_DIRS}
)
target_compile_definitions(zalos_app PUBLIC ZALOS_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    ZALOS_APP_VERSION="${PROJECT_VERSION}")
if(BUILD_TESTING)
    target_compile_definitions(zalos_app PUBLIC ZALOS_CALL_BUILD_PATH="$<TARGET_FILE:zalos-call>")
endif()
target_precompile_headers(zalos_app PRIVATE src/core/pch.h)

option(ZALOS_QML_AOT "Compile QML bindings to C++ (ties the binary to the build's Qt minor version)" ON)
if(ZALOS_QML_AOT)
    set_property(TARGET zalos_app PROPERTY QT_QMLCACHEGEN_ARGUMENTS)
else()
    set_target_properties(zalos_app PROPERTIES QT_QMLCACHEGEN_ARGUMENTS "--only-bytecode")
endif()

target_link_libraries(zalos_app PUBLIC
    zalos_core_common
)
if(ANDROID)
    target_link_libraries(zalos_app PUBLIC Qt6::Widgets)
endif()

qt_add_executable(zalos src/main.cpp)
if(ANDROID)
    set_target_properties(zalos PROPERTIES
        QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/packaging/android"
        QT_ANDROID_PACKAGE_NAME "dev.cpfriend1721994.zalos"
        # The call engines are exec()'d from nativeLibraryDir; they must be
        # extracted from the APK (extractNativeLibs / useLegacyPackaging).
        QT_ANDROID_LEGACY_PACKAGING TRUE
        QT_ANDROID_APP_NAME "Zalos"
        QT_ANDROID_APP_ICON "zalos"
        QT_ANDROID_VERSION_CODE "1"
        QT_ANDROID_VERSION_NAME "${PROJECT_VERSION}"
        QT_ANDROID_MIN_SDK_VERSION "26"
        QT_ANDROID_EXTRA_LIBS "/opt/zalos-android-sysroot/lib/libssl_3.so;/opt/zalos-android-sysroot/lib/libcrypto_3.so;/opt/zalos-android-sysroot/lib/libopenh264.so"
    )
endif()
set_target_properties(zalos PROPERTIES INTERPROCEDURAL_OPTIMIZATION OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(zalos PRIVATE $<$<CONFIG:Release>:-Os>)
endif()
target_link_libraries(zalos PRIVATE zalos_app zalos_appplugin)
if(DISCARD_QML_CONTENTS IN_LIST ZALOS_QML_MODULE_OPTIONS)
    target_compile_definitions(zalos PRIVATE ZALOS_QML_SOURCES_DISCARDED)
endif()

if(UNIX AND NOT APPLE)
    target_link_options(zalos PRIVATE -Wl,--as-needed -Wl,-z,relro,-z,now)
endif()

if(ANDROID)
    install(TARGETS zalos LIBRARY DESTINATION .)
else()
    install(TARGETS zalos
        BUNDLE DESTINATION .
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    )
endif()

if(NOT ANDROID)
    set(ZCALL_BUILD_TESTS ${BUILD_TESTING} CACHE BOOL "" FORCE)
    add_subdirectory(engines/zcall-cpp)
    add_custom_target(zalos_call_audio_beside_engine ALL
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:zalos-call-audio> $<TARGET_FILE_DIR:zalos-call>
        DEPENDS zalos-call zalos-call-audio
        VERBATIM)
else()
    # Android ships the call engines as exec-able "lib*.so" binaries in the
    # APK's native lib dir (Android permits exec() from nativeLibraryDir).
    set(ZCALL_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(ZCALL_BUILD_ENGINE ON CACHE BOOL "" FORCE)
    set(ZCALL_BUILD_AUDIO ON CACHE BOOL "" FORCE)
    add_subdirectory(engines/zcall-cpp)
    set(ZALOS_ANDROID_ENGINE_DIR "${CMAKE_BINARY_DIR}/android-engines")
    file(MAKE_DIRECTORY "${ZALOS_ANDROID_ENGINE_DIR}")
    add_custom_target(zalos_android_engines ALL
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:zalos-call>" "${ZALOS_ANDROID_ENGINE_DIR}/libzalos-call.so"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:zalos-call-audio>" "${ZALOS_ANDROID_ENGINE_DIR}/libzalos-call-audio.so"
        DEPENDS zalos-call zalos-call-audio
        VERBATIM)
    add_dependencies(zalos zalos_android_engines)
    set_property(TARGET zalos APPEND PROPERTY
        QT_ANDROID_EXTRA_LIBS
            "${CMAKE_BINARY_DIR}/android-engines/libzalos-call.so"
            "${CMAKE_BINARY_DIR}/android-engines/libzalos-call-audio.so")
endif()

if(NOT ANDROID)
    install(FILES assets/zalos.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications
    )
    install(FILES assets/metainfo/io.github.cpfriend1721994.zalos.metainfo.xml
        DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo
    )
    install(FILES assets/icons/zalos.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
    )
endif()

install(FILES assets/fonts/ZalosEmoji-CBDT.ttf assets/fonts/NotoSans-VF.ttf assets/fonts/NotoSans-OFL.txt
    DESTINATION ${CMAKE_INSTALL_DATADIR}/zalos/fonts)

install(FILES LICENSE THIRD_PARTY_NOTICES.md
    DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/zalos
)

install(DIRECTORY licenses/
    DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/zalos/licenses
)

if(BUILD_TESTING)
    enable_testing()
    find_package(Qt6 REQUIRED COMPONENTS Test)

    add_executable(test_pc_backup tests/test_pc_backup.cpp)
    target_include_directories(test_pc_backup PRIVATE src src/core)
    target_link_libraries(test_pc_backup PRIVATE zalos_core_common Qt6::Core Qt6::Test OpenSSL::Crypto)
    add_test(NAME test_pc_backup COMMAND test_pc_backup)
    
    add_executable(test_crypto
        tests/test_crypto.cpp
    )
    target_include_directories(test_crypto PRIVATE src src/core ${LZMA_INCLUDE_DIRS})
    target_link_libraries(test_crypto PRIVATE
        zalos_core_common
        Qt6::Core
        Qt6::Test
        OpenSSL::Crypto
        ${LZMA_LIBRARIES}
        PkgConfig::ZSTD
        ${CMAKE_DL_LIBS}
    )
    add_test(NAME test_crypto COMMAND test_crypto)

    add_executable(test_qr_encoder tests/test_qr_encoder.cpp)
    target_include_directories(test_qr_encoder PRIVATE src src/core)
    target_link_libraries(test_qr_encoder PRIVATE zalos_core_common Qt6::Core Qt6::Test)
    add_test(NAME test_qr_encoder COMMAND test_qr_encoder)

    add_executable(test_models
        tests/test_models.cpp
    )
    target_include_directories(test_models PRIVATE src src/core)
    target_link_libraries(test_models PRIVATE
        zalos_core_common
        Qt6::Core
        Qt6::Qml
        Qt6::Test
    )
    add_test(NAME test_models COMMAND test_models)

    add_executable(test_protocol
        tests/test_protocol.cpp
    )
    target_include_directories(test_protocol PRIVATE src src/core)
    target_link_libraries(test_protocol PRIVATE
        zalos_core_common
        Qt6::Core
        Qt6::Test
        OpenSSL::Crypto
        ZLIB::ZLIB
    )
    add_test(NAME test_protocol COMMAND test_protocol)

    add_executable(test_errors
        tests/test_errors.cpp
    )
    target_include_directories(test_errors PRIVATE src src/core)
    target_link_libraries(test_errors PRIVATE
        zalos_core_common
        Qt6::Core
        Qt6::Test
    )
    add_test(NAME test_errors COMMAND test_errors)

    add_executable(test_sync_v2
        tests/test_sync_v2.cpp
    )
    target_compile_definitions(test_sync_v2 PRIVATE ZALOS_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(test_sync_v2 PRIVATE src src/core)
    target_link_libraries(test_sync_v2 PRIVATE
        zalos_core_common
        Qt6::Core
        Qt6::Test
        OpenSSL::Crypto
        PkgConfig::ZSTD
    )
    add_test(NAME test_sync_v2 COMMAND test_sync_v2)

    add_library(zalos_test_pch OBJECT tests/test_pch.cpp)
    target_compile_definitions(zalos_test_pch PUBLIC ZALOS_BUILD_DIR="${CMAKE_CURRENT_BINARY_DIR}")
    target_include_directories(zalos_test_pch PUBLIC .)
    target_link_libraries(zalos_test_pch PUBLIC zalos_app Qt6::Test)
    target_precompile_headers(zalos_test_pch PRIVATE src/core/pch.h)

    foreach(zalos_test IN ITEMS test_pc_transfer test_e2e test_qr_login test_mpris_bus test_fuzz)
        add_executable(${zalos_test} tests/${zalos_test}.cpp)
        target_link_libraries(${zalos_test} PRIVATE zalos_test_pch)
        target_precompile_headers(${zalos_test} REUSE_FROM zalos_test_pch)
    endforeach()
    add_test(NAME test_pc_transfer COMMAND test_pc_transfer)
    add_test(NAME test_e2e COMMAND test_e2e)
    add_test(NAME test_qr_login COMMAND test_qr_login)
    add_test(NAME test_mpris_bus COMMAND dbus-run-session -- $<TARGET_FILE:test_mpris_bus>)
    add_test(NAME test_fuzz COMMAND test_fuzz)

    add_executable(test_system
        tests/test_system.cpp
        tests/test_system_ui.cpp
        tests/test_system_chat.cpp
        tests/test_system_social.cpp
        tests/test_system_data.cpp
        tests/test_system_call.cpp
        tests/test_system_platform.cpp
    )
    add_dependencies(test_system zalos)
    target_precompile_headers(test_system REUSE_FROM zalos_test_pch)
    target_link_libraries(test_system PRIVATE zalos_test_pch zalos_appplugin)
    add_test(NAME test_system_ui COMMAND test_system --suite=ui)
    add_test(NAME test_system_chat COMMAND test_system --suite=chat)
    add_test(NAME test_system_social COMMAND test_system --suite=social)
    add_test(NAME test_system_data COMMAND test_system --suite=data)
    add_test(NAME test_system_call COMMAND test_system --suite=call)
    add_test(NAME test_system_platform COMMAND test_system --suite=platform)
    add_executable(test_qml_gates "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_qml_gates.cpp")
    set_target_properties(test_qml_gates PROPERTIES AUTOMOC ON)
    target_link_libraries(test_qml_gates PRIVATE Qt6::Core Qt6::Gui Qt6::Test)
    target_compile_definitions(test_qml_gates PRIVATE
        ZALOS_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
        ZALOS_BUILD_DIR="${CMAKE_CURRENT_BINARY_DIR}"
        ZALOS_AOT_MIN=99)
    add_dependencies(test_qml_gates zalos)
    add_test(NAME qml_style_lint COMMAND test_qml_gates qmlStyle)
    add_test(NAME qml_aot_coverage COMMAND test_qml_gates qmlAotCoverage)
    add_test(NAME cpp_invariants COMMAND test_qml_gates cppInvariants)
    add_test(NAME text_invariants COMMAND test_qml_gates textInvariants)
    find_program(ZALOS_CPPCHECK cppcheck)
    if(ZALOS_CPPCHECK)
        add_test(NAME cppcheck_core COMMAND ${ZALOS_CPPCHECK} --std=c++20 --library=qt --library=posix
            --enable=warning,portability --inline-suppr --suppress=missingIncludeSystem --suppress=unmatchedSuppression
            --suppressions-list=${CMAKE_CURRENT_SOURCE_DIR}/tests/cppcheck.suppressions
            --error-exitcode=1 --max-configs=1 -I ${CMAKE_CURRENT_SOURCE_DIR}/src -I ${CMAKE_CURRENT_SOURCE_DIR}/src/core
            "-DZALOS_SOURCE_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}\"" "-DZALOS_APP_VERSION=\"${PROJECT_VERSION}\"" "-DZALOS_CALL_BUILD_PATH=\"zalos-call\""
            ${CMAKE_CURRENT_SOURCE_DIR}/src/core)
    endif()
    add_test(NAME ui_visual_diff COMMAND test_qml_gates uiVisualDiff)

    add_test(NAME cli_accepts_force_sync_v2 COMMAND zalos --force-sync-v2 --version)
    set_tests_properties(cli_accepts_force_sync_v2 PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

