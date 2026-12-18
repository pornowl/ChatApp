# Run an offscreen desktop stability test and sample only its own processes.
param(
    [ValidateRange(10, 86400)][int]$Seconds = 1800,
    [string]$Build = "build/debug"
)

$ErrorActionPreference = "Stop"
$client = (Resolve-Path (Join-Path $Build "Client")).Path
$exe = Join-Path $client "DesktopStabilityTest.exe"
if (!(Test-Path -LiteralPath $exe)) { throw "Build DesktopStabilityTest first" }
$run = Join-Path $client ("soak-" + (Get-Date -Format "yyyyMMdd-HHmmss"))
$log = $run + ".txt"
$csv = $run + ".csv"
$info = [Diagnostics.ProcessStartInfo]::new()
$info.FileName = $exe
$info.WorkingDirectory = $client
$info.UseShellExecute = $false
$info.CreateNoWindow = $true
$info.WindowStyle = [Diagnostics.ProcessWindowStyle]::Hidden
$info.Arguments = '-platform offscreen -maxwarnings 0 -o "' + $log + ',txt"'
$info.EnvironmentVariables["MYCHAT_SOAK_SECONDS"] = [string]$Seconds
$info.EnvironmentVariables["QTEST_FUNCTION_TIMEOUT"] = [string](($Seconds + 300) * 1000)
$info.EnvironmentVariables["QT_QPA_FONTDIR"] = "$env:SystemRoot/Fonts"
Write-Output "Log $log"
Write-Output "Samples $csv"
$test = [Diagnostics.Process]::Start($info)
$timer = [Diagnostics.Stopwatch]::StartNew()
while (!$test.WaitForExit(5000)) {
    $test.Refresh()
    $server = Get-CimInstance Win32_Process -Filter "ParentProcessId=$($test.Id) AND Name='ChatScenarioHost.exe'" |
        Select-Object -First 1
    if (!$server) { continue }
    $child = Get-Process -Id $server.ProcessId -ErrorAction SilentlyContinue
    if (!$child -or $test.HasExited) { continue }
    [pscustomobject]@{
        seconds = [int]$timer.Elapsed.TotalSeconds
        clientPrivateMiB = [math]::Round($test.PrivateMemorySize64 / 1MB, 2)
        hostPrivateMiB = [math]::Round($child.PrivateMemorySize64 / 1MB, 2)
        clientHandles = $test.HandleCount
        hostHandles = $child.HandleCount
    } | Export-Csv -LiteralPath $csv -Append -NoTypeInformation
}
Get-Content -LiteralPath $log -Tail 7
exit $test.ExitCode
