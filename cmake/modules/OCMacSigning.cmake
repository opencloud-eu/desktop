set(OC_CODESIGN_IDENTITY "-" CACHE STRING "Identity used to sign the macOS app bundle, \"-\" signs ad hoc")
set(OC_CODESIGN_TEAM "" CACHE STRING "Apple developer team id, the prefix of the app group shared with the app extensions")

set(OC_ORG_DOMAIN "eu.opencloud.desktop")
if(BETA_CHANNEL_BUILD)
    file(READ "${PROJECT_SOURCE_DIR}/beta.json" _oc_beta_theme)
    string(JSON OC_ORG_DOMAIN GET "${_oc_beta_theme}" clients desktop organizationDomain)
endif()

if(OC_CODESIGN_TEAM)
    set(OC_APP_GROUP "${OC_CODESIGN_TEAM}.${OC_ORG_DOMAIN}")
else()
    set(OC_APP_GROUP "${OC_ORG_DOMAIN}")
endif()

set(OC_FP_ENTITLEMENTS "${CMAKE_BINARY_DIR}/FileProviderExt.entitlements")

function(oc_add_mac_codesign_target)
    set(entitlements "${CMAKE_BINARY_DIR}/opencloud.entitlements")
    configure_file("${PROJECT_SOURCE_DIR}/admin/osx/opencloud.entitlements.in" "${entitlements}" @ONLY)

    set(dependencies opencloud "$<TARGET_FILE:opencloud>" "$<TARGET_BUNDLE_CONTENT_DIR:opencloud>/Info.plist" "${entitlements}")
    foreach(plugin IN LISTS VIRTUAL_FILE_SYSTEM_PLUGINS)
        get_filename_component(pluginName "${plugin}" NAME)
        if(TARGET vfs_${pluginName})
            list(APPEND dependencies vfs_${pluginName} "$<TARGET_FILE:vfs_${pluginName}>")
        endif()
    endforeach()
    if(TARGET cmd)
        list(APPEND dependencies cmd "$<TARGET_FILE:cmd>")
    endif()

    if(TARGET FileProviderExt)
        list(APPEND dependencies FileProviderExt "$<TARGET_FILE:FileProviderExt>" "$<TARGET_BUNDLE_CONTENT_DIR:FileProviderExt>/Info.plist" "${OC_FP_ENTITLEMENTS}")
    endif()

    set(stamp "${CMAKE_BINARY_DIR}/opencloud_codesign.stamp")
    add_custom_command(OUTPUT "${stamp}"
        COMMAND "${CMAKE_COMMAND}"
            "-DBUNDLE=$<TARGET_BUNDLE_DIR:opencloud>"
            "-DMAIN_EXECUTABLE=$<TARGET_FILE:opencloud>"
            "-DIDENTITY=${OC_CODESIGN_IDENTITY}"
            "-DENTITLEMENTS=${entitlements}"
            "-DEXTENSION_ENTITLEMENTS=${OC_FP_ENTITLEMENTS}"
            -P "${PROJECT_SOURCE_DIR}/cmake/mac_codesign.cmake"
        COMMAND "${CMAKE_COMMAND}" -E touch "${stamp}"
        DEPENDS ${dependencies} "${PROJECT_SOURCE_DIR}/cmake/mac_codesign.cmake"
        COMMENT "Signing $<TARGET_BUNDLE_DIR_NAME:opencloud>"
        VERBATIM)
    add_custom_target(opencloud_codesign ALL DEPENDS "${stamp}")
endfunction()
