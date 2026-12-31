param([string]$Executable = 'out\phase3\PortPeek-phase3.exe')

$ErrorActionPreference = 'Stop'
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class Phase3Ui {
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string name, string title);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hwnd);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint pid);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hwnd, uint msg, UIntPtr wp, IntPtr lp);
    [DllImport("user32.dll")] public static extern int GetGuiResources(IntPtr process, int flags);
    [DllImport("user32.dll")] public static extern IntPtr SendMessageTimeout(IntPtr hwnd, uint msg, UIntPtr wp, IntPtr lp, uint flags, uint timeout, out UIntPtr result);
}
'@

function OwnedWindow([string]$class, [int]$pidToCheck) {
    $window = [Phase3Ui]::FindWindow($class, [NullString]::Value)
    [uint32]$windowPid = 0
    if ($window -ne [IntPtr]::Zero) { [void][Phase3Ui]::GetWindowThreadProcessId($window, [ref]$windowPid) }
    if ($windowPid -eq $pidToCheck) { return $window }
    return [IntPtr]::Zero
}

function Metrics($process, [string]$label) {
    $process.Refresh()
    "$label private_bytes=$($process.PrivateMemorySize64) working_set=$($process.WorkingSet64) threads=$($process.Threads.Count) handles=$($process.HandleCount) gdi=$([Phase3Ui]::GetGuiResources($process.Handle,0)) user=$([Phase3Ui]::GetGuiResources($process.Handle,1)) cpu_ms=$($process.TotalProcessorTime.TotalMilliseconds)"
}

$messageClass = 'PortPeek_Hidden_Msg_Class'
$flyoutClass = 'PortPeek_Native_Flyout_Class'
if ([Phase3Ui]::FindWindow($messageClass, [NullString]::Value) -ne [IntPtr]::Zero) { throw 'An existing PortPeek instance owns the tray window.' }
$clock = [Diagnostics.Stopwatch]::StartNew()
$owned = Start-Process -FilePath (Resolve-Path $Executable) -PassThru
try {
    $shell = [IntPtr]::Zero
    $flyout = [IntPtr]::Zero
    while ($clock.ElapsedMilliseconds -lt 10000 -and -not $owned.HasExited) {
        $shell = OwnedWindow $messageClass $owned.Id
        $flyout = OwnedWindow $flyoutClass $owned.Id
        if ($shell -ne [IntPtr]::Zero -and $flyout -ne [IntPtr]::Zero -and [Phase3Ui]::IsWindowVisible($flyout)) { break }
        Start-Sleep -Milliseconds 2
    }
    if ($shell -eq [IntPtr]::Zero -or $flyout -eq [IntPtr]::Zero) { throw "No owned Win32 flyout was observed (shell=$shell flyout=$flyout exited=$($owned.HasExited))." }
    "process_launch_to_visible_ms=$($clock.Elapsed.TotalMilliseconds)"
    Metrics $owned 'open'
    $show = [Phase3Ui]::RegisterWindowMessage('PortPeek_ShowFlyout_Msg_7F8A')
    $opens = @()
    $messageTimes = @()
    for ($i = 0; $i -lt 11; $i++) {
        [void][Phase3Ui]::PostMessage($flyout, 0x100, [UIntPtr]::new([uint32]0x1b), [IntPtr]::Zero)
        $clock.Restart()
        while ((OwnedWindow $flyoutClass $owned.Id) -ne [IntPtr]::Zero -and $clock.ElapsedMilliseconds -lt 1500) { Start-Sleep -Milliseconds 2 }
        if ((OwnedWindow $flyoutClass $owned.Id) -ne [IntPtr]::Zero) { throw 'Escape did not close the owned flyout.' }
        $clock.Restart()
        [void][Phase3Ui]::PostMessage($shell, $show, [UIntPtr]::Zero, [IntPtr]::Zero)
        do {
            $flyout = OwnedWindow $flyoutClass $owned.Id
            if ($flyout -ne [IntPtr]::Zero -and [Phase3Ui]::IsWindowVisible($flyout)) { break }
            Start-Sleep -Milliseconds 2
        } while ($clock.ElapsedMilliseconds -lt 1500)
        if ($flyout -eq [IntPtr]::Zero -or -not [Phase3Ui]::IsWindowVisible($flyout)) { throw 'Reopen did not show the owned flyout.' }
        $opens += $clock.Elapsed.TotalMilliseconds
        [void][Phase3Ui]::PostMessage($flyout, 0x100, [UIntPtr]::new([uint32]0x74), [IntPtr]::Zero)
        $clock.Restart()
        $ignored = [UIntPtr]::Zero
        if ([Phase3Ui]::SendMessageTimeout($flyout, 0, [UIntPtr]::Zero, [IntPtr]::Zero, 2, 500, [ref]$ignored) -eq [IntPtr]::Zero) {
            throw 'The owned flyout did not answer WM_NULL during refresh.'
        }
        $messageTimes += $clock.Elapsed.TotalMilliseconds
        Start-Sleep -Milliseconds 45
    }
    $opens = @($opens | Sort-Object)
    $messageTimes = @($messageTimes | Sort-Object)
    "warm_reopen_ms_median_p95=$($opens[5])/$($opens[10]) wm_null_ms_median_p95=$($messageTimes[5])/$($messageTimes[10]) samples=11"
    Metrics $owned 'after refresh and reopen'
    [void][Phase3Ui]::PostMessage($flyout, 0x100, [UIntPtr]::new([uint32]0x1b), [IntPtr]::Zero)
    Start-Sleep -Milliseconds 50
    Metrics $owned 'hidden start'
    Start-Sleep -Milliseconds 2200
    Metrics $owned 'hidden after 2200 ms'
} catch {
    Write-Host $_
    throw
} finally {
    $shell = OwnedWindow $messageClass $owned.Id
    if ($shell -ne [IntPtr]::Zero) { [void][Phase3Ui]::PostMessage($shell, 0x10, [UIntPtr]::Zero, [IntPtr]::Zero) }
    if ($owned.WaitForExit(5000)) { "owned_exit_code=$($owned.ExitCode)" }
    else { Write-Warning "The test-owned PortPeek process did not exit within five seconds (id=$($owned.Id), shell=$shell)." }
}
