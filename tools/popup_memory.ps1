# Windows x64, Qt MinGW. Run from the repository root with Qt on PATH.
param(
    [string]$Heob = "build/tools/heob64.exe",
    [string]$Build = "build/debug",
    [ValidateSet("minimal", "offscreen")][string]$Platform = "minimal",
    [ValidateRange(2, 10000)][int]$Rounds = 1000,
    [switch]$QuickAddOnly
)

$ErrorActionPreference = "Stop"
$exe = Join-Path $Build "Client/tests/PopupLifecycleTest.exe"
if (!(Test-Path -LiteralPath $exe)) { throw "Build PopupLifecycleTest first" }
if (!(Test-Path -LiteralPath $Heob)) { throw "Specify the path to heob64.exe with -Heob" }
$exe = (Resolve-Path -LiteralPath $exe).Path
$Heob = (Resolve-Path -LiteralPath $Heob).Path
$dir = Join-Path $Build ("popup-" + $Platform + "-" + (Get-Date -Format "yyyyMMdd-HHmmss-fff"))
$dir = (New-Item -ItemType Directory -Path $dir).FullName
Write-Output "Reports $dir"
$previousRounds = $env:MYCHAT_POPUP_ROUNDS
$previousFonts = $env:QT_QPA_FONTDIR
Push-Location -LiteralPath $dir
try {
    $env:MYCHAT_POPUP_ROUNDS = [string]$Rounds
    $env:QT_QPA_FONTDIR = "$env:SystemRoot/Fonts"
    $options = @("-platform", $Platform, "-maxwarnings", "0", "-o", "tests.txt,txt")
    if ($QuickAddOnly) { $options = @("quickAdd") + $options }
    & $Heob -p0 -l2 "-oheap.log" "-xheap.xml" $exe @options
    $code = $LASTEXITCODE
    Get-Content -LiteralPath tests.txt -Tail 4
    Select-String -Path heap.log -Pattern "^leaks|^  sum:|^exit code:" | ForEach-Object Line
    # A passing Qt test does not imply that Heob found no lost allocations.
    if ($code -ne 0 -or !(Select-String -Quiet -Path tests.txt -Pattern "Totals: .* 0 failed,") -or
        !(Select-String -Quiet -Path heap.log -Pattern "^exit code: 0 ")) {
        throw "Check tests.txt and heap.log in $dir"
    }
}
finally {
    Pop-Location
    $env:MYCHAT_POPUP_ROUNDS = $previousRounds
    $env:QT_QPA_FONTDIR = $previousFonts
}
