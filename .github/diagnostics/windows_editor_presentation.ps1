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
    $fullLog = Get-Content -LiteralPath $log -Raw
    $first = $fullLog -match '\bPresented first frame\b'
    $resized = $fullLog -match '\bPresented resized frame\b'
    $restored = $fullLog -match '\bPresented restored frame\b'
    Write-Output ("::notice title=Editor frame markers::CTest exit={0}; first={1}; resized={2}; restored={3}" -f $testExit, $first, $resized, $restored)

    $runtimeLines = @($fullLog -split "`r?`n" | Where-Object {
        $_ -match 'event=gpu\.|Presented (first|resized|restored) frame|exited with|D3D12|deadline|viewport waiting|exposed|startup_ns|shutdown_ns|Test Failed'
    } | Select-Object -Last 24)
    $runtime = $runtimeLines -join "`n"
    $runtime = $runtime.Replace('%', '%25').Replace("`r", '%0D').Replace("`n", '%0A')
    Write-Output ("::notice title=Editor GPU runtime evidence::{0}" -f $runtime)
}
exit $testExit
