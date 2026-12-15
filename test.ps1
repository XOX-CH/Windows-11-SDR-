# SdrTray 单元测试（纯逻辑模块，不依赖显示器/GUI）。
# 用法：.\test.ps1 [-Clean]
param(
    [switch]$Clean
)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$src = Join-Path $root 'src'
$tests = Join-Path $root 'tests'
$obj = Join-Path $root 'obj-test'
$bin = Join-Path $root 'bin'

if ($Clean) {
    Remove-Item $obj -Recurse -Force -ErrorAction SilentlyContinue
}
New-Item -ItemType Directory -Force $obj, $bin | Out-Null

. (Join-Path $root 'tools\msvc_env.ps1')
Initialize-MsvcEnvironment | Out-Null

$common = @('/nologo', '/c', '/O2', '/MT', '/EHsc', '/std:c++20', '/W4', '/permissive-', '/utf-8', '/DUNICODE', '/D_UNICODE')

$units = @(
    @{ Source = (Join-Path $tests 'test_main.cpp'); Object = (Join-Path $obj 'test_main.obj') },
    @{ Source = (Join-Path $src 'display_config.cpp'); Object = (Join-Path $obj 'display_config.obj') },
    @{ Source = (Join-Path $src 'color_temp.cpp'); Object = (Join-Path $obj 'color_temp.obj') },
    @{ Source = (Join-Path $src 'night_light.cpp'); Object = (Join-Path $obj 'night_light.obj') },
    @{ Source = (Join-Path $src 'ddc_caps.cpp'); Object = (Join-Path $obj 'ddc_caps.obj') },
    @{ Source = (Join-Path $src 'sdr_log.cpp'); Object = (Join-Path $obj 'sdr_log.obj') }
)

Push-Location $root
try {
    foreach ($unit in $units) {
        & cl.exe @common /I $src "/Fo$($unit.Object)" $unit.Source
        if ($LASTEXITCODE -ne 0) { throw "cl failed: $($unit.Source)" }
    }

    $testExe = Join-Path $bin 'SdrTrayTests.exe'
    & link.exe /nologo /MACHINE:X64 /SUBSYSTEM:CONSOLE "/OUT:$testExe" `
        @($units | ForEach-Object { $_.Object }) user32.lib
    if ($LASTEXITCODE -ne 0) { throw "link failed: $LASTEXITCODE" }
}
finally {
    Pop-Location
}

& (Join-Path $bin 'SdrTrayTests.exe')
if ($LASTEXITCODE -ne 0) { throw "tests failed: $LASTEXITCODE" }
