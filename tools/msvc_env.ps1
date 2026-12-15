# 定位 MSVC 与 Windows SDK，并把 INCLUDE / LIB / PATH 注入当前会话。
# build.ps1 与 test.ps1 共用，避免两处重复维护工具链探测逻辑。
function Initialize-MsvcEnvironment
{
    $pf86 = [Environment]::GetFolderPath([Environment+SpecialFolder]::ProgramFilesX86)
    $vswhere = Join-Path $pf86 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) {
        throw "vswhere.exe not found at $vswhere"
    }

    $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vsPath) { throw 'MSVC C++ build tools not found.' }
    $vsPath = $vsPath.Trim()

    $toolset = Get-ChildItem (Join-Path $vsPath 'VC\Tools\MSVC') -Directory |
        Sort-Object { [version]$_.Name } -Descending |
        Select-Object -First 1
    if (-not $toolset) { throw 'MSVC toolset not found.' }

    $sdkRoot = Join-Path $pf86 'Windows Kits\10'
    $sdkVersion = Get-ChildItem (Join-Path $sdkRoot 'Include') -Directory |
        Where-Object { $_.Name -match '^10\.' } |
        Sort-Object { [version]$_.Name } -Descending |
        Select-Object -First 1
    if (-not $sdkVersion) { throw 'Windows SDK not found.' }

    $binDir = Join-Path $toolset.FullName 'bin\Hostx64\x64'
    if (-not (Test-Path (Join-Path $binDir 'cl.exe'))) { throw "cl.exe not found under $binDir" }

    $sdkInc = Join-Path $sdkRoot "Include\$($sdkVersion.Name)"
    $sdkLib = Join-Path $sdkRoot "Lib\$($sdkVersion.Name)"
    $env:INCLUDE = @(
        (Join-Path $toolset.FullName 'include'),
        (Join-Path $sdkInc 'ucrt'),
        (Join-Path $sdkInc 'um'),
        (Join-Path $sdkInc 'shared'),
        (Join-Path $sdkInc 'winrt')
    ) -join ';'
    $env:LIB = @(
        (Join-Path $toolset.FullName 'lib\x64'),
        (Join-Path $sdkLib 'ucrt\x64'),
        (Join-Path $sdkLib 'um\x64')
    ) -join ';'
    $env:PATH = "$binDir;$env:PATH"

    return [pscustomobject]@{
        SdkRoot = $sdkRoot
        VsPath = $vsPath
        Toolset = $toolset.FullName
    }
}
