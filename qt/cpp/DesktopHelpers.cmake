# 复用桌面各平台的系统蓝牙桥。构建目录可独立于源码及原有的 Python 安装包。
set(helper_dir "${CMAKE_CURRENT_BINARY_DIR}/helpers")
if(NOT EVERYWHERE_PACKAGE)
    target_compile_definitions(DesktopConsole PRIVATE EVERYWHERE_HELPERS="${helper_dir}")
elseif(NOT WIN32)
    # Linux 发布包直接使用设备服务附带的三个入口。
    return()
endif()
if(WIN32)
    add_executable(rfcomm ../native/rfcomm.cpp)
    target_link_libraries(rfcomm PRIVATE ws2_32 Bthprops)
    add_executable(EverywhereGatt ../native/gatt.cpp)
    target_compile_features(EverywhereGatt PRIVATE cxx_std_20)
    target_link_libraries(EverywhereGatt PRIVATE windowsapp)
    if(EVERYWHERE_PACKAGE)
        set_target_properties(rfcomm EverywhereGatt PROPERTIES MSVC_RUNTIME_LIBRARY MultiThreaded)
        install(TARGETS rfcomm EverywhereGatt RUNTIME DESTINATION bin/backend)
        return()
    endif()
    add_executable(EverywhereWorker worker_main.cpp)
    target_link_libraries(EverywhereWorker PRIVATE Qt6::Core)
    target_compile_definitions(EverywhereWorker PRIVATE EVERYWHERE_WORKER="${PROJECT_SOURCE_DIR}/worker.py")
    set_target_properties(rfcomm EverywhereGatt EverywhereWorker PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "$<1:${helper_dir}>")
    add_custom_target(DeviceHelpers DEPENDS rfcomm EverywhereGatt EverywhereWorker)
else()
    set(helper_inputs ../package_posix.py ../worker.py ../linux_rfcomm.py ../linux_gatt.py)
    if(APPLE)
        set(platform macOS)
        file(GLOB_RECURSE bridge_inputs CONFIGURE_DEPENDS
            "${PROJECT_SOURCE_DIR}/../swift/Sources/QtBluetoothBridge/*.swift"
            "${PROJECT_SOURCE_DIR}/../swift/Sources/DeviceBackend/*.swift"
            "${PROJECT_SOURCE_DIR}/../swift/Sources/ScenarioKit/*.swift")
        list(APPEND helper_inputs ${bridge_inputs} ../../swift/Package.swift
            ../../swift/Host/IAP2Client/native/bluetooth_bridge.m ../../swift/Host/IAP2Client/BridgeInfo.plist)
    else()
        set(platform Linux)
    endif()
    add_custom_command(OUTPUT "${helper_dir}/ready"
        COMMAND "${CMAKE_COMMAND}" -E env
            "CLANG_MODULE_CACHE_PATH=${CMAKE_CURRENT_BINARY_DIR}/module-cache"
            "SWIFTPM_MODULECACHE_OVERRIDE=${CMAKE_CURRENT_BINARY_DIR}/module-cache"
            "${EVERYWHERE_PYTHON}" -B "${PROJECT_SOURCE_DIR}/package_posix.py"
            --platform "${platform}" --helpers-only --helper-dir "${helper_dir}"
            --prepared-python "${EVERYWHERE_PYTHON}"
        COMMAND "${CMAKE_COMMAND}" -E touch "${helper_dir}/ready"
        DEPENDS ${helper_inputs}
        VERBATIM)
    add_custom_target(DeviceHelpers DEPENDS "${helper_dir}/ready")
endif()
option(EVERYWHERE_BUILD_HELPERS "同时准备桌面蓝牙辅助程序" ON)
if(EVERYWHERE_BUILD_HELPERS)
    add_dependencies(EverywhereQt DeviceHelpers)
endif()
