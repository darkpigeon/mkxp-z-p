# Deploy an EBOOT to the portable PPSSPP memstick, run it for N seconds, and print
# the homebrew's stdout lines from the PPSSPP log.
#
#   powershell -File psp\tools\run-ppsspp.ps1 -Eboot psp\hello\EBOOT.PBP -Name mkxpz_hello -Seconds 10
#   (use -Seconds 0 to leave PPSSPP open for interactive testing)
param(
    [Parameter(Mandatory = $true)][string]$Eboot,
    [string]$Name = "mkxpz",
    [int]$Seconds = 10,
    [string]$PPSSPP = "E:\psp-tools\ppsspp\PPSSPPWindows64.exe",
    [string]$Filter = "PRINTF|E\[|Exception|crash"
)

$root = Split-Path $PPSSPP
$dir = Join-Path $root "memstick\PSP\GAME\$Name"
New-Item -ItemType Directory -Force $dir | Out-Null
Copy-Item $Eboot (Join-Path $dir "EBOOT.PBP") -Force

$log = Join-Path $root "$Name.log"
Remove-Item $log -ErrorAction SilentlyContinue

$p = Start-Process $PPSSPP -ArgumentList "--windowed", "-d", "--log=$log", (Join-Path $dir "EBOOT.PBP") -PassThru
if ($Seconds -le 0) { Write-Host "PPSSPP running (pid $($p.Id)); log: $log"; exit 0 }

Start-Sleep $Seconds
Stop-Process $p -Force -ErrorAction SilentlyContinue
Start-Sleep 1
Select-String -Path $log -Pattern $Filter | ForEach-Object { $_.Line }
