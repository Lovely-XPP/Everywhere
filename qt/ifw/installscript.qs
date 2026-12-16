// 图形安装时创建当前用户的启动入口，命令行安装保持桌面环境不变。
function Component() {}

Component.prototype.createOperations = function() {
    component.createOperations();
    if (installer.isCommandLineInstance())
        return;
    if (systemInfo.productType === "windows") {
        component.addOperation("CreateShortcut", "@TargetDir@/bin/EverywhereQt.exe",
                               "@StartMenuDir@/Everywhere.lnk", "workingDirectory=@TargetDir@/bin");
    } else {
        component.addOperation("CreateDesktopEntry", "com.virtuallocation.everywhere.desktop",
            'Type=Application\nName=Everywhere\nExec="@TargetDir@/bin/EverywhereQt"\nTerminal=false\nCategories=Utility;');
    }
};
