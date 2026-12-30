param(
    [int]$MeasureSeconds = 0,
    [string]$Capture,
    [int]$Warmup = 6,
    [switch]$Profiles,
    [switch]$Staging,
    [switch]$Legacy,
    [string]$Executable
)
$ErrorActionPreference='Stop'
if (Get-Process TrayLoom -ErrorAction SilentlyContinue) { throw 'Exit TrayLoom before starting an isolated test.' }
Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class Win {
 [StructLayout(LayoutKind.Sequential)] public struct Rect { public int l,t,r,b; }
 [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string cls,IntPtr title);
 [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindowEx(IntPtr parent,IntPtr after,string cls,IntPtr title);
 [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h,out Rect rect);
 [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
 [DllImport("user32.dll")] public static extern int GetWindowThreadProcessId(IntPtr h,out int pid);
 [DllImport("user32.dll")] public static extern int GetDpiForWindow(IntPtr h);
 [DllImport("user32.dll")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr dpi);
 [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, int flags);
 [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr h,int msg,IntPtr w,IntPtr l);
 [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern bool PostMessage(IntPtr h,int msg,IntPtr w,IntPtr l);
 [DllImport("user32.dll")] public static extern uint GetGuiResources(IntPtr p, uint flags);
 [DllImport("psapi.dll")] static extern bool GetProcessMemoryInfo(IntPtr p, [Out] byte[] buf, int size);
 public static double PrivateWS(IntPtr p) {
    byte[] buf=new byte[96];
    if (IntPtr.Size!=8 || !GetProcessMemoryInfo(p,buf,buf.Length)) return -1;
    return BitConverter.ToUInt64(buf,80)/1048576.0;
 }
}
'@
$oldDpi=[Win]::SetThreadDpiAwarenessContext([intptr](-4))
$root=Split-Path $PSScriptRoot
if (!$Executable) {
    $source = if ($Staging) { 'build\TrayLoom.exe' } else { 'bin\TrayLoom.exe' }
    $Executable = Join-Path $root $source
}
$Executable = (Resolve-Path -LiteralPath $Executable).Path
$dir = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ('TrayLoom-smoke-'+[guid]::NewGuid().ToString('N')))
$exe=Join-Path $dir.FullName 'TrayLoom.exe'
Copy-Item -LiteralPath $Executable -Destination $exe
if ($Capture) { $Capture=(New-Item -ItemType Directory -Path $Capture -Force).FullName }
function Window([string]$name) {
    $h=[Win]::FindWindow('TrayLoom.'+$name,[intptr]::Zero)
    $owner=0
    if ($h -ne [intptr]::Zero) {
        [void][Win]::GetWindowThreadProcessId($h,[ref]$owner)
        if ($owner -ne $proc.Id) { throw 'Unexpected window owner' }
    }
    return $h
}
function StripWindow {
    if ([Win]::IsWindowVisible($bar)) { return $bar }
    $shell=[Win]::FindWindow('Shell_TrayWnd',[intptr]::Zero)
    $child=[Win]::FindWindowEx($shell,[intptr]::Zero,'TrayLoom.Dock',[intptr]::Zero)
    $owner=0
    if ($child -ne [intptr]::Zero) {
        [void][Win]::GetWindowThreadProcessId($child,[ref]$owner)
        if ($owner -ne $proc.Id) { throw 'Unexpected dock owner' }
        return $child
    }
    return $bar
}
function Bounds($h) {
    $r=New-Object Win+Rect
    if (![Win]::GetWindowRect($h,[ref]$r)) { throw "Window not found: $h" }
    return $r
}
function Send($h,[int]$msg,[int]$w,[int]$l=0) {
    [void][Win]::SendMessage($h,$msg,[intptr]$w,[intptr]$l)
    Start-Sleep -Milliseconds 180
}
function Click($h,$x,$y) {
    $isStrip=$h -eq $bar
    if ($isStrip) { $h=StripWindow }
    $r=Bounds $h
    $scale=if ($isStrip) { [Win]::GetDpiForWindow($h)/96 } else { ($r.r-$r.l)/322 }
    $l=[int]($x*$scale)+65536*[int]($y*$scale)
    Send $h 0x201 1 $l; Send $h 0x202 0 $l
}
function SelectOption($h,$x,$y,[int]$index) {
    $r=Bounds $h
    $scale=($r.r-$r.l)/322
    $l=[int]($x*$scale)+65536*[int]($y*$scale)
    Send $h 0x201 1 $l
    # TrackPopupMenu runs a nested message loop until a choice or Esc.
    [void][Win]::PostMessage($h,0x202,[intptr]::Zero,[intptr]$l)
    $owner=0
    for ($i=0; $i -lt 50; $i++) {
        Start-Sleep -Milliseconds 40
        $popup=[Win]::FindWindow('#32768',[intptr]::Zero)
        if ($popup -eq [intptr]::Zero) { continue }
        [void][Win]::GetWindowThreadProcessId($popup,[ref]$owner)
        if ($owner -eq $proc.Id -and [Win]::IsWindowVisible($popup)) { break }
    }
    if ($i -eq 50) { throw "Menu did not open at $x,$y" }
    Start-Sleep -Milliseconds 350
    if ($index -eq -2) {
        $bounds=Bounds $popup
        $px=$r.l+[int]($x*$scale)
        $py=$r.t+[int]($y*$scale)
        if ($px -ge $bounds.l -and $px -lt $bounds.r -and $py -ge $bounds.t -and $py -lt $bounds.b) {
            [void][Win]::PostMessage($h,0x100,[intptr]27,[intptr]::Zero)
            throw "Menu covers its trigger at $x,$y"
        }
        # Click the same trigger again while the native menu owns the mouse.
        [void][Win]::PostMessage($h,0x201,[intptr]1,[intptr]$l)
        Start-Sleep -Milliseconds 80
        [void][Win]::PostMessage($h,0x202,[intptr]::Zero,[intptr]$l)
        Start-Sleep -Milliseconds 250
        $again=[Win]::FindWindow('#32768',[intptr]::Zero)
        if ($again -ne [intptr]::Zero -and [Win]::IsWindowVisible($again)) {
            [void][Win]::GetWindowThreadProcessId($again,[ref]$owner)
            if ($owner -eq $proc.Id) {
                [void][Win]::PostMessage($h,0x100,[intptr]27,[intptr]::Zero)
                throw "Menu reopened at $x,$y"
            }
        }
        return
    }
    $keys=if ($index -lt 0) { 27 } else { @(40)*($index+1)+@(13) }
    foreach ($key in $keys) {
        [void][Win]::PostMessage($h,0x100,[intptr]$key,[intptr]::Zero)
        Start-Sleep -Milliseconds 50
    }
    for ($i=0; $i -lt 100 -and [Win]::IsWindowVisible($popup); $i++) {
        Start-Sleep -Milliseconds 50
    }
    if ([Win]::IsWindowVisible($popup)) {
        [void][Win]::PostMessage($h,0x100,[intptr]27,[intptr]::Zero)
        throw "Menu did not dismiss at $x,$y"
    }
    Start-Sleep -Milliseconds 180
}
function CaptureWindow($h,$name) {
    $isStrip=$h -eq $bar
    if ($isStrip) { $h=StripWindow }
    $r=Bounds $h
    $width=$r.r-$r.l; $height=$r.b-$r.t
    Write-Host "$name $width x $height at $($r.l),$($r.t)"
    if (!$Capture) { return }
    $bmp=New-Object Drawing.Bitmap($width,$height,[Drawing.Imaging.PixelFormat]::Format24bppRgb)
    $g=[Drawing.Graphics]::FromImage($bmp)
    if ($isStrip) {
        if (![Win]::IsWindowVisible($h)) { throw 'Hidden taskbar strip' }
        try { $g.CopyFromScreen($r.l,$r.t,0,0,$bmp.Size) } finally { $g.Dispose() }
    } else {
        $dc=$g.GetHdc()
        try { $ok=[Win]::PrintWindow($h,$dc,1) } finally { $g.ReleaseHdc($dc); $g.Dispose() }
        if (!$ok) { throw 'Window capture failed' }
    }
    $bmp.Save((Join-Path $Capture "$name.png"),[Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
}
function Stats($p) {
    $p.Refresh()
    [pscustomobject]@{ Name=$p.ProcessName; Id=$p.Id; WS=[math]::Round($p.WorkingSet64/1MB,2); PrivateWS=[math]::Round([Win]::PrivateWS($p.Handle),2); Commit=[math]::Round($p.PrivateMemorySize64/1MB,2); Seconds=$p.TotalProcessorTime.TotalSeconds; GDI=[Win]::GetGuiResources($p.Handle,0); Handles=$p.HandleCount }
}
function Launch {
    $script:proc=Start-Process -FilePath $exe -WorkingDirectory $dir.FullName -PassThru
    # Retain the process handle so Windows PowerShell can read ExitCode after a quick shutdown.
    [void]$proc.Handle
    for ($i=0; $i -lt 100; $i++) {
        Start-Sleep -Milliseconds 100
        if ($proc.HasExited) { throw "App exited $($proc.ExitCode)" }
        $script:bar=Window Strip
        if ([Win]::IsWindowVisible((StripWindow))) { return }
    }
    throw 'Strip not visible (check full-screen mode)'
}
function PinPanel {
    $window=Window Panel
    if ($window -eq [intptr]::Zero) { throw "Panel not found after command; app exited: $($proc.HasExited)" }
    Click $window 24 19
}
function StopApp {
    if ($proc -and !$proc.HasExited) {
        $h=Window Strip
        if ($h -ne [intptr]::Zero) { Send $h 0x111 103 }
        if (!$proc.WaitForExit(10000)) { throw 'App did not quit' }
        if ($proc.ExitCode -ne 0) { throw "Exit code $($proc.ExitCode)" }
    }
}
try {
    if ($Profiles) {
        foreach ($profile in @('13 1 0','13 0 0','13 0 1','15 0 0','15 0 1')) {
            $mask,$float,$temp=$profile.Split(' ')
            Set-Content -Encoding ASCII -LiteralPath (Join-Path $dir.FullName 'TrayLoom.ini') -Value "[TrayLoom]`r`nModules=$mask`r`nFloating=$float`r`nCpuTemp=$temp"
            Launch
            Start-Sleep -Seconds $Warmup
            $stats=Stats $proc
            Write-Host "Mask=$mask Floating=$float CpuTemp=$temp WS=$($stats.WS) PrivateWS=$($stats.PrivateWS) Commit=$($stats.Commit)"
            CaptureWindow $bar "profile-$mask-$float-$temp"
            StopApp
        }
        return
    }
    $iniPath=Join-Path $dir.FullName 'TrayLoom.ini'
    if ($Legacy) { Set-Content -Encoding ASCII -LiteralPath $iniPath -Value "[TrayLoom]`r`nModules=15`r`nInterval=1`r`nCharts=0" }
    Launch
    Start-Sleep -Seconds $Warmup
    $shell=Bounds ([Win]::FindWindow('Shell_TrayWnd',[intptr]::Zero))
    Write-Host "DPI $([Win]::GetDpiForWindow($bar)), taskbar y=$($shell.t)..$($shell.b)"
    if ((Window Panel) -ne [intptr]::Zero) { throw 'Detail window was not lazy' }
    CaptureWindow $bar strip
    $pos=Bounds (StripWindow)
    if ($pos.r -gt ($shell.l+$shell.r)/2) { throw 'Strip left the left half of the desktop' }
    $processes=@($proc)
    if ($Legacy) { $processes+=@(Get-Process Pulse -ErrorAction SilentlyContinue) }
    $before=@($processes | ForEach-Object { Stats $_ })
    $before | Format-Table -AutoSize
    if ($MeasureSeconds -gt 0) {
        $timer=[Diagnostics.Stopwatch]::StartNew()
        $samples=for ($t=0;$t -lt $MeasureSeconds;$t++) {
            Start-Sleep -Milliseconds 1000
            if ((Window Panel) -ne [intptr]::Zero) { throw 'Panel was opened during background measurement' }
            foreach ($item in $processes) { Stats $item }
        }
        $timer.Stop()
        foreach ($start in $before) {
            $set=@($samples | Where-Object Id -eq $start.Id)
            $avg={param($prop) [math]::Round(($set | Measure-Object $prop -Average).Average,2)}
            [pscustomobject]@{Name=$start.Name; Sec=[math]::Round($timer.Elapsed.TotalSeconds,2); LogicalCPU=[Environment]::ProcessorCount; CPU=[math]::Round(100*($set[-1].Seconds-$start.Seconds)/$timer.Elapsed.TotalSeconds/[Environment]::ProcessorCount,4); AvgWS=&$avg WS; AvgPrivateWS=&$avg PrivateWS; AvgCommit=&$avg Commit; MaxWS=($set|Measure-Object WS -Maximum).Maximum; GDI=$set[-1].GDI} | Format-List
        }
    }
    $proc.Refresh()
    Write-Host ('Idle libraries: '+(($proc.Modules | Where-Object { $_.ModuleName -match '^(d2d1|dwrite|nvml|pdh|uiautomationcore)\.dll$' } | ForEach-Object ModuleName) -join ', '))
    Click $bar 21 15
    PinPanel
    Start-Sleep -Milliseconds 2600
    $panel=Window Panel
    CaptureWindow $panel cpu
    SelectOption $panel 256 183 1
    CaptureWindow $panel history
    Click $panel 160 599
    CaptureWindow $panel samples
    Click $panel 23 20
    if ($MeasureSeconds -gt 0) {
        Send $panel 0x100 27
        Start-Sleep -Seconds 3
        Write-Host 'After CPU panel closed:'
        Stats $proc | Format-Table
        Send $bar 0x111 111
        PinPanel
        Start-Sleep -Seconds 3
        Send (Window Panel) 0x100 27
        Start-Sleep -Seconds 8
        if (@(Get-Process TrayLoom).Count -ne 1) { throw 'GPU helper did not exit after closing GPU panel' }
        Write-Host 'After GPU panel closed:'
        Stats $proc | Format-Table
        $proc.Modules | Where-Object { $_.ModuleName -match '^(d2d1|dwrite|nvml|pdh|uiautomationcore)\.dll$' } | Select-Object ModuleName,ModuleMemorySize | Format-Table
    }
    foreach ($n in 1,2,3,4,5,6,7) {
        Send $bar 0x111 (110+$n)
        if ($n -eq 1 -and $MeasureSeconds -gt 0) { PinPanel }
        if ($n -eq 6) { Start-Sleep -Milliseconds 5800 } else { Start-Sleep -Milliseconds 2650 }
        $panel=Window Panel
        CaptureWindow $panel @('cpu','gpu','memory','network','disk','battery','sensors','bluetooth')[$n]
        if ($n -eq 1) { Click $panel 58 181; CaptureWindow $panel vram }
        if ($n -eq 3) {
            $compact=Bounds $panel
            $height=[math]::Round(($compact.b-$compact.t)*322/($compact.r-$compact.l))
            if ([math]::Min([math]::Abs($height-765),[math]::Abs($height-721)) -gt 2) { throw 'Network did not open collapsed' }
            Click $panel 264 ($height-20)
            $expanded=Bounds $panel
            if ([math]::Abs(($expanded.b-$expanded.t)*322/($expanded.r-$expanded.l)-($height+66)) -gt 2) { throw 'Advanced did not expand' }
            CaptureWindow $panel network-advanced
            Click $panel 157 ($height+46)
            Click $panel 24 20
            Click $panel 264 ($height+46)
            $again=Bounds $panel
            if ($again.t -ne $compact.t -or $again.b -ne $compact.b) { throw 'Advanced did not collapse after returning from samples' }
            Click $panel 264 ($height-20)
            Send $bar 0x111 112
            Send $bar 0x111 113
            $again=Bounds (Window Panel)
            if ($again.b-$again.t -ne $compact.b-$compact.t) { throw 'Network retained expanded state after reopening' }
        }
        if ($n -eq 4) { SelectOption $panel 67 273 1; Start-Sleep -Milliseconds 1500; CaptureWindow $panel volume }
    }
    Send $bar 0x111 104
    $panel=Window Panel
    CaptureWindow $panel dashboard
    $r=Bounds $panel
    if ([math]::Abs(($r.b-$r.t)*322/($r.r-$r.l)-320) -gt 2) { throw 'Expected four default modules' }
    Click $panel 37 70
    Click $panel 297 19
    CaptureWindow $panel settings
    Click $panel 283 56
    CaptureWindow $panel about
    Click $panel 44 56
    Click $panel 40 281
    Click $panel 40 319
    SelectOption $panel 120 122 -2
    SelectOption $panel 120 122 1
    SelectOption $panel 120 242 1
    SelectOption $panel 178 202 1
    SelectOption $panel 220 202 1
    Click $panel 291 122
    Click $panel 116 55
    if (!(Get-Content $iniPath -Raw).Contains('English=1')) { throw 'Expected English by default' }
    Click $panel 151 464
    Click $panel 253 464
    if (!(Get-Content $iniPath -Raw).Contains('English=1')) { throw 'English switch was not saved' }
    CaptureWindow $panel english-appearance
    Click $panel 151 464
    if (!(Get-Content $iniPath -Raw).Contains('English=0')) { throw 'Chinese switch was not saved' }
    Click $panel 253 464
    Click $panel 201 108
    Click $panel 44 154
    Click $panel 44 187
    Click $panel 44 226
    CaptureWindow $panel light-settings
    Click $panel 170 56
    Click $panel 201 102
    $initial=Get-Content $iniPath -Raw
    if (!$initial.Contains('Merge=1')) { throw 'Expected grouping by default' }
    Click $panel 54 274
    if (!(Get-Content $iniPath -Raw).Contains('PublicIp=2')) { throw 'Expected IP and region by default' }
    SelectOption $panel 240 406 0
    SelectOption $panel 240 406 -2
    if (!(Get-Content $iniPath -Raw).Contains('PublicIp=0')) { throw 'Collapse changed the lookup mode' }
    SelectOption $panel 240 406 -1
    if (!(Get-Content $iniPath -Raw).Contains('PublicIp=0')) { throw 'Esc changed the lookup mode' }
    SelectOption $panel 240 406 2
    if (!(Get-Content $iniPath -Raw).Contains('PublicIp=2')) { throw 'Region lookup was not selected' }
    SelectOption $panel 240 406 0
    CaptureWindow $panel sampling
    Click $panel 236 56
    CaptureWindow $panel alerts
    Click $panel 283 56
    CaptureWindow $panel english-about
    Click $panel 52 56
    CaptureWindow $panel widgets
    CaptureWindow $bar expanded
    Send $panel 0x100 27
    if ((Window Panel) -ne [intptr]::Zero) { throw 'Escape did not destroy panel' }
    Click $bar 21 15
    $panel=Window Panel
    $r=Bounds $panel
    if ([math]::Abs(($r.b-$r.t)*322/($r.r-$r.l)-422) -gt 2) { throw 'Combined click did not open six-module dashboard' }
    Send $bar 0x111 105
    CaptureWindow $panel paused
    Send $bar 0x111 105
    Send $bar 0x111 110
    PinPanel
    Start-Sleep -Milliseconds 2200
    CaptureWindow (Window Panel) light-cpu
    Send (Window Panel) 0x100 27
    Send $bar 0x111 102
    if ([Win]::IsWindowVisible((StripWindow))) { throw 'Hide failed' }
    Send $bar 0x111 102
    if (![Win]::IsWindowVisible((StripWindow))) { throw 'Show failed' }
    $ini=Get-Content (Join-Path $dir.FullName 'TrayLoom.ini') -Raw
    foreach ($entry in 'Modules=63','Theme=1','Interval=2','Floating=1','Style0=1','Style3=1','Position0=1','Period2=1','Padding2=4','Combined=1','Merge=0','Separator=1','GatewayTest=0','PublicIp=0') {
        if (!$ini.Contains($entry)) { throw "Missing preference $entry" }
    }
    Stats $proc | Format-List
    StopApp
    Launch
    Start-Sleep -Milliseconds 500
    $r=Bounds (StripWindow)
    if ([math]::Abs(($r.r-$r.l)*96/[Win]::GetDpiForWindow($bar)-491) -gt 1) { throw 'Preferences did not survive restart' }
    Send $bar 0x111 101
    $panel=Window Panel
    CaptureWindow $panel english-restart
    Click $panel 170 56
    Click $panel 54 274
    if (!(Get-Content $iniPath -Raw).Contains('Merge=1')) { throw 'Grouping preference did not persist' }
    Click $panel 125 55
    Click $panel 152 464
    if (!(Get-Content $iniPath -Raw).Contains('English=0')) { throw 'English did not persist across restart' }
    StopApp
    $histFile=Join-Path $dir.FullName 'TrayLoom.history'
    if (Test-Path $histFile) { throw 'History was written without opt-in' }
    Set-Content -Encoding ASCII -LiteralPath $iniPath -Value "[TrayLoom]`r`nModules=15`r`nCharts=1`r`nPosition0=99`r`nRows=0"
    Launch
    $r=Bounds (StripWindow)
    if ([math]::Abs(($r.r-$r.l)*96/[Win]::GetDpiForWindow($bar)-354) -gt 1) { throw 'Legacy charts migration failed' }
    Click $bar 21 15
    $r=Bounds (Window Panel)
    if ([math]::Abs(($r.b-$r.t)*322/($r.r-$r.l)-481) -gt 2) { throw 'Zero rows was ignored' }
    Send $bar 0x111 101
    $panel=Window Panel
    Click $panel 170 56
    Click $panel 94 471
    Start-Sleep -Milliseconds 1300
    StopApp
    if ((Get-Item $histFile).Length -le 8) { throw 'Opt-in history was not saved' }
    Launch
    Send $bar 0x111 101
    $panel=Window Panel
    Click $panel 170 56
    Click $panel 94 471
    StopApp
    if ((Get-Item $histFile).Length -ne 8) { throw 'Disabling did not clear local history' }
    Write-Host 'PASS: ZH/EN, eight panels, history, dashboard, settings, pause, restart, legacy config and exit'
} finally {
    try { StopApp } finally { [void][Win]::SetThreadDpiAwarenessContext($oldDpi) }
    if (!$proc -or $proc.HasExited) {
        Remove-Item -LiteralPath $exe
        $iniFile=Join-Path $dir.FullName 'TrayLoom.ini'
        if (Test-Path $iniFile) { Remove-Item -LiteralPath $iniFile }
        $hist=Join-Path $dir.FullName 'TrayLoom.history'
        if (Test-Path $hist) { Remove-Item -LiteralPath $hist }
        Remove-Item -LiteralPath $dir.FullName
    }
}
