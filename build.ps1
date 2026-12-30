param(
    [switch]$Test,
    [switch]$Staging
)

$ErrorActionPreference = 'Stop'
$build = Join-Path $PSScriptRoot 'build\cmake'
$output = if ($Staging) { Join-Path $PSScriptRoot 'build' } else { Join-Path $PSScriptRoot 'bin' }

# Prefer PATH, then the copy bundled with Visual Studio Build Tools.
$cmake = (Get-Command cmake.exe -ErrorAction SilentlyContinue).Source
if (!$cmake) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path -LiteralPath $vswhere) {
        $cmake = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
    }
}
if (!$cmake) { throw 'Install CMake 3.21+ or the C++ CMake tools in Visual Studio.' }

$testing = if ($Test) { 'ON' } else { 'OFF' }
& $cmake -S $PSScriptRoot -B $build -G 'Visual Studio 17 2022' -A x64 "-DBUILD_TESTING=$testing" -DTRAYLOOM_SMOKE_TESTS=OFF
if ($LASTEXITCODE) { throw 'CMake configuration failed.' }
& $cmake --build $build --config Release --parallel
if ($LASTEXITCODE) { throw 'Build failed.' }
if ($Test) {
    $ctest = Join-Path (Split-Path $cmake) 'ctest.exe'
    & $ctest --test-dir $build -C Release --output-on-failure --no-tests=error
    if ($LASTEXITCODE) { throw 'Tests failed.' }
}

& $cmake --install $build --config Release --prefix $output
if ($LASTEXITCODE) { throw 'Install failed. Check whether TrayLoom is running.' }
Get-Item -LiteralPath (Join-Path $output 'TrayLoom.exe') | Select-Object FullName,Length
