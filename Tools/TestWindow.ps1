param([ValidateSet('Debug','Release')]$Configuration='Debug')
$ErrorActionPreference='Stop'
Set-Location "$PSScriptRoot\.."
if(!('LabWindowTest' -as [type])){
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class LabWindowTest {
 [DllImport("user32")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr ctx);
 public delegate bool Visitor(IntPtr h,IntPtr param);
 [DllImport("user32")] public static extern bool EnumWindows(Visitor cb,IntPtr data);
 [DllImport("user32")] public static extern uint GetWindowThreadProcessId(IntPtr h,out int pid);
 [DllImport("user32",CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h,System.Text.StringBuilder buf,int n);
 public static IntPtr Find(int pid){
    IntPtr result=IntPtr.Zero;
    EnumWindows((h,v)=>{
        int p;GetWindowThreadProcessId(h,out p);
        if(p==pid){
            var b=new System.Text.StringBuilder(128);GetClassName(h,b,128);
            if(b.ToString()=="BC7Lab"){result=h;return false;}
        }
        return true;
    },IntPtr.Zero);
    return result;
 }
 [DllImport("user32")] public static extern bool PostMessage(IntPtr h,uint m,int w,int l);
 [DllImport("user32")] public static extern bool ShowWindowAsync(IntPtr h,int cmd);
 [DllImport("user32")] public static extern bool IsIconic(IntPtr h);
 [DllImport("user32")] public static extern bool SetWindowPos(IntPtr h,IntPtr z,int x,int y,int w,int height,uint flags);
 [DllImport("user32")] public static extern bool GetClientRect(IntPtr h,out Rect r);
 public struct Rect {public int l,t,r,b;}
}
"@
}
$p=Start-Process "bin\$Configuration\BC7AnalyticalEncoder.exe" -ArgumentList '--compare --size 256 --suite synth' -PassThru -WindowStyle Hidden -RedirectStandardError "obj\$Configuration\window.log"
$oldDpi=[LabWindowTest]::SetThreadDpiAwarenessContext([IntPtr](-4))
$h=[IntPtr]::Zero
try {
    for($n=0;$n -lt 200 -and !$p.HasExited;$n++){
        $p.Refresh()
        $h=[LabWindowTest]::Find($p.Id)
        if($h -ne [IntPtr]::Zero){break}
        Start-Sleep -Milliseconds 150
    }
    if($h -eq [IntPtr]::Zero){throw 'No viewer window'}
    $rect=New-Object LabWindowTest+Rect
    [void][LabWindowTest]::GetClientRect($h,[ref]$rect)
    if($rect.r -ne 1920 -or $rect.b -ne 1080){throw "Wrong initial client size $($rect.r) x $($rect.b)"}
    [void][LabWindowTest]::SetWindowPos($h,[IntPtr]::Zero,0,0,972,638,22)
    foreach($key in 48,49,50,51,52,53,54,65,66,82){
        [void][LabWindowTest]::PostMessage($h,256,$key,0)
        Start-Sleep -Milliseconds 70
    }
    [void][LabWindowTest]::GetClientRect($h,[ref]$rect)
    if($rect.r -ge 1920 -or $rect.r -lt 800){throw 'Resize failed'}
    [void][LabWindowTest]::ShowWindowAsync($h,6)
    Start-Sleep -Milliseconds 450
    if(![LabWindowTest]::IsIconic($h)){throw 'Minimize failed'}
    [void][LabWindowTest]::ShowWindowAsync($h,9)
    Start-Sleep -Milliseconds 450
    if([LabWindowTest]::IsIconic($h)){throw 'Restore failed'}
}finally{
    [void][LabWindowTest]::SetThreadDpiAwarenessContext($oldDpi)
    if($h -ne [IntPtr]::Zero){[void][LabWindowTest]::PostMessage($h,16,0,0)}
}
if(!$p.WaitForExit(10000) -or $p.ExitCode){throw 'Shutdown failed'}
"Window lifecycle passed ($Configuration)"
