# End-to-end verification of snake.exe's real Win32 console path:
#   1) start the game in a real console window
#   2) AttachConsole to it, read its screen buffer back (characters + colour attributes)
#   3) inject keystrokes into its input buffer: turn / pause / arrow key / quit
# ASCII-only on purpose: Windows PowerShell 5.1 reads .ps1 as ANSI unless it has a BOM.
param(
    [string]$Exe,
    [string]$WorkDir
)
$ErrorActionPreference = 'Stop'

# Defaults are derived from this script's location (snake-game/tests/ -> snake-game/)
$projectRoot = Split-Path $PSScriptRoot -Parent
if (-not $Exe) { $Exe = Join-Path $projectRoot "snake.exe" }
if (-not $WorkDir) { $WorkDir = $projectRoot }

Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class Con {
    [StructLayout(LayoutKind.Sequential)] public struct COORD {
        public short X; public short Y;
        public COORD(short x, short y) { X = x; Y = y; }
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
    public static extern bool ReadConsoleOutputCharacterW(IntPtr h, [Out] char[] buf, uint len, COORD coord, out uint read);
    [DllImport("kernel32.dll", SetLastError=true)]
    public static extern bool ReadConsoleOutputAttribute(IntPtr h, [Out] ushort[] buf, uint len, COORD coord, out uint read);
    [DllImport("kernel32.dll", SetLastError=true)]
    public static extern bool WriteConsoleInputW(IntPtr h, INPUT_RECORD[] recs, uint len, out uint written);
}
'@

$W = 66; $H = 25
$GENERIC_RW = [uint32]3221225472    # 0xC0000000, written as Int64 so PS 5.1 can cast it
$SHARE_RW = [uint32]3
$OPEN_EXISTING = [uint32]3

$ATTR_HEAD  = 10   # FOREGROUND_GREEN | FOREGROUND_INTENSITY
$ATTR_BODY  = 2    # FOREGROUND_GREEN
$ATTR_WALL  = 11   # GREEN | BLUE | INTENSITY
$ATTR_FOOD  = 12   # RED | INTENSITY
$ATTR_PANEL = 31   # PLAIN(7) | INTENSITY(8) | BACKGROUND_BLUE(16)          -> overlay interior
$ATTR_PANEL_T = 30 # RED(4) | GREEN(2) | INTENSITY(8) | BACKGROUND_BLUE(16) -> overlay border/text
                   # NOTE: Windows colour bits are BGR order: BLUE=1, GREEN=2, RED=4.

$script:hOut = [IntPtr]::Zero
$script:hIn = [IntPtr]::Zero

function Read-Screen {
    $chars = [Array]::CreateInstance([char], $W * $H)
    $attrs = [Array]::CreateInstance([uint16], $W * $H)
    $n = [uint32]0
    $origin = New-Object Con+COORD -ArgumentList 0, 0
    if (-not [Con]::ReadConsoleOutputCharacterW($script:hOut, $chars, [uint32]($W * $H), $origin, [ref]$n)) {
        throw "ReadConsoleOutputCharacterW failed: $([Runtime.InteropServices.Marshal]::GetLastWin32Error())"
    }
    if (-not [Con]::ReadConsoleOutputAttribute($script:hOut, $attrs, [uint32]($W * $H), $origin, [ref]$n)) {
        throw "ReadConsoleOutputAttribute failed: $([Runtime.InteropServices.Marshal]::GetLastWin32Error())"
    }
    $lines = @()
    for ($y = 0; $y -lt $H; $y++) {
        $lines += (-join $chars[($y * $W)..($y * $W + $W - 1)])
    }
    [pscustomobject]@{ Chars = $chars; Attrs = $attrs; Lines = $lines; Text = ($lines -join "`n") }
}

function Find-AttrCell([object]$scr, [int]$attr) {
    for ($i = 0; $i -lt $scr.Attrs.Length; $i++) {
        if ($scr.Attrs[$i] -eq $attr) {
            return [pscustomobject]@{ Row = [int][math]::Floor($i / $W); Col = [int]($i % $W); Index = $i }
        }
    }
    return $null
}

function Count-Attr([object]$scr, [int]$attr) {
    $c = 0
    foreach ($a in $scr.Attrs) { if ($a -eq $attr) { $c++ } }
    return $c
}

function Screen-Hash([object]$scr) {
    $sb = New-Object System.Text.StringBuilder
    foreach ($a in $scr.Attrs) { [void]$sb.Append($a).Append(',') }
    foreach ($c in $scr.Chars) { [void]$sb.Append($c) }
    $md5 = [System.Security.Cryptography.MD5]::Create()
    $bytes = [System.Text.Encoding]::Unicode.GetBytes($sb.ToString())
    return [BitConverter]::ToString($md5.ComputeHash($bytes))
}

function Attr-Histogram([object]$scr) {
    $hist = @{}
    foreach ($a in $scr.Attrs) {
        if ($hist.ContainsKey($a)) { $hist[$a] = $hist[$a] + 1 } else { $hist[$a] = 1 }
    }
    $parts = @()
    foreach ($k in ($hist.Keys | Sort-Object { -$hist[$_] })) {
        $parts += ("{0}:{1}" -f $k, $hist[$k])
    }
    return ($parts -join "  ")
}

function Send-Key([string]$text, [int]$vk, [int]$scan = 0) {
    $uni = [char]0
    if ($text.Length -gt 0) { $uni = [char]$text[0] }
    $down = New-Object Con+KEY_EVENT_RECORD
    $down.bKeyDown = 1
    $down.wRepeatCount = 1
    $down.wVirtualKeyCode = [uint16]$vk
    $down.wVirtualScanCode = [uint16]$scan
    $down.UnicodeChar = $uni
    $down.dwControlKeyState = 0
    $up = New-Object Con+KEY_EVENT_RECORD
    $up.bKeyDown = 0
    $up.wRepeatCount = 1
    $up.wVirtualKeyCode = [uint16]$vk
    $up.wVirtualScanCode = [uint16]$scan
    $up.UnicodeChar = $uni
    $up.dwControlKeyState = 0

    $r1 = New-Object Con+INPUT_RECORD; $r1.EventType = 1; $r1.KeyEvent = $down
    $r2 = New-Object Con+INPUT_RECORD; $r2.EventType = 1; $r2.KeyEvent = $up
    $recs = [Array]::CreateInstance([Con+INPUT_RECORD], 2)
    $recs[0] = $r1; $recs[1] = $r2
    $written = [uint32]0
    if (-not [Con]::WriteConsoleInputW($script:hIn, $recs, 2, [ref]$written)) {
        throw "WriteConsoleInputW failed: $([Runtime.InteropServices.Marshal]::GetLastWin32Error())"
    }
}

$script:logPath = Join-Path $PSScriptRoot "verify-console.log"
Remove-Item $script:logPath -ErrorAction SilentlyContinue
function Say([string]$s) {
    $s
    Add-Content -Path $script:logPath -Value $s -Encoding UTF8
}

$script:pass = 0; $script:fail = 0
function Report([bool]$ok, [string]$name, [string]$extra = "") {
    if ($ok) { $script:pass++ } else { $script:fail++ }
    $tag = "[FAIL]"
    if ($ok) { $tag = "[PASS]" }
    $suffix = ""
    if ($extra) { $suffix = "   ($extra)" }
    Say "$tag  $name$suffix"
}

$proc = $null
try {
    $proc = Start-Process -FilePath $Exe -WorkingDirectory $WorkDir -PassThru
    Start-Sleep -Milliseconds 800
    if ($proc.HasExited) { throw "game exited immediately, exit code $($proc.ExitCode)" }

    [void][Con]::FreeConsole()
    if (-not [Con]::AttachConsole([uint32]$proc.Id)) {
        throw "AttachConsole failed: $([Runtime.InteropServices.Marshal]::GetLastWin32Error())"
    }
    $script:hOut = [Con]::CreateFileW("CONOUT$", $GENERIC_RW, $SHARE_RW, [IntPtr]::Zero, $OPEN_EXISTING, 0, [IntPtr]::Zero)
    $script:hIn  = [Con]::CreateFileW("CONIN$",  $GENERIC_RW, $SHARE_RW, [IntPtr]::Zero, $OPEN_EXISTING, 0, [IntPtr]::Zero)
    if ($script:hOut -eq [IntPtr]::Zero -or $script:hOut.ToInt64() -eq -1) { throw "open CONOUT$ failed" }
    if ($script:hIn  -eq [IntPtr]::Zero -or $script:hIn.ToInt64()  -eq -1) { throw "open CONIN$ failed" }
    Say "attached to console of pid $($proc.Id) - screen buffer $W x $H"
    Say ""

    # --- A: static rendering -------------------------------------------------
    $s0 = Read-Screen
    $head0 = Find-AttrCell $s0 $ATTR_HEAD
    $food  = Find-AttrCell $s0 $ATTR_FOOD
    $wallCount = Count-Attr $s0 $ATTR_WALL
    $bodyCount = Count-Attr $s0 $ATTR_BODY
    Report ($s0.Text.Contains("S N A K E")) "A1 title text rendered"
    Report ($wallCount -ge 100) "A2 walls drawn with colour" "wall cells = $wallCount"
    Report ($bodyCount -ge 1) "A3 snake body drawn (green)" "body cells = $bodyCount"
    Report ($null -ne $head0) "A4 snake head drawn (bright green)" "head row $($head0.Row)"
    $foodRow = "none"
    if ($food) { $foodRow = $food.Row }
    Report ($null -ne $food) "A5 food drawn (bright red)" "food row $foodRow"

    # --- B: 'w' turns the snake up ------------------------------------------
    Send-Key 'r' 0x52                      # restart first: always start from a known state
    Start-Sleep -Milliseconds 250
    Send-Key 'w' 0x57
    Start-Sleep -Milliseconds 700
    $s1 = Read-Screen
    $head1 = Find-AttrCell $s1 $ATTR_HEAD
    $row1 = "n/a"
    if ($head1) { $row1 = $head1.Row }
    Report ($null -ne $head1 -and $head1.Row -lt $head0.Row) "B  'w' turns the snake upward" "head row $($head0.Row) -> $row1"

    # --- C: 'p' pauses (overlay panel + snake frozen) -----------------------
    Send-Key 'r' 0x52
    Start-Sleep -Milliseconds 250
    Send-Key 'p' 0x50
    Start-Sleep -Milliseconds 400
    $s2 = Read-Screen
    Say "  attr histogram (pause frame): $(Attr-Histogram $s2)"
    $panelPaused = Count-Attr $s2 $ATTR_PANEL
    $panelBorder = Count-Attr $s2 $ATTR_PANEL_T
    Report ($panelPaused -ge 40 -and $panelBorder -ge 40) "C1 'p' pauses and overlay panel is drawn" `
        "panel=$panelPaused border=$panelBorder"
    # Whole screen (chars + colours) must stay byte-identical while paused:
    # if the game were still stepping, the snake would move and the hash would change.
    $hash1 = Screen-Hash $s2
    Start-Sleep -Milliseconds 700
    $s2b = Read-Screen
    $hash2 = Screen-Hash $s2b
    Report ($hash1 -eq $hash2) "C2 whole screen frozen while paused" "hash $($hash1.Substring(0,8))"

    Send-Key 'p' 0x50
    Start-Sleep -Milliseconds 250
    $s3 = Read-Screen
    $panelResumed = Count-Attr $s3 $ATTR_PANEL
    Report ($panelResumed -eq 0) "C3 'p' resumes and overlay disappears" "panel cells = $panelResumed"

    # --- D: arrow key (VK_UP = 0x26) ----------------------------------------
    Send-Key 'r' 0x52
    Start-Sleep -Milliseconds 250
    $s3b = Read-Screen
    $headBefore = Find-AttrCell $s3b $ATTR_HEAD
    Send-Key '' 0x26 0x48   # VK_UP + scan code 0x48: UCRT _getch() returns arrows as 0xE0 + scan code
    Start-Sleep -Milliseconds 700
    $s4 = Read-Screen
    $head4 = Find-AttrCell $s4 $ATTR_HEAD
    $rb = "n/a"; $ra = "n/a"
    if ($headBefore) { $rb = $headBefore.Row }
    if ($head4) { $ra = $head4.Row }
    Report ($null -ne $head4 -and $null -ne $headBefore -and $head4.Row -lt $headBefore.Row) `
        "D  Arrow-Up key turns the snake upward" "head row $rb -> $ra"

    # --- F: run into the wall -> game-over overlay --------------------------
    Send-Key 'r' 0x52
    Start-Sleep -Milliseconds 250
    Send-Key 'w' 0x57                      # from the centre it needs ~11 steps to hit the top wall
    Start-Sleep -Milliseconds 2500
    $s5 = Read-Screen
    $panelOver = Count-Attr $s5 $ATTR_PANEL
    Say "  attr histogram (game-over frame): $(Attr-Histogram $s5)"
    Report ($panelOver -ge 100) "F  hitting the wall draws the game-over overlay" "panel cells = $panelOver"

    # --- G: 'r' restarts ----------------------------------------------------
    Send-Key 'r' 0x52
    Start-Sleep -Milliseconds 350
    $s6 = Read-Screen
    $head6 = Find-AttrCell $s6 $ATTR_HEAD
    $panel6 = Count-Attr $s6 $ATTR_PANEL
    $h6 = "n/a"
    if ($head6) { $h6 = $head6.Row }
    Report ($null -ne $head6 -and $panel6 -eq 0) "G  'r' restarts a fresh game" "head row $h6, panel cells = $panel6"

    # --- E: 'q' quits (do this before printing snapshots) -------------------
    Send-Key 'q' 0x51
    Start-Sleep -Milliseconds 1200
    $code = "still running"
    if ($proc.HasExited) { $code = "$($proc.ExitCode)" }
    Report ($proc.HasExited) "E  'q' quits the game" "exit code $code"

    # --- snapshots of the captured screens ----------------------------------
    Say ""
    Say "--- captured screen (mid game) ---"
    foreach ($ln in $s4.Lines) { Say ("|" + $ln.TrimEnd() + "|") }
    Say ""
    Say "--- captured screen (game over) ---"
    foreach ($ln in $s5.Lines) { Say ("|" + $ln.TrimEnd() + "|") }
    Say "--- end of capture ---"
    Say ""
}
catch {
    Say "EXCEPTION: $($_.Exception.Message)"
    $script:fail++
}
finally {
    [void][Con]::FreeConsole()
    if ($proc -and -not $proc.HasExited) {
        Stop-Process -Id $proc.Id -Force -ErrorAction SilentlyContinue
        Say "(cleanup) killed pid $($proc.Id)"
    }
}
Say "RESULT: pass=$($script:pass) fail=$($script:fail)"
