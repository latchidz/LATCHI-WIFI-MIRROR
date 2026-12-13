param([Parameter(Mandatory=$true)][string]$Executable,[string]$ReportDirectory='')
$ErrorActionPreference='Stop'
Add-Type @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class LwmUi {
  [StructLayout(LayoutKind.Sequential)] public struct Rect { public int L,T,R,B; }
  [StructLayout(LayoutKind.Sequential)] public struct Monitor { public int Size; public Rect Screen,Work; public uint Flags; }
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
  [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h,out Rect r);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h,IntPtr dc,uint flags);
  [DllImport("user32.dll")] public static extern IntPtr GetDC(IntPtr h);
  [DllImport("user32.dll")] public static extern int ReleaseDC(IntPtr h,IntPtr dc);
  [DllImport("gdi32.dll")] public static extern bool BitBlt(IntPtr destination,int x,int y,int width,int height,IntPtr source,int sx,int sy,uint operation);
  [DllImport("user32.dll")] private static extern int MapWindowPoints(IntPtr from,IntPtr to,ref Rect r,uint count);
  [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h,IntPtr after,int x,int y,int w,int hgt,uint flags);
  [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr FindWindowExW(IntPtr parent,IntPtr after,string type,string title);
  [DllImport("user32.dll")] private static extern IntPtr MonitorFromWindow(IntPtr h,uint flags);
  [DllImport("user32.dll",CharSet=CharSet.Unicode)] private static extern bool GetMonitorInfoW(IntPtr monitor,ref Monitor info);
  [DllImport("user32.dll")] public static extern bool RedrawWindow(IntPtr h,IntPtr rect,IntPtr region,uint flags);
  [DllImport("user32.dll")] public static extern uint GetGuiResources(IntPtr process,uint flags);
  [DllImport("kernel32.dll",CharSet=CharSet.Unicode)] private static extern uint GetPrivateProfileStringW(string section,string key,string fallback,StringBuilder value,uint size,string path);
  [DllImport("kernel32.dll",CharSet=CharSet.Unicode)] public static extern bool WritePrivateProfileStringW(string section,string key,string value,string path);
  public static string Preference(string path) { var value=new StringBuilder(32);GetPrivateProfileStringW("display","stretch_fullscreen","unset",value,32,path);return value.ToString(); }
  public static string Text(IntPtr h) { var b=new StringBuilder(24000);ReadText(h,0xD,(IntPtr)b.Capacity,b);return b.ToString(); }
  public static Rect Bounds(IntPtr h,IntPtr parent) { Rect r;GetWindowRect(h,out r);MapWindowPoints(IntPtr.Zero,parent,ref r,2);return r; }
  public static Monitor MonitorFor(IntPtr h) { var m=new Monitor();m.Size=Marshal.SizeOf(m);if(!GetMonitorInfoW(MonitorFromWindow(h,2),ref m))throw new Exception("Monitor lookup failed");return m; }
  public static IntPtr FindDialog(uint process,int child) {
    IntPtr result=IntPtr.Zero;
    EnumWindows((h,p)=>{uint pid;GetWindowThreadProcessId(h,out pid);if(pid==process&&GetDlgItem(h,child)!=IntPtr.Zero){result=h;return false;}return true;},IntPtr.Zero);return result;
  }
}
'@
$Ids=@(101,106,107,102,103,104,105,108,109)
$PreferencePath=Join-Path $env:LOCALAPPDATA 'LATCHI\WiFiMirror\preferences.ini'
$PreviousPreference=[LwmUi]::Preference($PreferencePath)
# Exercise the default on a fresh display preference, without deleting any keys,
# remembered pairing, endpoint or other user state. Restore this one key in finally.
New-Item -ItemType Directory -Force (Split-Path -Parent $PreferencePath)|Out-Null
[LwmUi]::WritePrivateProfileStringW('display','stretch_fullscreen',$null,$PreferencePath)|Out-Null
$p=$null
function Start-Receiver {
  $script:p=Start-Process -FilePath $Executable -PassThru
  $deadline=(Get-Date).AddSeconds(20)
  do {Start-Sleep -Milliseconds 75;$p.Refresh();if($p.HasExited){throw "Receiver exited early: $($p.ExitCode)"}} while($p.MainWindowHandle -eq 0 -and (Get-Date) -lt $deadline)
  if($p.MainWindowHandle -eq 0){throw 'Native main window not created'}
  $script:h=$p.MainWindowHandle
}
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
function Summary {
  $dialog=Open-Dialog 108 1106
  $text=[LwmUi]::Text([LwmUi]::GetDlgItem($dialog,1106))
  Close-Dialog $dialog
  return $text
}
function Assert-Display([string]$Mode,[string]$Preference) {
  $text=Summary
  if(-not $text.Contains("Display active: $Mode") -or -not $text.Contains("Fullscreen preference: $Preference")){throw "Display mode/preference mismatch: $Mode / $Preference"}
}
function Command([int]$Id){[LwmUi]::SendMessageW($h,0x111,[IntPtr]$Id,[IntPtr]::Zero)|Out-Null}
function Key([int]$Code,[long]$Bits=0){[LwmUi]::SendMessageW($h,0x100,[IntPtr]$Code,[IntPtr]$Bits)|Out-Null}
function Close-Receiver {
  [LwmUi]::SendMessageW($h,0x10,[IntPtr]0,[IntPtr]0)|Out-Null
  if(-not $p.WaitForExit(20000)){throw 'Receiver did not close cleanly'}
  if($p.ExitCode -ne 0){throw "Receiver returned $($p.ExitCode)"}
}
function Assert-Layout {
  $client=New-Object LwmUi+Rect;[LwmUi]::GetClientRect($h,[ref]$client)|Out-Null
  $video=[LwmUi]::FindWindowExW($h,[IntPtr]::Zero,'LATCHIWiFiMirrorSurface',$null)
  if($video -eq [IntPtr]::Zero){throw 'Native video child is missing'}
  $v=[LwmUi]::Bounds($video,$h)
  $bounds=@()
  foreach($id in $Ids){
    $button=[LwmUi]::GetDlgItem($h,$id);$r=[LwmUi]::Bounds($button,$h)
    if(-not [LwmUi]::IsWindowVisible($button) -or $r.L -lt 0 -or $r.T -lt 0 -or $r.R -gt $client.R -or $r.B -gt $client.B -or ($r.R-$r.L) -lt 60 -or ($r.B-$r.T) -lt 20){throw "Button clipped or too small: $id"}
    if($r.L -lt $v.R -and $r.R -gt $v.L -and $r.T -lt $v.B -and $r.B -gt $v.T){throw "Button overlaps the video area: $id"}
    foreach($other in $bounds){if($r.L -lt $other.R -and $r.R -gt $other.L -and $r.T -lt $other.B -and $r.B -gt $other.T){throw 'Native action buttons overlap'}}
    $bounds+=,$r
  }
  if($v.L -lt 0 -or $v.T -lt 0 -or $v.R -gt $client.R -or $v.B -gt $client.B -or $v.R-$v.L -lt 200 -or $v.B-$v.T -lt 150){throw 'Windowed video bounds are invalid'}
}
function Assert-Fullscreen {
  $monitor=[LwmUi]::MonitorFor($h);$outer=New-Object LwmUi+Rect;[LwmUi]::GetWindowRect($h,[ref]$outer)|Out-Null
  if($outer.L -ne $monitor.Screen.L -or $outer.T -ne $monitor.Screen.T -or $outer.R -ne $monitor.Screen.R -or $outer.B -ne $monitor.Screen.B){throw 'Fullscreen does not occupy the entire monitor'}
  $client=New-Object LwmUi+Rect;[LwmUi]::GetClientRect($h,[ref]$client)|Out-Null
  $video=[LwmUi]::FindWindowExW($h,[IntPtr]::Zero,'LATCHIWiFiMirrorSurface',$null);$v=[LwmUi]::Bounds($video,$h)
  if($v.L -ne 0 -or $v.T -ne 0 -or $v.R -ne $client.R -or $v.B -ne $client.B){throw 'Video child does not cover the full fullscreen client'}
  foreach($id in $Ids){if([LwmUi]::IsWindowVisible([LwmUi]::GetDlgItem($h,$id))){throw 'A desktop toolbar is covering fullscreen video'}}
}
function Preview-HasTheme($Bitmap) {
  $colors=[System.Collections.Generic.HashSet[int]]::new();$accent=0
  for($y=4;$y -lt $Bitmap.Height;$y+=8){for($x=4;$x -lt $Bitmap.Width;$x+=8){
    $color=$Bitmap.GetPixel($x,$y);$colors.Add($color.ToArgb())|Out-Null
    if($color.G -gt 170 -and $color.B -gt 130 -and $color.R -lt 130){$accent++}
  }}
  return ($colors.Count -ge 20 -and $accent -gt 40)
}
function Save-Preview([string]$Name) {
  if(-not $ReportDirectory){return}
  Add-Type -AssemblyName System.Drawing
  New-Item -ItemType Directory -Force $ReportDirectory|Out-Null
  [LwmUi]::RedrawWindow($h,[IntPtr]::Zero,[IntPtr]::Zero,0x181)|Out-Null
  $client=New-Object LwmUi+Rect;[LwmUi]::GetClientRect($h,[ref]$client)|Out-Null
  $bitmap=[System.Drawing.Bitmap]::new($client.R,$client.B)
  try {
    $graphics=[System.Drawing.Graphics]::FromImage($bitmap);$dc=$graphics.GetHdc()
    try {$printed=[LwmUi]::PrintWindow($h,$dc,1)} finally {$graphics.ReleaseHdc($dc);$graphics.Dispose()}
    $capture='PrintWindow/client'
    if(-not $printed -or -not (Preview-HasTheme $bitmap)){
      # A raw cross-process WM_PRINT with the caller's memory HDC may return
      # success but produce an empty bitmap. Use an OS-owned window DC fallback.
      $source=[LwmUi]::GetDC($h);if($source -eq [IntPtr]::Zero){throw 'Cannot capture the actual native UI client'}
      $graphics=[System.Drawing.Graphics]::FromImage($bitmap);$dc=$graphics.GetHdc()
      try {$copied=[LwmUi]::BitBlt($dc,0,0,$client.R,$client.B,$source,0,0,0x00CC0020)} finally {$graphics.ReleaseHdc($dc);$graphics.Dispose();[LwmUi]::ReleaseDC($h,$source)|Out-Null}
      if(-not $copied){throw 'Actual native UI client copy failed'}
      $capture='window-client DC copy'
    }
    if(-not (Preview-HasTheme $bitmap)){throw 'UI preview is blank or lacks the real dark/teal native theme; do not accept or publish this visual test'}
    foreach($id in $Ids){
      $box=[LwmUi]::Bounds([LwmUi]::GetDlgItem($h,$id),$h);$corner=$bitmap.GetPixel($box.L+1,$box.T+1)
      if($corner.R -gt 100 -or $corner.G -gt 120 -or $corner.B -gt 140){throw "Owner-drawn native button left an unpainted/bright corner: $id"}
    }
    $bitmap.Save((Join-Path $ReportDirectory $Name),[System.Drawing.Imaging.ImageFormat]::Png)
    Write-Host "PASS actual native UI preview: $capture, nonempty colors and teal actions"
  } finally {$bitmap.Dispose()}
}

try {
  Start-Receiver
  foreach($id in $Ids){
    $button=[LwmUi]::GetDlgItem($h,$id)
    if($button -eq [IntPtr]::Zero){throw "Required main button missing: $id"}
    if(([LwmUi]::GetWindowLongW($button,-16) -band 15) -ne 11){throw 'Main actions must remain lightweight, accessible native owner-drawn buttons'}
  }
  Assert-Layout
  # Wait for bounded initialization; no pairing request or phone is supplied.
  $deadline=(Get-Date).AddSeconds(20)
  do {$summary=Summary;if($summary -match 'ADB startup: READY' -and $summary -notmatch 'Pairing/connection task: BUSY'){break};Start-Sleep -Milliseconds 150} while((Get-Date) -lt $deadline)
  if($summary -notmatch 'ADB startup: READY'){throw "Bundled ADB startup was not verified: $summary"}
  $listeners=@(Get-NetTCPConnection -LocalPort 15379 -State Listen -ErrorAction Stop)
  if($listeners.Count -lt 1){throw 'Private ADB listener was not observed'}
  foreach($listener in $listeners){if($listener.LocalAddress -notin @('127.0.0.1','::1')){throw 'Private ADB must listen only on loopback, never the LAN/all interfaces'}}
  Assert-Display 'WINDOWED / FIT' 'STRETCH'
  Save-Preview 'desktop-native-alpha3.png' # idle only; never capture a QR or entered code
  $monitor=[LwmUi]::MonitorFor($h)
  foreach($size in @(@(1024,700),@(1240,820),@(1600,900))){
    $width=[Math]::Min($size[0],$monitor.Work.R-$monitor.Work.L-32);$height=[Math]::Min($size[1],$monitor.Work.B-$monitor.Work.T-32)
    [LwmUi]::SetWindowPos($h,[IntPtr]::Zero,0,0,$width,$height,6)|Out-Null
    Assert-Layout
  }
  [LwmUi]::RedrawWindow($h,[IntPtr]::Zero,[IntPtr]::Zero,0x181)|Out-Null
  $gdiBefore=[LwmUi]::GetGuiResources($p.Handle,0)
  for($i=0;$i -lt 40;$i++){[LwmUi]::RedrawWindow($h,[IntPtr]::Zero,[IntPtr]::Zero,0x181)|Out-Null}
  $gdiAfter=[LwmUi]::GetGuiResources($p.Handle,0)
  if($gdiAfter -gt $gdiBefore+4){throw "Repeated native UI redraw leaks GDI objects: $gdiBefore -> $gdiAfter"}
  Command 109;Assert-Display 'WINDOWED / FIT' 'FIT'
  Command 109;Assert-Display 'WINDOWED / FIT' 'STRETCH'
  $before=New-Object LwmUi+Rect;[LwmUi]::GetWindowRect($h,[ref]$before)|Out-Null
  for($cycle=0;$cycle -lt 3;$cycle++){
    Key 122;Assert-Fullscreen;Assert-Display 'FULLSCREEN / STRETCH' 'STRETCH'
    Key 122 1073741824;Assert-Fullscreen # held F11 must not oscillate
    Command 109;Assert-Fullscreen;Assert-Display 'FULLSCREEN / FIT' 'FIT'
    Command 109;Assert-Display 'FULLSCREEN / STRETCH' 'STRETCH'
    Key 27;Assert-Layout;Assert-Display 'WINDOWED / FIT' 'STRETCH'
  }
  $after=New-Object LwmUi+Rect;[LwmUi]::GetWindowRect($h,[ref]$after)|Out-Null
  if($before.L -ne $after.L -or $before.T -ne $after.T -or $before.R -ne $after.R -or $before.B -ne $after.B){throw 'Fullscreen did not restore window geometry'}
  $dialog=Open-Dialog 106 1102;$code=[LwmUi]::GetDlgItem($dialog,1102)
  if(([LwmUi]::GetWindowLongW($code,-16) -band 0x20) -eq 0){throw 'Pairing code edit is not password-masked'}
  if([LwmUi]::SendMessageW($code,0xD5,[IntPtr]::Zero,[IntPtr]::Zero).ToInt32() -ne 6){throw 'Pairing code length is not bounded to six'}
  if([LwmUi]::GetDlgItem($dialog,1101) -eq [IntPtr]::Zero -or [LwmUi]::GetDlgItem($dialog,1103) -eq [IntPtr]::Zero){throw 'Pairing and main connection endpoints are not separate fields'}
  [LwmUi]::WriteText($code,0xC,[IntPtr]::Zero,'123456')|Out-Null # synthetic, never submitted
  Close-Dialog $dialog
  $dialog=Open-Dialog 107 1103
  if([LwmUi]::GetDlgItem($dialog,1102) -ne [IntPtr]::Zero){throw 'Direct reconnect must not ask for a pairing code'}
  Close-Dialog $dialog
  $dialog=Open-Dialog 101 1105;$qr=New-Object LwmUi+Rect
  [LwmUi]::GetWindowRect([LwmUi]::GetDlgItem($dialog,1105),[ref]$qr)|Out-Null
  if(($qr.R-$qr.L) -lt 200 -or ($qr.B-$qr.T) -lt 200){throw 'QR image is too small for this native UI smoke'}
  [LwmUi]::SendMessageW($dialog,0x111,[IntPtr]1,[IntPtr]::Zero)|Out-Null # QR -> official code fallback
  $dialog=Wait-Dialog 1102;Close-Dialog $dialog
  $summary=Summary
  if($summary -notmatch 'alpha3' -or $summary.Contains('123456') -or $summary.Contains('WIFI:T:ADB;')){throw 'Local diagnostic summary missing or discloses pairing data'}
  Command 109;Assert-Display 'WINDOWED / FIT' 'FIT'
  Close-Receiver
  Start-Receiver;Assert-Display 'WINDOWED / FIT' 'FIT' # persisted across a real restart
  Key 122;Assert-Fullscreen;Assert-Display 'FULLSCREEN / FIT' 'FIT';Key 27
  Command 109;Assert-Display 'WINDOWED / FIT' 'STRETCH'
  Close-Receiver
  if($ReportDirectory){
    @{status='PASS';version='0.1.0-alpha3';host='windows-2022 CI, not owner hardware';native_buttons=9;nonoverlapping_responsive_layout='PASS'; actual_theme_pixels=if($ReportDirectory){'PASS'}else{'not captured in this invocation'}; painted_native_button_corners=if($ReportDirectory){'PASS'}else{'not captured in this invocation'};redraw_gdi_objects_before=$gdiBefore;redraw_gdi_objects_after=$gdiAfter;monitor_and_video_cover_fullscreen=$true;default_fullscreen_stretch=$true;windowed_aspect_fit=$true;original_aspect_alternative=$true;preference_survives_restart=$true;fullscreen_restore_cycles=3;F11_repeat_guard=$true;packaged_adb_ready=$true;loopback_only=$true;pairing_dialogs_and_secret_masking='PASS';phone_tested=$false} | ConvertTo-Json | Out-File (Join-Path $ReportDirectory 'ui-smoke.json') -Encoding utf8
  }
  Write-Host 'PASS native alpha3 UI: nine owner-drawn buttons, responsive non-overlap, stable GDI redraw, whole-monitor fullscreen, stretch/fit modes, F11 repeat, restore, persistent preference, actual ADB/loopback and unchanged secret-safe pairing dialogs. No phone or old-Windows certification.'
} finally {
  if($p -and -not $p.HasExited){Stop-Process -Id $p.Id -Force}
  $restore=if($PreviousPreference -eq 'unset'){$null}else{$PreviousPreference}
  [LwmUi]::WritePrivateProfileStringW('display','stretch_fullscreen',$restore,$PreferencePath)|Out-Null
}
