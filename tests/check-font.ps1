# Reads back the font/size the game actually applied to its console window.
# Starts snake.exe in a real console, attaches to it, then queries
# GetCurrentConsoleFontEx + GetConsoleTitleW + GetConsoleScreenBufferInfo.
# ASCII-only on purpose: Windows PowerShell 5.1 reads .ps1 as ANSI unless it has a BOM.
param(
    [string]$Exe,
    [string]$GameArgs = ""
)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path $PSScriptRoot -Parent
if (-not $Exe) { $Exe = Join-Path $projectRoot "snake.exe" }

Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class ConF {
    [StructLayout(LayoutKind.Sequential)] public struct COORD { public short X; public short Y; }
    [StructLayout(LayoutKind.Sequential)] public struct SMALL_RECT { public short Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    public struct CONSOLE_FONT_INFO_EX {
        public uint cbSize; public uint nFont; public COORD dwFontSize;
        public uint FontFamily; public uint FontWeight;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string FaceName;
    }
    [StructLayout(LayoutKind.Sequential)]
    public struct CONSOLE_SCREEN_BUFFER_INFO {
        public COORD dwSize; public COORD dwCursorPosition; public ushort wAttributes;
        public SMALL_RECT srWindow; public COORD dwMaximumWindowSize;
    }
    [StructLayout(LayoutKind.Sequential)] public struct KEY_EVENT_RECORD {
        public int bKeyDown; public ushort wRepeatCount; public ushort wVirtualKeyCode;
        public ushort wVirtualScanCode; public char UnicodeChar; public uint dwControlKeyState;
    }
    [StructLayout(LayoutKind.Explicit, Size = 20)] public struct INPUT_RECORD {
        [FieldOffset(0)] public ushort EventType;
        [FieldOffset(4)] public KEY_EVENT_RECORD KeyEvent;
    }
    [DllImport("kernel32.dll", SetLastError=true)] public static extern bool FreeConsole();
    [DllImport("kernel32.dll", SetLastError=true)] public static extern bool AttachConsole(uint pid);
    [DllImport("kernel32.dll", SetLastError=true, CharSet=CharSet.Unicode)]
    public static extern IntPtr CreateFileW(string name, uint access, uint share, IntPtr sec, uint disp, uint flags, IntPtr tmpl);
    [DllImport("kernel32.dll", SetLastError=true, CharSet=CharSet.Unicode)]
    public static extern bool GetCurrentConsoleFontEx(IntPtr h, bool maxWindow, ref CONSOLE_FONT_INFO_EX info);
    [DllImport("kernel32.dll", SetLastError=true)]
    public static extern bool GetConsoleScreenBufferInfo(IntPtr h, out CONSOLE_SCREEN_BUFFER_INFO info);
    [DllImport("kernel32.dll", SetLastError=true, CharSet=CharSet.Unicode)]
    public static extern uint GetConsoleTitleW(System.Text.StringBuilder buf, uint size);
    [DllImport("kernel32.dll", SetLastError=true)]
    public static extern bool WriteConsoleInputW(IntPtr h, INPUT_RECORD[] recs, uint len, out uint written);
}
'@

function Send-Key([string]$text, [int]$vk) {
    $uni = [char]0
    if ($text.Length -gt 0) { $uni = [char]$text[0] }
    $down = New-Object ConF+KEY_EVENT_RECORD
    $down.bKeyDown = 1; $down.wRepeatCount = 1; $down.wVirtualKeyCode = [uint16]$vk
    $down.wVirtualScanCode = 0; $down.UnicodeChar = $uni; $down.dwControlKeyState = 0
    $up = New-Object ConF+KEY_EVENT_RECORD
    $up.bKeyDown = 0; $up.wRepeatCount = 1; $up.wVirtualKeyCode = [uint16]$vk
    $up.wVirtualScanCode = 0; $up.UnicodeChar = $uni; $up.dwControlKeyState = 0
    $r1 = New-Object ConF+INPUT_RECORD; $r1.EventType = 1; $r1.KeyEvent = $down
    $r2 = New-Object ConF+INPUT_RECORD; $r2.EventType = 1; $r2.KeyEvent = $up
    $recs = [Array]::CreateInstance([ConF+INPUT_RECORD], 2)
    $recs[0] = $r1; $recs[1] = $r2
    $written = [uint32]0
    [void][ConF]::WriteConsoleInputW($script:hIn, $recs, 2, [ref]$written)
}

$script:hIn = [IntPtr]::Zero
$proc = $null
try {
    if ($GameArgs -and $GameArgs.Trim().Length -gt 0) {
        $argList = $GameArgs.Split(' ', [StringSplitOptions]::RemoveEmptyEntries)
        $proc = Start-Process -FilePath $Exe -ArgumentList $argList -WorkingDirectory $projectRoot -PassThru
    } else {
        $proc = Start-Process -FilePath $Exe -WorkingDirectory $projectRoot -PassThru
    }
    Start-Sleep -Milliseconds 1500
    if ($proc.HasExited) { throw "game exited immediately, exit code $($proc.ExitCode)" }

    [void][ConF]::FreeConsole()
    if (-not [ConF]::AttachConsole([uint32]$proc.Id)) {
        throw "AttachConsole failed: $([Runtime.InteropServices.Marshal]::GetLastWin32Error())"
    }
    $hOut = [ConF]::CreateFileW("CONOUT$", [uint32]3221225472, [uint32]3, [IntPtr]::Zero, [uint32]3, 0, [IntPtr]::Zero)
    $script:hIn = [ConF]::CreateFileW("CONIN$", [uint32]3221225472, [uint32]3, [IntPtr]::Zero, [uint32]3, 0, [IntPtr]::Zero)

    $fi = New-Object ConF+CONSOLE_FONT_INFO_EX
    $fi.cbSize = [uint32][Runtime.InteropServices.Marshal]::SizeOf([type][ConF+CONSOLE_FONT_INFO_EX])
    $okFont = [ConF]::GetCurrentConsoleFontEx($hOut, $false, [ref]$fi)

    $sb = New-Object System.Text.StringBuilder 256
    [void][ConF]::GetConsoleTitleW($sb, 256)

    $csbi = New-Object ConF+CONSOLE_SCREEN_BUFFER_INFO
    $okInfo = [ConF]::GetConsoleScreenBufferInfo($hOut, [ref]$csbi)

    "game args          : $GameArgs"
    "window title       : $($sb.ToString())"
    if ($okFont) {
        "console font face  : $($fi.FaceName)"
        "console cell (px)  : $($fi.dwFontSize.X) x $($fi.dwFontSize.Y)"
    } else {
        "GetCurrentConsoleFontEx failed: $([Runtime.InteropServices.Marshal]::GetLastWin32Error())"
    }
    if ($okInfo) {
        $cols = $csbi.srWindow.Right - $csbi.srWindow.Left + 1
        $rows = $csbi.srWindow.Bottom - $csbi.srWindow.Top + 1
        "visible window     : $cols x $rows chars  (board needs 66 x 25)"
        if ($okFont) {
            "window size (px)   : $($cols * $fi.dwFontSize.X) x $($rows * $fi.dwFontSize.Y)"
        }
    }

    Send-Key 'q' 0x51
    Start-Sleep -Milliseconds 900
    $code = "still running"
    if ($proc.HasExited) { $code = "$($proc.ExitCode)" }
    "quit with 'q'      : $code"
}
catch {
    "EXCEPTION: $($_.Exception.Message)"
}
finally {
    [void][ConF]::FreeConsole()
    if ($proc -and -not $proc.HasExited) {
        Stop-Process -Id $proc.Id -Force -ErrorAction SilentlyContinue
        "(cleanup) killed pid $($proc.Id)"
    }
}
