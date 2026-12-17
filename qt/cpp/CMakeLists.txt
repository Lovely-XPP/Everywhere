qt_add_library(ConsoleWidgets STATIC places.cpp places.h widgets.cpp widgets.h mapview.cpp mapview.h point.h)
target_link_libraries(ConsoleWidgets PUBLIC Qt6::Widgets Qt6::Network)
target_compile_definitions(ConsoleWidgets PUBLIC EVERYWHERE_VERSION="${PROJECT_VERSION}")
qt_add_resources(ConsoleWidgets theme PREFIX "/" FILES console.qss)

if(NOT ANDROID)
    include(DesktopHelpers.cmake)
    if(EVERYWHERE_MAC_HELPERS_ONLY)
        return()
    endif()
    qt_add_library(DesktopConsole STATIC desktop.cpp desktop_ui.cpp desktop.h deviceprocess.cpp)
    if(NOT EVERYWHERE_PACKAGE)
        target_compile_definitions(DesktopConsole PRIVATE EVERYWHERE_SERVICE="$<TARGET_FILE:EverywhereService>")
    endif()
    target_link_libraries(DesktopConsole PUBLIC ConsoleWidgets)
    qt_add_executable(EverywhereQt WIN32 main.cpp)
    target_link_libraries(EverywhereQt PRIVATE DesktopConsole)
    if(APPLE)
        set(icon "${PROJECT_SOURCE_DIR}/../swift/Host/MacApp/VirtualLocation.icns")
        target_sources(EverywhereQt PRIVATE "${icon}")
        set_source_files_properties("${icon}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
        set_target_properties(EverywhereQt PROPERTIES MACOSX_BUNDLE TRUE
            MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in")
    endif()
    add_dependencies(EverywhereQt EverywhereService)
    if(EVERYWHERE_PACKAGE)
        include(Deploy.cmake)
    endif()
endif()

option(EVERYWHERE_TESTS "构建离屏控件及协议测试" OFF)
if(ANDROID OR EVERYWHERE_TESTS)
    qt_add_library(MobileConsole STATIC mobile.cpp mobile.h iap2.cpp iap2.h)
    target_link_libraries(MobileConsole PUBLIC ConsoleWidgets)
endif()

if(ANDROID)
    find_package(Qt6 6.9 REQUIRED COMPONENTS Bluetooth Concurrent)
    if(POLICY CMP0135)
        cmake_policy(SET CMP0135 NEW)
    endif()
    include(FetchContent)
    FetchContent_Declare(android_openssl
        URL https://codeload.github.com/KDAB/android_openssl/zip/b71f1470962019bd89534a2919f5925f93bc5779
        URL_HASH SHA256=9277d62ecdb4809801e2c369e0a639c154e0d9137e8d60863b44bf07d16ed5b3
        SOURCE_SUBDIR unused)
    FetchContent_MakeAvailable(android_openssl)
    include("${android_openssl_SOURCE_DIR}/android_openssl.cmake")
    qt_add_executable(EverywhereQt main.cpp android.cpp identity.cpp identity.h)
    target_link_libraries(EverywhereQt PRIVATE MobileConsole Qt6::Bluetooth Qt6::Concurrent)
    add_android_openssl_libraries(EverywhereQt)
    set(package_dir "${CMAKE_CURRENT_BINARY_DIR}/package")
    configure_file(android/AndroidManifest.xml "${package_dir}/AndroidManifest.xml" COPYONLY)
    configure_file("${PROJECT_SOURCE_DIR}/../swift/Apps/Mobile/Mobile/Assets.xcassets/AppIcon.appiconset/AppIcon.png"
        "${package_dir}/res/drawable-nodpi/icon.png" COPYONLY)
    math(EXPR version_code "1028000 + ${PROJECT_VERSION_MAJOR} * 10000 + ${PROJECT_VERSION_MINOR} * 100 + ${PROJECT_VERSION_PATCH}")
    set_target_properties(EverywhereQt PROPERTIES
        QT_ANDROID_PACKAGE_SOURCE_DIR "${package_dir}"
        QT_ANDROID_PACKAGE_NAME com.virtuallocation.everywhere
        QT_ANDROID_APP_NAME Everywhere
        QT_ANDROID_VERSION_NAME "${PROJECT_VERSION}"
        QT_ANDROID_VERSION_CODE "${version_code}"
        QT_ANDROID_MIN_SDK_VERSION 28)
    # Qt 6.10.3 指定缓存变量后会跳过自动探测，部署配置仍需从目标属性读取版本。
    if(QT_ANDROID_SDK_BUILD_TOOLS_REVISION)
        set_property(TARGET EverywhereQt PROPERTY QT_ANDROID_SDK_BUILD_TOOLS_REVISION
            "${QT_ANDROID_SDK_BUILD_TOOLS_REVISION}")
    endif()
    if(EVERYWHERE_ANDROID_TARGET)
        set_target_properties(EverywhereQt PROPERTIES
            QT_ANDROID_TARGET_SDK_VERSION "${EVERYWHERE_ANDROID_TARGET}"
            QT_ANDROID_COMPILE_SDK_VERSION "${EVERYWHERE_ANDROID_PLATFORM}")
    endif()
    set(EVERYWHERE_MFI_DIR "${PROJECT_SOURCE_DIR}/../asset/mfi" CACHE PATH "随 APK 分发的配件身份目录")
    qt_add_resources(EverywhereQt mfi PREFIX "/mfi" BASE "${EVERYWHERE_MFI_DIR}"
        FILES "${EVERYWHERE_MFI_DIR}/certificate.p7b" "${EVERYWHERE_MFI_DIR}/identity.pk8")
    qt_add_resources(EverywhereQt tls_license PREFIX "/licenses/android_openssl" BASE "${android_openssl_SOURCE_DIR}"
        FILES "${android_openssl_SOURCE_DIR}/LICENSE")
    set(upstream "${PROJECT_SOURCE_DIR}/../swift/Host/IAP2Client")
    qt_add_resources(EverywhereQt license PREFIX "/licenses/accessory_location" BASE "${upstream}"
        FILES "${upstream}/NOTICE" "${upstream}/LICENSE")
endif()

if(EVERYWHERE_TESTS AND NOT ANDROID)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    qt_add_executable(ConsoleTest tests/console_test.cpp)
    target_include_directories(ConsoleTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    add_executable(ServiceFixture tests/fixture.cpp)
    target_link_libraries(ServiceFixture PRIVATE DeviceService)
    add_dependencies(ConsoleTest ServiceFixture)
    target_compile_definitions(ConsoleTest PRIVATE FIXTURE="$<TARGET_FILE:ServiceFixture>")
    target_link_libraries(ConsoleTest PRIVATE DesktopConsole MobileConsole Qt6::Test)
    add_test(NAME console COMMAND ConsoleTest -platform offscreen)
    set_tests_properties(console PROPERTIES TIMEOUT 60)
    add_executable(ServiceTest tests/service_test.cpp)
    target_link_libraries(ServiceTest PRIVATE DeviceService Qt6::Test)
    add_test(NAME device_service COMMAND ServiceTest)
    add_executable(RfcommTest tests/rfcomm_test.cpp)
    target_link_libraries(RfcommTest PRIVATE BackendIO Qt6::Test)
    add_dependencies(RfcommTest EverywhereWorker)
    target_compile_definitions(RfcommTest PRIVATE WORKER="$<TARGET_FILE:EverywhereWorker>")
    add_test(NAME rfcomm COMMAND RfcommTest)
    set_tests_properties(rfcomm PROPERTIES TIMEOUT 60)
    if(OpenSSL_FOUND)
        qt_add_executable(IdentityTest tests/identity_test.cpp identity.cpp identity.h)
        target_include_directories(IdentityTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
        target_link_libraries(IdentityTest PRIVATE Qt6::Test OpenSSL::Crypto)
        add_test(NAME identity COMMAND IdentityTest)
    endif()
endif()
