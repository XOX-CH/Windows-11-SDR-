param(
    [switch]$Clean
)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$src = Join-Path $root 'src'
$obj = Join-Path $root 'obj'
$bin = Join-Path $root 'bin'

if ($Clean) {
    Remove-Item $obj -Recurse -Force -ErrorAction SilentlyContinue
    Remove-Item $bin -Recurse -Force -ErrorAction SilentlyContinue
}
New-Item -ItemType Directory -Force $obj, $bin | Out-Null

# vcvars64.bat shells out to reg.exe, which locked-down environments block,
# so the build environment is assembled directly from vswhere + the SDK folders.
. (Join-Path $root 'tools\msvc_env.ps1')
$msvc = Initialize-MsvcEnvironment
$sdkRoot = $msvc.SdkRoot

$common = @('/nologo', '/c', '/O2', '/GL', '/MT', '/EHsc', '/std:c++20', '/W4', '/permissive-', '/utf-8', '/DUNICODE', '/D_UNICODE')

Push-Location $root
try {
    & rc.exe /nologo /c 65001 /I $src /fo "$obj\app.res" "$src\app.rc"
    if ($LASTEXITCODE -ne 0) { throw "rc failed: $LASTEXITCODE" }

    & cl.exe @common /I $src /Fo"$obj\display_config.obj" "$src\display_config.cpp"
    if ($LASTEXITCODE -ne 0) { throw "cl display_config failed: $LASTEXITCODE" }

    & cl.exe @common /I $src /Fo"$obj\main.obj" "$src\main.cpp"
    if ($LASTEXITCODE -ne 0) { throw "cl main failed: $LASTEXITCODE" }

    & cl.exe @common /I $src /Fo"$obj\monitor_ddc.obj" "$src\monitor_ddc.cpp"
    if ($LASTEXITCODE -ne 0) { throw "cl monitor_ddc failed: $LASTEXITCODE" }

    & cl.exe @common /I $src /Fo"$obj\color_temp.obj" "$src\color_temp.cpp"
    if ($LASTEXITCODE -ne 0) { throw "cl color_temp failed: $LASTEXITCODE" }

    & cl.exe @common /I $src /Fo"$obj\night_light.obj" "$src\night_light.cpp"
    if ($LASTEXITCODE -ne 0) { throw "cl night_light failed: $LASTEXITCODE" }

    & cl.exe @common /I $src /Fo"$obj\ddc_caps.obj" "$src\ddc_caps.cpp"
    if ($LASTEXITCODE -ne 0) { throw "cl ddc_caps failed: $LASTEXITCODE" }

    & cl.exe @common /I $src /Fo"$obj\sdr_log.obj" "$src\sdr_log.cpp"
    if ($LASTEXITCODE -ne 0) { throw "cl sdr_log failed: $LASTEXITCODE" }

    & link.exe /nologo /LTCG /OPT:REF /OPT:ICF /MACHINE:X64 /SUBSYSTEM:WINDOWS /MANIFEST:NO `
        /OUT:"$bin\SdrTray.exe" `
        "$obj\display_config.obj" "$obj\main.obj" "$obj\monitor_ddc.obj" `
        "$obj\color_temp.obj" "$obj\night_light.obj" "$obj\ddc_caps.obj" "$obj\sdr_log.obj" `
        "$obj\app.res" `
        user32.lib gdi32.lib msimg32.lib shell32.lib advapi32.lib dwmapi.lib shcore.lib ole32.lib dxva2.lib
    if ($LASTEXITCODE -ne 0) { throw "link failed: $LASTEXITCODE" }
}
finally {
    Pop-Location
}

$exe = Join-Path $bin 'SdrTray.exe'
if (-not (Test-Path $exe)) { throw 'SdrTray.exe was not produced.' }

# Authenticode 代码签名（可选）：配置证书后自动签名，减轻 SmartScreen 提示。
#   SDR_SIGN_THUMBPRINT：证书指纹（证书已装入证书存储）
#   SDR_SIGN_PFX + SDR_SIGN_PFX_PASSWORD：PFX 文件路径与密码
$signThumbprint = $env:SDR_SIGN_THUMBPRINT
$signPfx = $env:SDR_SIGN_PFX
if ($signThumbprint -or $signPfx) {
    $signtool = Get-ChildItem (Join-Path $sdkRoot 'bin') -Directory |
        Where-Object { $_.Name -match '^10\.' } |
        Sort-Object { [version]$_.Name } -Descending |
        ForEach-Object { Join-Path $_.FullName 'x64\signtool.exe' } |
        Where-Object { Test-Path $_ } |
        Select-Object -First 1
    if (-not $signtool) { throw 'signtool.exe not found.' }

    $timestamp = 'http://timestamp.digicert.com'
    if ($signThumbprint) {
        & $signtool sign /sha1 $signThumbprint /fd SHA256 /tr $timestamp /td SHA256 $exe
    }
    else {
        & $signtool sign /f $signPfx /p $env:SDR_SIGN_PFX_PASSWORD /fd SHA256 /tr $timestamp /td SHA256 $exe
    }
    if ($LASTEXITCODE -ne 0) { throw "signtool failed: $LASTEXITCODE" }
    "Signed $exe"
}

$item = Get-Item $exe
"Built $($item.FullName) ($([math]::Round($item.Length / 1KB)) KB)"
