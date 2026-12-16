# 仅从干净的 Release 构建目录部署。安装目录同时供便携包和离线安装程序使用。
install(TARGETS EverywhereQt RUNTIME DESTINATION bin)
if(WIN32)
    configure_file(Everywhere.rc.in "${CMAKE_CURRENT_BINARY_DIR}/Everywhere.rc" @ONLY)
    target_sources(EverywhereQt PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/Everywhere.rc")
    # 将可再发行的 MSVC 运行库放在程序旁边，便携版无需另行运行 vc_redist。
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION bin)
    include(InstallRequiredSystemLibraries)
    qt_generate_deploy_app_script(TARGET EverywhereQt OUTPUT_SCRIPT deploy
        NO_COMPILER_RUNTIME DEPLOY_TOOL_OPTIONS --release)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set_target_properties(EverywhereQt PROPERTIES INSTALL_RPATH "$ORIGIN/../lib")
    qt_generate_deploy_app_script(TARGET EverywhereQt OUTPUT_SCRIPT deploy)
else()
    message(FATAL_ERROR "桌面 Qt 分发只支持 Windows 和 Linux")
endif()
install(SCRIPT "${deploy}")
# 部分 Kit 的 windeployqt 默认只部署本机窗口插件。CI 还要直接启动成品。
if(TARGET Qt6::QOffscreenIntegrationPlugin)
    install(FILES "$<TARGET_FILE:Qt6::QOffscreenIntegrationPlugin>" DESTINATION plugins/platforms)
endif()
