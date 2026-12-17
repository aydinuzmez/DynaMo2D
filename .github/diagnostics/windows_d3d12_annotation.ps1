param(
    [Parameter(Mandatory = $true)][string]$LogPath,
    [Parameter(Mandatory = $true)][string]$Title
)
$ErrorActionPreference = 'Stop'
$lines = @(Get-Content -LiteralPath $LogPath)
$relevant = @($lines | Where-Object {
    $_ -match 'hresult|process_session|open_input_desktop|enumerated|explicit_warp|error|failed|Presented|qt[.]|qwindows|platform plugin|gpu\.|gpu-smoke|tests passed|Timeout|No tests|shutdown'
})
if ($relevant.Count -eq 0) {
    $relevant = @($lines | Select-Object -Last 12)
}
$text = ($relevant | Select-Object -Last 24) -join "`n"
$text = $text.Replace('%', '%25').Replace("`r", '%0D').Replace("`n", '%0A')
Write-Output ("::notice title={0}::{1}" -f $Title, $text)
