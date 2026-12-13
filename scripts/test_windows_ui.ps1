param([Parameter(Mandatory=$true)][string]$Executable)
$ErrorActionPreference='Stop'
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class LwmUi {
  [StructLayout(LayoutKind.Sequential)] public struct Rect { public int L,T,R,B; }
  [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr h,uint m,IntPtr w,IntPtr l);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h,out Rect r);
  [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr h);
}
'@
$p=Start-Process -FilePath $Executable -PassThru
try {
  $deadline=(Get-Date).AddSeconds(20)
  do { Start-Sleep -Milliseconds 150; $p.Refresh(); if($p.HasExited){throw "Receiver exited early: $($p.ExitCode)"} } while($p.MainWindowHandle -eq 0 -and (Get-Date) -lt $deadline)
  if($p.MainWindowHandle -eq 0){throw 'Native main window not created'}
  $h=$p.MainWindowHandle
  $before=New-Object LwmUi+Rect
  [LwmUi]::GetWindowRect($h,[ref]$before)|Out-Null
  [LwmUi]::SendMessage($h,0x100,[IntPtr]122,[IntPtr]0)|Out-Null # F11
  Start-Sleep -Milliseconds 150
  $full=New-Object LwmUi+Rect
  [LwmUi]::GetWindowRect($h,[ref]$full)|Out-Null
  [LwmUi]::SendMessage($h,0x100,[IntPtr]27,[IntPtr]0)|Out-Null # Escape restores
  Start-Sleep -Milliseconds 150
  $after=New-Object LwmUi+Rect
  [LwmUi]::GetWindowRect($h,[ref]$after)|Out-Null
  if($before.L -ne $after.L -or $before.T -ne $after.T -or $before.R -ne $after.R -or $before.B -ne $after.B){throw 'Fullscreen did not restore window geometry'}
  if(-not [LwmUi]::IsWindow($h)){throw 'Native window unexpectedly destroyed'}
  [LwmUi]::SendMessage($h,0x10,[IntPtr]0,[IntPtr]0)|Out-Null
  if(-not $p.WaitForExit(20000)){throw 'Receiver did not close cleanly'}
  if($p.ExitCode -ne 0){throw "Receiver returned $($p.ExitCode)"}
  Write-Host 'PASS native Windows runner: process/window/fullscreen restore/close. No phone or Win8 runtime certified.'
} finally {
  if(-not $p.HasExited){Stop-Process -Id $p.Id -Force}
}
