param([Parameter(Mandatory=$true)][string]$Executable)
$ErrorActionPreference='Stop'
Add-Type @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class LwmUi {
  [StructLayout(LayoutKind.Sequential)] public struct Rect { public int L,T,R,B; }
  private delegate bool EnumProc(IntPtr h,IntPtr p);
  [DllImport("user32.dll")] private static extern bool EnumWindows(EnumProc callback,IntPtr p);
  [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr h,out uint pid);
  [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr h,int id);
  [DllImport("user32.dll")] public static extern int GetWindowLongW(IntPtr h,int index);
  [DllImport("user32.dll")] public static extern IntPtr SendMessageW(IntPtr h,uint m,IntPtr w,IntPtr l);
  [DllImport("user32.dll",EntryPoint="SendMessageW",CharSet=CharSet.Unicode)] private static extern IntPtr ReadText(IntPtr h,uint m,IntPtr w,StringBuilder l);
  [DllImport("user32.dll",EntryPoint="SendMessageW",CharSet=CharSet.Unicode)] public static extern IntPtr WriteText(IntPtr h,uint m,IntPtr w,string l);
  [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h,uint m,IntPtr w,IntPtr l);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h,out Rect r);
  [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr h);
  public static string Text(IntPtr h) { var b=new StringBuilder(24000);ReadText(h,0xD,(IntPtr)b.Capacity,b);return b.ToString(); }
  public static IntPtr FindDialog(uint process,int child) {
    IntPtr result=IntPtr.Zero;
    EnumWindows((h,p)=>{uint pid;GetWindowThreadProcessId(h,out pid);if(pid==process&&GetDlgItem(h,child)!=IntPtr.Zero){result=h;return false;}return true;},IntPtr.Zero);return result;
  }
}
'@
$p=Start-Process -FilePath $Executable -PassThru
function Wait-Dialog([int]$Child) {
  $deadline=(Get-Date).AddSeconds(8)
  do {
    $dialog=[LwmUi]::FindDialog([uint32]$p.Id,$Child)
    if($dialog -ne [IntPtr]::Zero){return $dialog}
    if($p.HasExited){throw "Receiver exited during dialog test: $($p.ExitCode)"}
    Start-Sleep -Milliseconds 50
  } while((Get-Date) -lt $deadline)
  throw "Native dialog/resource missing: child $Child"
}
function Open-Dialog([int]$Command,[int]$Child) {
  [LwmUi]::PostMessageW($h,0x111,[IntPtr]$Command,[IntPtr]::Zero)|Out-Null
  return Wait-Dialog $Child
}
function Close-Dialog([IntPtr]$Dialog) {
  [LwmUi]::SendMessageW($Dialog,0x111,[IntPtr]2,[IntPtr]::Zero)|Out-Null
  $deadline=(Get-Date).AddSeconds(5)
  while([LwmUi]::IsWindow($Dialog) -and (Get-Date) -lt $deadline){Start-Sleep -Milliseconds 20}
  if([LwmUi]::IsWindow($Dialog)){throw 'Modal dialog failed to close'}
}
try {
  $deadline=(Get-Date).AddSeconds(20)
  do {Start-Sleep -Milliseconds 100;$p.Refresh();if($p.HasExited){throw "Receiver exited early: $($p.ExitCode)"}} while($p.MainWindowHandle -eq 0 -and (Get-Date) -lt $deadline)
  if($p.MainWindowHandle -eq 0){throw 'Native main window not created'}
  $h=$p.MainWindowHandle
  foreach($id in @(101,106,107,102,103,104,105,108)){if([LwmUi]::GetDlgItem($h,$id) -eq [IntPtr]::Zero){throw "Required main button missing: $id"}}
  # Wait for the bounded initialization task without sending any pairing request.
  $deadline=(Get-Date).AddSeconds(20)
  do {
    $dialog=Open-Dialog 108 1106
    $summary=[LwmUi]::Text([LwmUi]::GetDlgItem($dialog,1106))
    Close-Dialog $dialog
    if($summary -notmatch 'Pairing/connection task: BUSY'){break}
    Start-Sleep -Milliseconds 150
  } while((Get-Date) -lt $deadline)
  if($summary -notmatch 'ADB startup: READY'){throw "Bundled ADB startup was not verified: $summary"}
  $listeners=@(Get-NetTCPConnection -LocalPort 15379 -State Listen -ErrorAction Stop)
  if($listeners.Count -lt 1){throw 'Private ADB listener was not observed'}
  foreach($listener in $listeners){if($listener.LocalAddress -notin @('127.0.0.1','::1')){throw 'Private ADB must listen only on loopback, never the LAN/all interfaces'}}
  $dialog=Open-Dialog 106 1102
  $code=[LwmUi]::GetDlgItem($dialog,1102)
  if(([LwmUi]::GetWindowLongW($code,-16) -band 0x20) -eq 0){throw 'Pairing code edit is not password-masked'}
  if([LwmUi]::SendMessageW($code,0xD5,[IntPtr]::Zero,[IntPtr]::Zero).ToInt32() -ne 6){throw 'Pairing code length is not bounded to six'}
  if([LwmUi]::GetDlgItem($dialog,1101) -eq [IntPtr]::Zero -or [LwmUi]::GetDlgItem($dialog,1103) -eq [IntPtr]::Zero){throw 'Pairing and main connection endpoints are not separate fields'}
  [LwmUi]::WriteText($code,0xC,[IntPtr]::Zero,'123456')|Out-Null # synthetic test value, never submitted
  Close-Dialog $dialog
  $dialog=Open-Dialog 107 1103
  if([LwmUi]::GetDlgItem($dialog,1102) -ne [IntPtr]::Zero){throw 'Direct reconnect must not ask for a pairing code'}
  Close-Dialog $dialog
  $dialog=Open-Dialog 101 1105
  $qr=New-Object LwmUi+Rect
  [LwmUi]::GetWindowRect([LwmUi]::GetDlgItem($dialog,1105),[ref]$qr)|Out-Null
  if(($qr.R-$qr.L) -lt 200 -or ($qr.B-$qr.T) -lt 200){throw 'QR image is too small for this native UI smoke'}
  [LwmUi]::SendMessageW($dialog,0x111,[IntPtr]1,[IntPtr]::Zero)|Out-Null # QR -> official code fallback
  $dialog=Wait-Dialog 1102
  Close-Dialog $dialog
  $dialog=Open-Dialog 108 1106
  $summary=[LwmUi]::Text([LwmUi]::GetDlgItem($dialog,1106))
  if($summary -notmatch 'alpha2' -or $summary.Contains('123456') -or $summary.Contains('WIFI:T:ADB;')){throw 'Local diagnostic summary missing or discloses pairing data'}
  Close-Dialog $dialog
  $before=New-Object LwmUi+Rect
  [LwmUi]::GetWindowRect($h,[ref]$before)|Out-Null
  [LwmUi]::SendMessageW($h,0x100,[IntPtr]122,[IntPtr]0)|Out-Null # F11
  Start-Sleep -Milliseconds 100
  [LwmUi]::SendMessageW($h,0x100,[IntPtr]27,[IntPtr]0)|Out-Null # Escape restores
  Start-Sleep -Milliseconds 100
  $after=New-Object LwmUi+Rect
  [LwmUi]::GetWindowRect($h,[ref]$after)|Out-Null
  if($before.L -ne $after.L -or $before.T -ne $after.T -or $before.R -ne $after.R -or $before.B -ne $after.B){throw 'Fullscreen did not restore window geometry'}
  [LwmUi]::SendMessageW($h,0x10,[IntPtr]0,[IntPtr]0)|Out-Null
  if(-not $p.WaitForExit(20000)){throw 'Receiver did not close cleanly'}
  if($p.ExitCode -ne 0){throw "Receiver returned $($p.ExitCode)"}
  Write-Host 'PASS modern Windows runner: bundled ADB startup, eight buttons, QR/code/manual dialogs, QR-to-code fallback, masked six-digit code, separate ports, secret-free diagnostics, fullscreen restore and close. No phone or Win8 runtime certification.'
} finally {
  if(-not $p.HasExited){Stop-Process -Id $p.Id -Force}
}
