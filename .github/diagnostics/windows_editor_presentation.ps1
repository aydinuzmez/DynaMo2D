$ErrorActionPreference = 'Stop'

$triplet = Join-Path $env:FOUNDATION_VCPKG_INSTALL 'x64-windows'
$plugin = @(Get-ChildItem -LiteralPath $triplet -Recurse -File -Filter qwindows.dll |
    Where-Object { $_.DirectoryName -notmatch '\\debug(?:\\|$)' })
if ($plugin.Count -ne 1) {
    Write-Output "::error title=Qt platform plugin::Expected one Release qwindows.dll in the pinned vcpkg triplet. Found $($plugin.Count)."
    exit 1
}
$env:QT_QPA_PLATFORM = 'windows'
$env:QT_QPA_PLATFORM_PLUGIN_PATH = $plugin[0].DirectoryName
$env:QT_DEBUG_PLUGINS = '1'
$env:DYNAMO_TRACE_FIRST_FRAME = '1'
$env:PATH = "$(Join-Path $triplet 'bin');$env:PATH"
Write-Output '::notice title=Qt platform plugin::Using the pinned vcpkg Release qwindows.dll and bin directory.'

& ctest --preset windows-x64-editor-release --no-tests=error -V -R '^editor[.]gpu-smoke$'
$testExit = $LASTEXITCODE
$log = 'build/windows-x64-editor-release/Testing/Temporary/LastTest.log'
if (Test-Path -LiteralPath $log) {
    & ./.github/diagnostics/windows_d3d12_annotation.ps1 -LogPath $log -Title 'Editor presentation smoke'
}
exit $testExit
