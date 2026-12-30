param([Parameter(Mandatory=$true)][string]$Baseline, [int]$Seconds=30, [string]$Capture)
$ErrorActionPreference='Stop'
if (Get-Process Pulse,TrayLoom -ErrorAction SilentlyContinue) { throw 'Exit both versions before the side-by-side test.' }
$path=(Resolve-Path -LiteralPath $Baseline).Path
$dir=New-Item -ItemType Directory -Path (Join-Path (Split-Path $PSScriptRoot) ('build\baseline-'+[guid]::NewGuid().ToString('N')))
$exe=Join-Path $dir.FullName 'Pulse.exe'
$cfg=Join-Path $dir.FullName 'Pulse.settings.xml'
Copy-Item -LiteralPath $path -Destination $exe
Set-Content -Encoding ASCII -LiteralPath $cfg -Value @'
<Preferences>
  <Light>false</Light><Compact>true</Compact><Floating>false</Floating>
  <CpuTemp>true</CpuTemp><GpuTemp>true</GpuTemp><Interval>1</Interval><Modules>15</Modules>
</Preferences>
'@
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public class BaselineWindow {
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr FindWindow(IntPtr cls, string title);
    [DllImport("user32.dll")] static extern int GetWindowThreadProcessId(IntPtr h, out int pid);
    [DllImport("user32.dll")] static extern bool PostMessage(IntPtr h,int msg,IntPtr wp,IntPtr lp);
    public static bool Close(int id) {
        int pid;
        IntPtr h=FindWindow(IntPtr.Zero,"Pulse \u00b7 \u4efb\u52a1\u680f");
        return h!=IntPtr.Zero && GetWindowThreadProcessId(h,out pid)!=0 && pid==id && PostMessage(h,0x10,IntPtr.Zero,IntPtr.Zero);
    }
}
'@
try {
    $baselineApp=Start-Process -FilePath $exe -WorkingDirectory $dir.FullName -PassThru
    Start-Sleep -Milliseconds 1200
    if ($baselineApp.HasExited) { throw 'Baseline failed to start' }
    & "$PSScriptRoot\Smoke.ps1" -Legacy -Warmup 10 -MeasureSeconds $Seconds -Capture $Capture
} finally {
    if ($baselineApp -and !$baselineApp.HasExited) {
        if (![BaselineWindow]::Close($baselineApp.Id) -or !$baselineApp.WaitForExit(8000)) { throw "Close the test baseline manually: $exe" }
    }
    Remove-Item -LiteralPath $exe,$cfg
    Remove-Item -LiteralPath $dir.FullName
}
