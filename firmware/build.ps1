# Compile sketches (in parallel). Usage: ./build.ps1 rx_gamepad,tx_hitbox
param([string[]]$Sketch = @('rx_gamepad','tx_hitbox'))
$cli = (Get-Command arduino-cli -ErrorAction SilentlyContinue).Source
if (-not $cli) { $cli = 'C:\Program Files\Arduino CLI\arduino-cli.exe' }
if (-not (Test-Path $cli)) { throw 'arduino-cli not found. Install Arduino CLI first.' }
foreach ($s in $Sketch) { Remove-Item "$PSScriptRoot\$s\build\$s.ino.zip" -ErrorAction SilentlyContinue }  # never flash an old build
$jobs = $Sketch | ForEach-Object { Start-Job -Name $_ { param($root,$s,$cli)
  # The core's packaging step needs Python; the Microsoft Store stub does not count.
  $py = Get-ChildItem "$env:LOCALAPPDATA\Programs\Python\Python3*\python.exe" -ErrorAction SilentlyContinue | Select-Object -Last 1
  if ($py) { $env:Path = "$($py.DirectoryName);" + $env:Path }
  $a = @('compile','-b','Seeeduino:nrf52:xiaonRF52840','--libraries',"$root\lib",'--output-dir',"$root\$s\build",'--no-color')
  if ($s -eq 'rx_gamepad') { $a += '--build-property','compiler.c.elf.extra_flags=-Wl,--wrap=tud_vendor_control_xfer_cb,--wrap=tud_descriptor_bos_cb' }
  $o = & $cli @a "$root\$s" 2>&1 | ForEach-Object { "$_" }
  "== $s exit $LASTEXITCODE"; $o | Select-Object -Last 25 } -ArgumentList $PSScriptRoot,$_,$cli }
$jobs | Wait-Job -Timeout 300 | Receive-Job
$bad = @($Sketch | Where-Object { -not (Test-Path "$PSScriptRoot\$_\build\$_.ino.zip") })
if ($bad) { throw "Build failed: $($bad -join ', '). Do not flash." }
