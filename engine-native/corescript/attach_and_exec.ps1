$dll = (Resolve-Path "build\Release\Syntax.dll").Path
$dllEscaped = $dll -replace '\\','\\\\'

$src = @"
using System;
using System.Runtime.InteropServices;
public static class P {
    [DllImport("$dllEscaped", CallingConvention = CallingConvention.StdCall)]
    public static extern bool Initialize();
    [DllImport("$dllEscaped", CallingConvention = CallingConvention.StdCall)]
    public static extern bool Connect(uint pid);
    [DllImport("$dllEscaped", CallingConvention = CallingConvention.StdCall, CharSet = CharSet.Ansi)]
    public static extern int ExecuteScript(string source, int sourceLen);
    [DllImport("$dllEscaped", CallingConvention = CallingConvention.StdCall)]
    public static extern UInt64 DebugFindCoreGui();
}
"@

Add-Type -TypeDefinition $src -ErrorAction Stop
Write-Host "Initializing..."
$ok = [P]::Initialize(); Write-Host "Initialize returned: $ok"

# Auto-detect Roblox process
$proc = Get-Process -Name "RobloxPlayerBeta" -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $proc) { $proc = Get-Process -Name "Windows10Universal" -ErrorAction SilentlyContinue | Select-Object -First 1 }
if (-not $proc) { Write-Host "No Roblox process found. Start Roblox and try again."; exit 1 }
$targetPid = $proc.Id
Write-Host "Connecting to PID $targetPid..."
$connected = [P]::Connect([uint32]$targetPid); Write-Host "Connect returned: $connected"

if ($connected) {
    Write-Host "Running DebugFindCoreGui() to test CoreGui discovery..."
    $res = [P]::DebugFindCoreGui(); Write-Host "DebugFindCoreGui returned: 0x{0:X}" -f $res
} else {
    Write-Host "Not connected; skipping ExecuteScript"
}
