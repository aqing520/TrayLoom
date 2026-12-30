param(
    [switch]$Test,
    [switch]$Package,
    [switch]$Stable,
    [switch]$Staging
)

$ErrorActionPreference = 'Stop'
if ($Package) { $Stable = $Staging = $Test = $true }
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

$stableBuild = if ($Stable) { 'ON' } else { 'OFF' }
$testing = if ($Test) { 'ON' } else { 'OFF' }
& $cmake -S $PSScriptRoot -B $build -G 'Visual Studio 17 2022' -A x64 "-DBUILD_TESTING=$testing" "-DTRAYLOOM_STABLE=$stableBuild" -DTRAYLOOM_SMOKE_TESTS=OFF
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

if ($Package) {
    $exe = Get-Item -LiteralPath (Join-Path $output 'TrayLoom.exe')
    $version = $exe.VersionInfo.ProductVersion
    if ($version -notmatch '^\d+\.\d+\.\d+$') { throw 'A stable version is required.' }
    $tag = "v$version"
    $name = "TrayLoom-$tag-windows-x64"
    $folder = (New-Item -ItemType Directory -Path "$output\release\$tag\stable" -Force).FullName
    Copy-Item -LiteralPath $exe.FullName -Destination "$folder\$name.exe"
    Compress-Archive -LiteralPath $exe.FullName,"$PSScriptRoot\LICENSE" -DestinationPath "$folder\$name.zip" -Force
    $hash = (Get-FileHash -LiteralPath "$folder\$name.exe").Hash.ToLowerInvariant()
    $manifest = @{
        tag_name = $tag
        draft = $false
        prerelease = $false
        assets = @(@{name = "$name.exe"; size = $exe.Length; digest = "sha256:$hash"})
    }
    $manifest | ConvertTo-Json -Depth 4 | Set-Content -Encoding Ascii -LiteralPath "$folder\TrayLoom.json"
    @("$name.exe", "$name.zip", 'TrayLoom.json') | ForEach-Object {
        (Get-FileHash -LiteralPath "$folder\$_").Hash.ToLowerInvariant() + "  $_"
    } | Set-Content -Encoding Ascii -LiteralPath "$folder\SHA256SUMS.txt"
    Get-ChildItem -LiteralPath $folder
}
