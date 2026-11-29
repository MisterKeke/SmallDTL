param(
    [Parameter(Mandatory=$true)][string]$QtRoot,
    [Parameter(Mandatory=$true)][string]$CompilerBin,
    [string]$CMakePath = 'cmake',
    [string]$BuildDirectory
)
$ErrorActionPreference = 'Stop'
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
if (!$BuildDirectory) { $BuildDirectory = Join-Path $projectRoot 'build-test' }
$BuildDirectory = [IO.Path]::GetFullPath($BuildDirectory)
$compiler = Join-Path $CompilerBin 'g++.exe'
if (!(Test-Path -LiteralPath (Join-Path $QtRoot 'bin/Qt6Core.dll')) -or !(Test-Path -LiteralPath $compiler)) {
    throw 'Provide a Qt MinGW installation and its compatible compiler directory through QT_ROOT and COMPILER_BIN.'
}
$cmakeQtRoot = $QtRoot.Replace('\', '/')
$cmakeCompiler = $compiler.Replace('\', '/')
$cmakeResourceCompiler = (Join-Path $CompilerBin 'windres.exe').Replace('\', '/')
$cmakeMakeProgram = (Join-Path $CompilerBin 'mingw32-make.exe').Replace('\', '/')
$previousPath = $env:PATH
try {
    $env:PATH = (Join-Path $QtRoot 'bin') + ';' + $CompilerBin + ';' + $previousPath
    & $CMakePath -S $projectRoot -B $BuildDirectory -G 'MinGW Makefiles' '-DCMAKE_BUILD_TYPE=Debug' '-DBUILD_TESTING=ON' "-DCMAKE_PREFIX_PATH:PATH=$cmakeQtRoot" "-DCMAKE_CXX_COMPILER:FILEPATH=$cmakeCompiler" "-DCMAKE_RC_COMPILER:FILEPATH=$cmakeResourceCompiler" "-DCMAKE_MAKE_PROGRAM:FILEPATH=$cmakeMakeProgram"
    if ($LASTEXITCODE -ne 0) { throw 'Test configuration failed.' }
    & $CMakePath --build $BuildDirectory --target ScreenshotHotkeyManagerTests --parallel 4
    if ($LASTEXITCODE -ne 0) { throw 'Test build failed.' }
    $ctest = Join-Path ([IO.Path]::GetDirectoryName((Get-Command $CMakePath).Source)) 'ctest.exe'
    $qtTestLog = Join-Path $BuildDirectory 'qt-test-results.txt'
    if (Test-Path -LiteralPath $qtTestLog) { Remove-Item -LiteralPath $qtTestLog -Force }
    & $ctest --test-dir $BuildDirectory --output-on-failure
    if ($LASTEXITCODE -ne 0) {
        if (Test-Path -LiteralPath $qtTestLog) { Get-Content -LiteralPath $qtTestLog }
        throw 'Tests failed. See qt-test-results.txt and Testing/Temporary/LastTest.log in the build directory.'
    }
    if (Test-Path -LiteralPath $qtTestLog) {
        Select-String -LiteralPath $qtTestLog -Pattern '^Totals:' | ForEach-Object { Write-Output $_.Line }
    }
} finally {
    $env:PATH = $previousPath
}
