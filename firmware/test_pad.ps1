# End-to-end test through the Windows XInput API. Needs rx_gamepad and a transmitter that accepts "b <hex>".
param([string]$TxRole = 'tx_hitbox', [switch]$KeepRunning)
. "$PSScriptRoot\boards.ps1"
Add-Type -TypeDefinition @'
using System; using System.Diagnostics; using System.IO.Ports; using System.Runtime.InteropServices; using System.Threading;
public static class Pad {
  [StructLayout(LayoutKind.Sequential)] public struct S { public uint pkt; public ushort b; public byte lt, rt; public short lx, ly, rx, ry; }
  [DllImport("xinput1_4.dll")] public static extern int XInputGetState(int i, out S s);
  public static int Slot(SerialPort rx) {  // find our pad by driving it directly
    rx.Write("u 5000\n"); Thread.Sleep(100); int f = -1;
    for (int i = 0; i < 4; i++) { S s; if (XInputGetState(i, out s) == 0 && s.b == 0x5000) f = i; }
    rx.Write("r\n"); Thread.Sleep(50); return f;
  }
  public static double Wait(int i, ushort want, int ms) {
    var w = Stopwatch.StartNew(); S s;
    while (w.Elapsed.TotalMilliseconds < ms) if (XInputGetState(i, out s) == 0 && s.b == want) return w.Elapsed.TotalMilliseconds;
    return -1;
  }
  public static double[] Run(SerialPort p, string cmd, int slot, int n) {
    var r = new double[n]; var rnd = new Random();
    for (int k = 0; k < n; k++) {
      ushort b = (ushort)(k % 2 == 0 ? 0x1000 : 0);
      Thread.Sleep(4 + rnd.Next(5)); Thread.SpinWait(rnd.Next(20000));
      p.Write(cmd + " " + b.ToString("X") + "\n"); r[k] = Wait(slot, b, 200);
    }
    return r;
  }
}
'@
function Open($s) { $p = New-Object System.IO.Ports.SerialPort (Get-Board $Boards[$s]).Port,115200; $p.DtrEnable=$true; $p.ReadTimeout=3000; $p.Open(); $p }
function Stat($n,$v) { $ok = @($v | Where-Object { $_ -ge 0 } | Sort-Object); "{0}: {1}/{2} arrived, ms median={3:N3} mean={4:N3} p99={5:N3} max={6:N3}" -f $n,$ok.Count,$v.Count,$ok[[int]($ok.Count/2)],($ok | Measure-Object -Average).Average,$ok[[int]($ok.Count*0.99)-1],$ok[-1] }
$rx = Open 'rx_gamepad'; $tx = Open $TxRole; Start-Sleep -Milliseconds 300
try {
  $slot = [Pad]::Slot($rx); "XInput slot: $slot"; if ($slot -lt 0) { return }
  $bad = @(); foreach ($bit in 0,1,2,3,4,5,6,7,8,9,12,13,14,15) { $m = [uint16](1 -shl $bit); $tx.Write("b $('{0:X}' -f $m)`n"); if ([Pad]::Wait($slot,$m,200) -lt 0) { $bad += $bit } }
  $tx.Write("b 0`n"); "14 buttons over radio, failed: $($bad.Count) $bad"
  Start-Sleep -Milliseconds 100; $rx.Write("i`n"); $null = $rx.ReadLine()
  $direct = @(); $radio = @()
  foreach ($i in 1..5) { $direct += [Pad]::Run($rx,'u',$slot,200); $rx.Write("r`n"); Start-Sleep -Milliseconds 50; $radio += [Pad]::Run($tx,'b',$slot,200) }
  Stat 'direct' $direct; Stat 'radio ' $radio
  $rx.Write("i`n"); $rx.ReadLine().Trim()
  if ($KeepRunning) { return }
  # Kill the transmitter while a button is held: the 1200 baud touch stops its firmware.
  $tx.Write("b 1000`n"); "held: $([Pad]::Wait($slot,0x1000,200) -ge 0)"
  $port = $tx.PortName; $tx.Close(); $t = New-Object System.IO.Ports.SerialPort $port,1200; try { $t.DtrEnable=$true; $t.Open(); $t.DtrEnable=$false; $t.Close() } catch {}
  $ms = [Pad]::Wait($slot,0,3000); "released after transmitter stopped: $($ms -ge 0)"
  $rx.Write("i`n"); $rx.ReadLine().Trim()
} catch { "ERROR $_" } finally { $rx.Close(); if ($tx.IsOpen) { $tx.Close() } }
