# Windows x64 仅构建 Release。支持只导出便携包或 IFW 离线安装包。
[CmdletBinding()]
param(
    [ValidateSet('all', 'deploy', 'ifw')][string]$Format = 'all',
    [switch]$EmbedMfiKey = $true,
    [string]$OutputDirectory = (Join-Path $PSScriptRoot 'Build/Exports'),
    [string]$PreparedPython
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if (!(Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    $vswhere = "${env:ProgramFiles(x86)}/Microsoft Visual Studio/Installer/vswhere.exe"
    if (!(Test-Path $vswhere)) {throw 'Install Visual Studio C++ x64 build tools and the Windows 10/11 SDK.'}
    $vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (!$vs) {throw 'MSVC x64 toolchain not found'}
    Import-Module "$vs/Common7/Tools/Microsoft.VisualStudio.DevShell.dll"
    Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64'
}
if ($env:VSCMD_ARG_TGT_ARCH -ne 'x64') {throw 'Select the x64 Native Tools command prompt.'}
$arguments = @('-B', (Join-Path $PSScriptRoot 'qt/package_desktop.py'),
               '--format', $Format.ToLowerInvariant(), '--output-dir', $OutputDirectory)
if (!$EmbedMfiKey) { $arguments += '--without-key' }
if ($PreparedPython) { $arguments += @('--prepared-python', $PreparedPython) }
if ($env:EVERYWHERE_QT_PYTHON) {
    & $env:EVERYWHERE_QT_PYTHON @arguments
} else {
    & py -3.13 @arguments
}
if ($LASTEXITCODE -ne 0) { throw "Release packaging failed ($LASTEXITCODE)" }
