enable_language(OBJC)

set(OC_FP_BUNDLE_ID "${OC_ORG_DOMAIN}.FileProviderExt")

configure_file(Info.plist.in ${CMAKE_CURRENT_BINARY_DIR}/Info.plist @ONLY)
configure_file(FileProviderExt.entitlements.in ${OC_FP_ENTITLEMENTS} @ONLY)

add_executable(FileProviderExt MACOSX_BUNDLE
    OCErrors.m
    OCFileProviderEnumerator.m
    OCFileProviderExtension.m
    OCFileProviderItem.m
    OCHydration.m
    OCSocketClient.m
    OCTrash.m
)

set_target_properties(FileProviderExt PROPERTIES
    BUNDLE_EXTENSION appex
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_BINARY_DIR}/Info.plist
    RUNTIME_OUTPUT_DIRECTORY "$<TARGET_BUNDLE_CONTENT_DIR:opencloud>/PlugIns"
)
target_compile_options(FileProviderExt PRIVATE -fobjc-arc -fapplication-extension)
target_link_options(FileProviderExt PRIVATE -fapplication-extension -e _NSExtensionMain)
target_link_libraries(FileProviderExt PRIVATE "-framework Foundation" "-framework FileProvider" "-framework UniformTypeIdentifiers")
add_dependencies(opencloud FileProviderExt)
