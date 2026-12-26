# Flash each sketch to the board assigned to it in boards.ps1 (in parallel).
param([string[]]$Sketch = @('rx_gamepad','tx_hitbox'))
. "$PSScriptRoot\boards.ps1"
$nu = "$env:LOCALAPPDATA\Arduino15\packages\Seeeduino\hardware\nrf52\1.1.13\tools\adafruit-nrfutil\win32\adafruit-nrfutil.exe"
if (-not (Test-Path $nu)) { throw 'adafruit-nrfutil not found. Install the Seeeduino:nrf52 core 1.1.13 first.' }
foreach ($s in $Sketch) { if (-not (Test-Path "$PSScriptRoot\$s\build\$s.ino.zip")) { throw "$s is not built. Run build.ps1 first." } }
foreach ($s in $Sketch) { if (-not (Get-Board $Boards[$s])) { throw "board for $s not connected" } }  # check all before touching any
foreach ($s in $Sketch) {
  $b = Get-Board $Boards[$s]
  if (-not $b.Boot) { $p = New-Object System.IO.Ports.SerialPort $b.Port,1200; try { $p.DtrEnable=$true; $p.Open(); Start-Sleep -Milliseconds 100; $p.DtrEnable=$false; $p.Close() } catch {} }  # port vanishing here is expected
}
$jobs = foreach ($s in $Sketch) {
  $b = Wait-Board $Boards[$s] $true
  if (-not $b) { throw "$s did not enter the bootloader" }
  Start-Sleep -Milliseconds 700
  Start-Job { param($e,$z,$p,$s) $o = & $e dfu serial -pkg $z -p $p -b 115200 --singlebank; "$s on $p : exit $LASTEXITCODE $($o[-1])" } -ArgumentList $nu,"$PSScriptRoot\$s\build\$s.ino.zip",$b.Port,$s
}
$jobs | Wait-Job -Timeout 60 | Receive-Job
foreach ($s in $Sketch) {
  $b = Wait-Board $Boards[$s] $false
  if (-not $b) { throw "$s did not start after flashing. Press RESET twice quickly and flash again." }
  "$s running: $($b.Port)"
}
