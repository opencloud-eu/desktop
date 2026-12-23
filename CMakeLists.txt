cmake_minimum_required(VERSION 3.18)

include(VERSION.cmake)
project(OpenCloudDesktop LANGUAGES CXX VERSION ${MIRALL_VERSION_MAJOR}.${MIRALL_VERSION_MINOR}.${MIRALL_VERSION_PATCH})

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FeatureSummary)

find_package(ECM 6.0.0 REQUIRED NO_MODULE)

set_package_properties(ECM PROPERTIES TYPE REQUIRED DESCRIPTION "Extra CMake Modules." URL "https://projects.kde.org/projects/kdesupport/extra-cmake-modules")

set(CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake/modules ${ECM_MODULE_PATH} ${CMAKE_MODULE_PATH})

# disable pointless warning in KDECMakeSettings
set(APPLE_SUPPRESS_X11_WARNING ON)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

include(KDEInstallDirs)
include(KDECMakeSettings)
include(ECMMarkNonGuiExecutable)
include(ECMSetupVersion)

include(KDECompilerSettings NO_POLICY_SCOPE)
include(ECMEnableSanitizers)
include(ECMQmlModule)

find_package(Qt6 COMPONENTS Core Concurrent Network Widgets Xml Quick QuickWidgets QuickControls2 Linguist REQUIRED)
qt6_standard_project_setup(REQUIRES 6.8)


get_target_property (QT_QMAKE_EXECUTABLE Qt::qmake IMPORTED_LOCATION)
message(STATUS "Using Qt ${Qt6_VERSION_MAJOR}.${Qt6_VERSION_MINOR}.${Qt6_VERSION_PATCH} (${QT_QMAKE_EXECUTABLE})")

if (UNIX AND NOT APPLE)
    find_package(Qt6 REQUIRED COMPONENTS DBus)
endif()

if(UNIT_TESTING)
    message(DEPRECATION "Setting UNIT_TESTING is deprecated please use BUILD_TESTING")
    set(BUILD_TESTING TRUE)
endif()
include(CTest)

include(OCApplyCommonSettings)

if(BETA_CHANNEL_BUILD)
    if("${JSON_THEME}" STREQUAL "")
        set(JSON_THEME "beta.json")
    endif()
endif()

if("${JSON_THEME}" STREQUAL "OPENCLOUD")
    message("Building default theme")
else()
    message("Building custom theme ${JSON_THEME}")

    # copy the desired  json theme to the bin directory so we can use the beta theme during development
    configure_file("${PROJECT_SOURCE_DIR}/${JSON_THEME}" "${CMAKE_CURRENT_BINARY_DIR}/bin/opencloud_theme.json" COPYONLY)
    if(APPLE)
        list(APPEND OPENCLOUD_BUNDLED_RESOURCES "${CMAKE_CURRENT_BINARY_DIR}/bin/opencloud_theme.json")
    endif()
endif()

option( WITH_CRASHREPORTER "Build crashreporter" OFF )

if(NOT WITH_CRASHREPORTER)
    message(STATUS "Build of crashreporter disabled.")
else()
    # obviously, a crash reported without the URL set is pretty pointless and won't work
    if(NOT DEFINED CRASHREPORTER_SUBMIT_URL)
        message(FATAL_ERROR "No crash reporter submit URL provided")
    endif()
endif()

include(GenerateExportHeader)

include(GetGitRevisionDescription)

# used in src/csync/CMakeLists.txt
get_git_head_revision(GIT_REFSPEC GIT_SHA1)

# if we cannot get it from git, directly try .tag (packages)
# this will work if the tar balls have been properly created
# via git-archive.
if ("${GIT_SHA1}" STREQUAL "GITDIR-NOTFOUND")
    file(READ ${CMAKE_SOURCE_DIR}/.tag sha1_candidate)
    string(REPLACE "\n" "" sha1_candidate ${sha1_candidate})
    if (NOT ${sha1_candidate} STREQUAL "$Format:%H$")
        message("${sha1_candidate}")
        set (GIT_SHA1 "${sha1_candidate}")
    endif()
endif()
message(STATUS "GIT_SHA1 ${GIT_SHA1}")

## -DNO_MSG_HANDLER=ON
option(NO_MSG_HANDLER "Don't redirect QDebug outputs to the log window/file" OFF)

if (APPLE OR MSVC)
    # this option builds the shell integration, currently only available on macOS and Windows
    ## -DBUILD_SHELL_INTEGRATION=OFF
    option(BUILD_SHELL_INTEGRATION "BUILD_SHELL_INTEGRATION" ON)
endif()

if (MSVC)
    ## -DWITH_DEV_PACKAGE=ON
    option(WITH_DEV_PACKAGE "Register the build directory as an unpacked package, requires Developer Mode, for development only" OFF)
endif()

# build the auto updater component
## -DWITH_AUTO_UPDATER=ON
option(WITH_AUTO_UPDATER "WITH_AUTO_UPDATER" OFF)
## -DWITH_UPDATE_NOTIFICATION=OFF
option(WITH_UPDATE_NOTIFICATION "Whether to check for new releases" ON)

# create a co-installable client, that uses a separate profile
## -DBETA_CHANNEL_BUILD=ON
option(BETA_CHANNEL_BUILD "Use a standalone profile for a beta release" OFF)

# build with -DQT_FORCE_ASSERTS
## -DFORCE_ASSERTS=ON
option(FORCE_ASSERTS "FORCE_ASSERTS" OFF)

## -DWITH_HTTP2=ON
## For testing purposes the client behavior can also be modified with an environment variable OPENCLOUD_USE_HTTP2=[0|1]
## Relevant bugs:
## https://qt-project.atlassian.net/browse/QTBUG-147237
## https://github.com/opencloud-eu/desktop/issues/940
## https://github.com/opencloud-eu/desktop/issues/734
option(WITH_HTTP2 "Enable the use of http2" OFF)
add_feature_info(HTTP2Support WITH_HTTP2 "Support for http2, this is currently disabled due to known Qt bugs")

## -DWITH_APPIMAGEUPDATER=ON
option(WITH_APPIMAGEUPDATER OFF "Enable built-in libappimageupdate based updater on Linux")
add_feature_info(AppImageUpdate WITH_APPIMAGEUPDATER "Built-in libappimageupdate based updater")

# specify additional vfs plugins
## Available values: off cfapi openvfs
## off: No virtual files are used
## cfapi: Virtual files for Windows
## openvfs: Virtual files for Linux, currently in an experimental state
## -DVIRTUAL_FILE_SYSTEM_PLUGINS="off;cfapi;openvfs"
set(VIRTUAL_FILE_SYSTEM_PLUGINS off cfapi CACHE STRING "Name of internal plugin in src/plugins/vfs or the locations of virtual file plugins")

# specify the name of a theme to build. Leave blank for default
set(JSON_THEME "OPENCLOUD" CACHE STRING "Name of the theme to use")

if (WITH_AUTO_UPDATER)
    if(APPLE)
        find_package(Sparkle REQUIRED)
    endif(APPLE)

    if(WITH_APPIMAGEUPDATER)
        find_package(AppImageUpdate REQUIRED)
    endif()
endif()

if(UNIX AND NOT APPLE)
    find_package(Inotify REQUIRED)
endif()

find_package(ZLIB REQUIRED)
find_package(SQLite3 3.9.0 REQUIRED)

if(APPLE)
    include(OCMacSigning)
endif()

add_subdirectory(src)
if(IS_DIRECTORY ${CMAKE_SOURCE_DIR}/admin)
    add_subdirectory(admin)
endif(IS_DIRECTORY ${CMAKE_SOURCE_DIR}/admin)

if(BUILD_SHELL_INTEGRATION)
    add_subdirectory(shell_integration)
endif()

if(BUILD_TESTING)
    add_subdirectory(test)
endif()

if(APPLE)
    oc_add_mac_codesign_target()
endif()

if(ECM_VERSION VERSION_GREATER_EQUAL 5.79)
    message(STATUS "Suitable ECM ${ECM_VERSION} found, installing clang-format git hook")
    include(KDEGitCommitHooks)
    kde_configure_git_pre_commit_hook(CHECKS CLANG_FORMAT)
else()
    message(WARNING "ECM ${ECM_VERSION} too old, cannot install clang-format git hook")
endif()

# Target to generate the base translation file with all translatable strings (translations/desktop_en.ts)
add_custom_target(update_translations
    COMMAND ${CMAKE_COMMAND}
        -DLUPDATE=$<TARGET_FILE:Qt::lupdate>
        -DTS_FILE=${CMAKE_SOURCE_DIR}/translations/desktop_en.ts
        -DSRC_DIR=${CMAKE_SOURCE_DIR}
        -DWAE=FALSE
        -P ${CMAKE_SOURCE_DIR}/cmake/run_lupdate.cmake
)

feature_summary(WHAT ALL FATAL_ON_MISSING_REQUIRED_PACKAGES INCLUDE_QUIET_PACKAGES)
