# Send a command to a board's serial port and print what comes back.
# Usage: ./ask.ps1 tx_hitbox i 2     (sketch role, text to send, seconds to listen; prints when the time is up)
param([string]$Role, [string]$Text = '', [double]$Sec = 4)
. "$PSScriptRoot\boards.ps1"
$b = Get-Board $Boards[$Role]
if (-not $b) { throw "board for $Role not connected" }
$p = New-Object System.IO.Ports.SerialPort $b.Port,115200
$p.DtrEnable = $true; $p.Open()
try {
  Start-Sleep -Milliseconds 200
  if ($Text) { $p.Write("$Text`n") }
  $end = (Get-Date).AddSeconds($Sec); $out = ''
  while ((Get-Date) -lt $end) { $out += $p.ReadExisting(); Start-Sleep -Milliseconds 50 }
} finally { $p.Close() }
$out
