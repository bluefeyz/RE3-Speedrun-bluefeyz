# RE3 Speedrun - installer and updater (Windows PowerShell 5.1, no extra software needed)
# Installs the mod into an existing RE3 folder (Simplified Chinese PC version) and updates it from GitHub.
# Classic REbirth 1.0.3.0 is needed too: if it is missing, the installer takes it from the official zip the player downloaded.
Add-Type -AssemblyName System.Windows.Forms, System.Drawing, System.IO.Compression.FileSystem
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$Repo      = 'bluefeyz/RE3-Speedrun-bluefeyz'
$Here      = Split-Path -Parent $PSScriptRoot          # repository / download root
$ExeSpeed  = 'BIOHAZARD (R) 3 Speedrun.exe'
$PrefDir   = Join-Path $env:APPDATA 'RE3Speedrun'
$PrefFile  = Join-Path $PrefDir 'game_folder.txt'

# Releases are signed by the author (tools/sign_release.ps1). An update is installed only if manifest.sig matches this key
# and every file matches manifest.txt, so a hacked repository or download cannot push other code to players.
$ReleaseKey = '<RSAKeyValue><Modulus>wEiEkE67kVljmE5EOdqAE34XfX15uyCbhNPT+dXuJZrxZHMAER5B31LOblolt8CoPdjfvxSCPe1D2AdV1adkNtXR89ySvcMJQlbm7zKfKbmyBUqzoAvKBj5Stfx9BYaINzrG/Un4lVxMVAQWKSDWcagPAJkU0OP9PpCpOzzxgkDRyWFDhfCRGIvMoSVt1CKxl3E1YRlWi+8gicBIr7kt2lsrduxLgZOTVGGJvls9zXffZ9scA4ppdK0+aGoZzIgCGsWYHkTklGD+CXViR/lY1YbcptrB7DRbq82PdJkEjHsMRYr1rehKGjoXE6eFFBPM3sff0gtzzhflV1bwEiaeIhF4gtbGRlVFhCUj5QqoFFJ1qb1A6WomI/tz86X/mGVt3NXHwwYBZjQdOrny2Hq4vVH4VaQV1VdagpNKOBYpU1HbI243yAW4RUxMtLe4lCtrIRAAP8CkjiKOC9F3XeWur3HFJIMNK92waKHJHxhJ8H4FCg9F+J+/STEmoqbVVHgx</Modulus><Exponent>AQAB</Exponent></RSAKeyValue>'

function Test-Release([string]$src) {
    $m = Join-Path $src 'manifest.txt'; $s = Join-Path $src 'manifest.sig'
    if (-not (Test-Path -LiteralPath $m) -or -not (Test-Path -LiteralPath $s)) { throw 'This download is not signed by the author: nothing was installed.' }
    $mb = [IO.File]::ReadAllBytes($m)
    $rsa = New-Object Security.Cryptography.RSACryptoServiceProvider; $rsa.FromXmlString($ReleaseKey)
    $ok = $false; try { $ok = $rsa.VerifyData($mb, [Security.Cryptography.CryptoConfig]::MapNameToOID('SHA256'), [Convert]::FromBase64String(([IO.File]::ReadAllText($s)).Trim())) } catch { }
    if (-not $ok) { throw 'The signature of this download is wrong: nothing was installed.' }
    $want = @{}
    foreach ($l in [Text.Encoding]::UTF8.GetString($mb).Split("`n")) { if ($l -match '^([0-9a-f]{64})  (.+)$') { $want[$Matches[2]] = $Matches[1] } }
    $have = @('Install RE3 Speedrun.bat', 'version.txt') + (Get-ChildItem -LiteralPath (Join-Path $src 'installer'), (Join-Path $src 'files') -Recurse -File | ForEach-Object { $_.FullName.Substring($src.TrimEnd('\').Length + 1).Replace('\', '/') })
    foreach ($f in $have) {
        $p = Join-Path $src $f
        if (-not $want.ContainsKey($f) -or -not (Test-Path -LiteralPath $p) -or (Get-Sha ([IO.File]::ReadAllBytes($p))) -ne $want[$f]) { throw "File not signed by the author ($f): nothing was installed." }
    }
    foreach ($f in $want.Keys) { if (-not (Test-Path -LiteralPath (Join-Path $src $f))) { throw "Signed file missing ($f): nothing was installed." } }
}

function Expand-Safe([string]$zip, [string]$dest) {   # refuses entries that would land outside $dest
    $root = [IO.Path]::GetFullPath($dest).TrimEnd('\') + '\'
    $z = [IO.Compression.ZipFile]::OpenRead($zip)
    try {
        foreach ($e in $z.Entries) {
            $t = [IO.Path]::GetFullPath((Join-Path $root $e.FullName))
            if (-not $t.StartsWith($root, [StringComparison]::OrdinalIgnoreCase)) { throw 'Damaged download: nothing was installed.' }
            if ($e.FullName.EndsWith('/')) { New-Item -ItemType Directory -Force $t | Out-Null; continue }
            New-Item -ItemType Directory -Force (Split-Path -Parent $t) | Out-Null
            [IO.Compression.ZipFileExtensions]::ExtractToFile($e, $t, $true)
        }
    } finally { $z.Dispose() }
}

function Get-Sha([byte[]]$b) { -join ([Security.Cryptography.SHA256]::Create().ComputeHash($b) | ForEach-Object { $_.ToString('x2') }) }

function Read-Patch([string]$file) {
    $p = [IO.File]::ReadAllBytes($file)
    if ([Text.Encoding]::ASCII.GetString($p, 0, 8) -ne 'RE3SPDP1') { throw 'ddraw.patch is damaged.' }
    @{ Bytes = $p; NewSize = [BitConverter]::ToUInt32($p, 12)
       OrigSha = -join ($p[16..47] | ForEach-Object { $_.ToString('x2') })
       NewSha  = -join ($p[48..79] | ForEach-Object { $_.ToString('x2') }) }
}

function Apply-Patch([byte[]]$orig, $patch) {   # same format as tools/make_patch.py
    $out = New-Object byte[] $patch.NewSize
    [Array]::Copy($orig, $out, [Math]::Min($orig.Length, $out.Length))
    $p = $patch.Bytes; $i = 80
    while ($i -lt $p.Length) {
        $off = [BitConverter]::ToUInt32($p, $i); $len = [BitConverter]::ToUInt32($p, $i + 4)
        [Array]::Copy($p, $i + 8, $out, $off, $len); $i += 8 + $len
    }
    if ((Get-Sha $out) -ne $patch.NewSha) { throw 'Patched ddraw.dll does not match the expected result.' }
    $out
}

Add-Type -TypeDefinition @'
public static class Re3Crc {
    public static uint Crc(byte[] b, int off, int len) {   // CRC-32, same as zlib
        uint c = 0xFFFFFFFF;
        for (int i = off; i < off + len; i++) { c ^= b[i]; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (uint)-(int)(c & 1)); }
        return ~c;
    }
}
'@
$ChineseCode = [uint32]3206878188   # 0xBF2513EC   # Classic REbirth's own check: CRC-32 of the 0x7800 code bytes at RVA 0x1000

function Get-CodeHash([string]$file) {   # $null if not a plain Windows exe
    try {
        $b = [IO.File]::ReadAllBytes($file)
        $pe = [BitConverter]::ToInt32($b, 0x3C); $n = [BitConverter]::ToUInt16($b, $pe + 6); $opt = [BitConverter]::ToUInt16($b, $pe + 20)
        $sec = $pe + 24 + $opt
        for ($i = 0; $i -lt $n; $i++) {
            $o = $sec + 40 * $i; $va = [BitConverter]::ToUInt32($b, $o + 12); $raw = [BitConverter]::ToUInt32($b, $o + 16); $ptr = [BitConverter]::ToUInt32($b, $o + 20)
            if ($va -le 0x1000 -and 0x1000 + 0x7800 -le $va + $raw) { return [Re3Crc]::Crc($b, [int]($ptr + 0x1000 - $va), 0x7800) }
        }
    } catch { }
    $null
}

function Find-GameExe([string]$dir) {   # the Simplified Chinese RE3 exe, whatever its name
    Get-ChildItem -LiteralPath $dir -Filter *.exe -File -ErrorAction SilentlyContinue |
        Where-Object { $_.Length -gt 1MB -and (Get-CodeHash $_.FullName) -eq $ChineseCode } | Select-Object -First 1
}

function Resolve-GameFolder([string]$dir) {   # the folder itself, or one of its subfolders (a Steam root, for example)
    if (-not $dir -or -not (Test-Path -LiteralPath $dir)) { return $null }
    foreach ($d in @((Get-Item -LiteralPath $dir).FullName) + @(Get-ChildItem -LiteralPath $dir -Directory -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName })) {
        if (Find-GameExe $d) { return $d }
    }
    $null
}

function Find-RebirthDdraw($patch) {   # Classic REbirth's ddraw.dll from an official zip in the Downloads folder
    $dl = Join-Path $env:USERPROFILE 'Downloads'
    # only Classic REbirth's own zips (re3cr-....zip): never open the player's other downloads
    foreach ($z in Get-ChildItem -LiteralPath $dl -Filter 're3cr*.zip' -File -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending) {
        try {
            $zip = [IO.Compression.ZipFile]::OpenRead($z.FullName)
            try {
                foreach ($e in $zip.Entries) {
                    if ($e.Name -ne 'ddraw.dll') { continue }
                    $ms = New-Object IO.MemoryStream; $s = $e.Open(); $s.CopyTo($ms); $s.Close()
                    $b = $ms.ToArray()
                    if ((Get-Sha $b) -eq $patch.OrigSha) { return $b }
                }
            } finally { $zip.Dispose() }
        } catch { }
    }
    $null
}
$RebirthPage = 'https://classicrebirth.com/index.php/download/resident-evil-3-classic-rebirth/'

function Set-IniValue([string]$file, [string]$key, [string]$value) {
    $t = [IO.File]::ReadAllText($file)
    $t = [Regex]::Replace($t, "(?m)^$key\s*=.*$", "$key = $value")
    [IO.File]::WriteAllText($file, $t, [Text.Encoding]::ASCII)
}

function Install-Speedrun([string]$src, [string]$game, [scriptblock]$log) {
    if (Get-Process | Where-Object { $_.Path -and $_.Path.StartsWith($game, 'OrdinalIgnoreCase') }) { throw 'Close the game first.' }
    $bak = Join-Path $game '_backup_speedrun'
    New-Item -ItemType Directory -Force $bak | Out-Null

    # 1) ddraw.dll: apply our changes to the player's own Classic REbirth (never shipped here)
    $patch = Read-Patch (Join-Path $src 'files\ddraw.patch')
    $dd = Join-Path $game 'ddraw.dll'; $ddOrig = Join-Path $bak 'ddraw.dll.original'
    $cur = if (Test-Path -LiteralPath $dd) { [IO.File]::ReadAllBytes($dd) } else { $null }; $curSha = if ($cur) { Get-Sha $cur } else { '' }
    if ($curSha -eq $patch.NewSha) { & $log 'ddraw.dll: already up to date.' }
    else {
        if ($curSha -eq $patch.OrigSha) { [IO.File]::WriteAllBytes($ddOrig, $cur); $base = $cur }
        elseif ((Test-Path -LiteralPath $ddOrig) -and ((Get-Sha ([IO.File]::ReadAllBytes($ddOrig))) -eq $patch.OrigSha)) { $base = [IO.File]::ReadAllBytes($ddOrig) }
        elseif ($base = Find-RebirthDdraw $patch) {
            if ($cur -and -not (Test-Path -LiteralPath (Join-Path $bak 'ddraw.dll.before'))) { [IO.File]::WriteAllBytes((Join-Path $bak 'ddraw.dll.before'), $cur) }
            [IO.File]::WriteAllBytes($ddOrig, $base); & $log 'Classic REbirth 1.0.3.0 found in your Downloads folder.'
        }
        else {
            Start-Process $RebirthPage
            throw "Classic REbirth 1.0.3.0 is needed. Its download page just opened: download the zip (keep it in your Downloads folder, no need to unzip), then click Install again."
        }
        [IO.File]::WriteAllBytes($dd, (Apply-Patch $base $patch))
        & $log 'ddraw.dll: patched (original saved in _backup_speedrun).'
    }

    # 2) mod files (player files - hotkeys, layout, settings, PB, runs - are not in the package, so they are kept)
    $from = Join-Path $src 'files\_hd_outils'
    Get-ChildItem -LiteralPath $from -Recurse -File | ForEach-Object {
        $to = Join-Path (Join-Path $game '_hd_outils') $_.FullName.Substring($from.Length + 1)
        New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null
        Copy-Item -LiteralPath $_.FullName $to -Force
    }
    & $log 'Mod files installed.'

    # 3) REbirth settings: start the game directly (no REbirth window); HD loader on if HD textures are present
    $ini = Join-Path $game 'config.ini'
    if (-not (Test-Path -LiteralPath $ini)) {   # fresh install: REbirth fills in everything else with its defaults
        [IO.File]::WriteAllText($ini, "[DLL]`r`nBootConfig = 0`r`nHDTextures = 0`r`n", [Text.Encoding]::ASCII)
    }
    if (Test-Path -LiteralPath $ini) {
        if (-not (Test-Path -LiteralPath (Join-Path $bak 'config.ini'))) { Copy-Item -LiteralPath $ini (Join-Path $bak 'config.ini') }
        Set-IniValue $ini 'BootConfig' '0'
        if (Test-Path -LiteralPath (Join-Path $game 'hires')) { Set-IniValue $ini 'HDTextures' '1' }
        & $log 'config.ini: game starts directly.'
    }

    # 4) game exe under the speedrun name (the original stays) + desktop shortcut
    $exe = Join-Path $game $ExeSpeed
    if (-not (Test-Path -LiteralPath $exe)) { Copy-Item -LiteralPath (Find-GameExe $game).FullName $exe; & $log "Created $ExeSpeed." }
    $ws = New-Object -ComObject WScript.Shell
    $lnk = $ws.CreateShortcut((Join-Path ([Environment]::GetFolderPath('Desktop')) 'RE3 Speedrun.lnk'))
    $lnk.TargetPath = $exe; $lnk.WorkingDirectory = $game; $lnk.Save()
    & $log 'Desktop shortcut: RE3 Speedrun.'

    Copy-Item -LiteralPath (Join-Path $src 'version.txt') (Join-Path $game '_hd_outils\speedrun_version.txt') -Force
    New-Item -ItemType Directory -Force $PrefDir | Out-Null; Set-Content -LiteralPath $PrefFile $game
}

function Get-LocalVersion([string]$game) {
    $f = Join-Path $game '_hd_outils\speedrun_version.txt'
    if (Test-Path -LiteralPath $f) { (Get-Content -LiteralPath $f -TotalCount 1).Trim() } else { $null }
}
function Get-RemoteVersion { (Invoke-WebRequest -UseBasicParsing "https://raw.githubusercontent.com/$Repo/main/version.txt?t=$([DateTime]::Now.Ticks)").Content.Trim() }

function Update-Speedrun([string]$game, [scriptblock]$log) {
    $tmp = Join-Path $env:TEMP ('re3speedrun_' + [Guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory $tmp | Out-Null
    try {
        & $log 'Downloading the latest version...'
        Invoke-WebRequest -UseBasicParsing "https://github.com/$Repo/archive/refs/heads/main.zip" -OutFile (Join-Path $tmp 'main.zip')
        Expand-Safe (Join-Path $tmp 'main.zip') $tmp
        $src = Get-ChildItem -LiteralPath $tmp -Directory | Select-Object -First 1
        Test-Release $src.FullName
        & $log 'Signature checked: this version comes from the author.'
        Install-Speedrun $src.FullName $game $log
    } finally { Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue }
}

if ($env:RE3SPEEDRUN_NOUI) { return }   # tests: load the functions only

# ---------- window ----------
$f = New-Object Windows.Forms.Form -Property @{ Text = 'RE3 Speedrun - Installer'; Size = '560,380'; StartPosition = 'CenterScreen'; FormBorderStyle = 'FixedDialog'; MaximizeBox = $false }
$lbl = New-Object Windows.Forms.Label -Property @{ Text = 'Your Resident Evil 3 folder (Simplified Chinese PC version):'; Location = '12,12'; AutoSize = $true }
$box = New-Object Windows.Forms.TextBox -Property @{ Location = '12,34'; Width = 430 }
$browse = New-Object Windows.Forms.Button -Property @{ Text = 'Browse...'; Location = '450,32'; Width = 82 }
$install = New-Object Windows.Forms.Button -Property @{ Text = 'Install'; Location = '12,68'; Width = 120; Height = 30 }
$update = New-Object Windows.Forms.Button -Property @{ Text = 'Check for updates'; Location = '140,68'; Width = 140; Height = 30 }
$ver = New-Object Windows.Forms.Label -Property @{ Location = '290,76'; AutoSize = $true }
$out = New-Object Windows.Forms.TextBox -Property @{ Location = '12,110'; Size = '520,215'; Multiline = $true; ReadOnly = $true; ScrollBars = 'Vertical' }
$f.Controls.AddRange(@($lbl, $box, $browse, $install, $update, $ver, $out))
$log = { param($m) $out.AppendText("$m`r`n"); [Windows.Forms.Application]::DoEvents() }

if (Test-Path -LiteralPath $PrefFile) { $box.Text = (Get-Content -LiteralPath $PrefFile -TotalCount 1) }
else {
    $steam = 'C:\Program Files (x86)\Steam\steamapps\common\4249120_Biohazard3\japanese'
    if (Test-Path -LiteralPath $steam) { $box.Text = $steam }
}

function Show-Versions {
    $g = Resolve-GameFolder $box.Text
    $local = if ($g) { Get-LocalVersion $g } else { $null }
    try { $remote = Get-RemoteVersion } catch { $remote = $null }
    $ver.Text = "Installed: $(if ($local) { $local } else { '-' })   Latest: $(if ($remote) { $remote } else { 'offline' })"
    @{ Local = $local; Remote = $remote; Game = $g }
}

$browse.Add_Click({
    $d = New-Object Windows.Forms.FolderBrowserDialog -Property @{ Description = 'Choose your RE3 folder'; SelectedPath = $box.Text }
    if ($d.ShowDialog() -eq 'OK') { $box.Text = $d.SelectedPath; Show-Versions | Out-Null }
})
$install.Add_Click({
    $g = Resolve-GameFolder $box.Text
    if (-not $g) { & $log 'No Simplified Chinese RE3 found there. RE3 Speedrun needs the Simplified Chinese PC version of Resident Evil 3: pick the folder that contains its exe.'; return }
    try { Test-Release $Here; Install-Speedrun $Here $g $log; & $log 'Done. Launch the game with the RE3 Speedrun shortcut.' } catch { & $log "ERROR: $($_.Exception.Message)" }
    Show-Versions | Out-Null
})
$update.Add_Click({
    $v = Show-Versions
    if (-not $v.Game) { & $log 'Pick your RE3 folder first.'; return }
    if (-not $v.Remote) { & $log 'GitHub is not reachable right now.'; return }
    if ($v.Local -eq $v.Remote) { & $log "Already up to date ($($v.Local))."; return }
    try { Update-Speedrun $v.Game $log; & $log "Updated to $($v.Remote)." } catch { & $log "ERROR: $($_.Exception.Message)" }
    Show-Versions | Out-Null
})
$f.Add_Shown({ $v = Show-Versions; if ($v.Game -and $v.Remote -and $v.Local -and $v.Local -ne $v.Remote) { & $log "A new version is available ($($v.Remote)). Click 'Check for updates'." } })
[void]$f.ShowDialog()
