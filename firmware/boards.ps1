# Board roles by chip ID, so firmware can never land on the wrong XIAO.
# Fill in your own two IDs. To list them: connect ONE board and run
#   . ./boards.ps1; Show-BoardIds
$Rx = 'PUT_RECEIVER_ID_HERE'
$Tx = 'PUT_TRANSMITTER_ID_HERE'
$Boards = @{ rx_gamepad = $Rx; tx_hitbox = $Tx; bff_check = $Tx }
function Show-BoardIds {
  Get-PnpDevice -PresentOnly -Class Ports -ErrorAction SilentlyContinue | Where-Object { $_.InstanceId -match 'VID_2886' } | ForEach-Object {
    $parent = (Get-PnpDeviceProperty -InstanceId $_.InstanceId -KeyName DEVPKEY_Device_Parent).Data
    "{0}  {1}" -f ($parent -split '\\')[-1], $_.FriendlyName
  }
}
function Get-Board([string]$Id) {  # -> Port, Boot
  if ($Rx -notmatch '^[0-9A-Fa-f]{16}$' -or $Tx -notmatch '^[0-9A-Fa-f]{16}$') { throw 'Write your two 16-digit chip IDs into boards.ps1 first (Show-BoardIds lists them).' }
  if ($Rx -eq $Tx) { throw 'boards.ps1: $Rx and $Tx are the same ID. They must be two different boards.' }
  Get-PnpDevice -PresentOnly -Class Ports -ErrorAction SilentlyContinue | Where-Object { $_.InstanceId -match 'VID_2886' } | ForEach-Object {
    $parent = (Get-PnpDeviceProperty -InstanceId $_.InstanceId -KeyName DEVPKEY_Device_Parent).Data
    if ($parent -like "*\$Id" -and $_.FriendlyName -match '(COM\d+)') { [pscustomobject]@{ Port = $Matches[1]; Boot = ($_.InstanceId -match 'PID_00') } }
  } | Select-Object -First 1
}
function Wait-Board([string]$Id, [bool]$Boot, [int]$Sec = 12) {
  $end = (Get-Date).AddSeconds($Sec)
  do { $b = Get-Board $Id; if ($b -and $b.Boot -eq $Boot) { return $b }; Start-Sleep -Milliseconds 300 } until ((Get-Date) -gt $end)
}
