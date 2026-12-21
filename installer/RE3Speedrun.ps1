# RE3 Speedrun - installer and updater (Windows PowerShell 5.1, no extra software needed)
# Installs the mod into an existing RE3 folder (Japanese SourceNext exe + Classic REbirth 1.0.3.0) and updates it from GitHub.
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$Repo      = 'bluefeyz/RE3-Speedrun-bluefeyz'
$Here      = Split-Path -Parent $PSScriptRoot          # repository / download root
$ExeOrig   = 'BIOHAZARD(R) 3 PC.exe'
$ExeSpeed  = 'BIOHAZARD (R) 3 Speedrun.exe'
$PrefDir   = Join-Path $env:APPDATA 'RE3Speedrun'
$PrefFile  = Join-Path $PrefDir 'game_folder.txt'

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

function Resolve-GameFolder([string]$dir) {   # accept the Steam root too: use its japanese subfolder
    foreach ($d in @($dir, (Join-Path $dir 'japanese'))) {
        if ((Test-Path -LiteralPath (Join-Path $d 'ddraw.dll')) -and
            ((Test-Path -LiteralPath (Join-Path $d $ExeOrig)) -or (Test-Path -LiteralPath (Join-Path $d $ExeSpeed)))) { return $d }
    }
    $null
}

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
    $cur = [IO.File]::ReadAllBytes($dd); $curSha = Get-Sha $cur
    if ($curSha -eq $patch.NewSha) { & $log 'ddraw.dll: already up to date.' }
    else {
        if ($curSha -eq $patch.OrigSha) { [IO.File]::WriteAllBytes($ddOrig, $cur); $base = $cur }
        elseif ((Test-Path -LiteralPath $ddOrig) -and ((Get-Sha ([IO.File]::ReadAllBytes($ddOrig))) -eq $patch.OrigSha)) { $base = [IO.File]::ReadAllBytes($ddOrig) }
        else { throw 'This ddraw.dll is not Classic REbirth for RE3 version 1.0.3.0. Install that version first (in the folder with the Japanese exe).' }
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
    if (Test-Path -LiteralPath $ini) {
        if (-not (Test-Path -LiteralPath (Join-Path $bak 'config.ini'))) { Copy-Item -LiteralPath $ini (Join-Path $bak 'config.ini') }
        Set-IniValue $ini 'BootConfig' '0'
        if (Test-Path -LiteralPath (Join-Path $game 'hires')) { Set-IniValue $ini 'HDTextures' '1' }
        & $log 'config.ini: game starts directly.'
    }

    # 4) game exe under the speedrun name (the original stays) + desktop shortcut
    $exe = Join-Path $game $ExeSpeed
    if (-not (Test-Path -LiteralPath $exe)) { Copy-Item -LiteralPath (Join-Path $game $ExeOrig) $exe; & $log "Created $ExeSpeed." }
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
        Expand-Archive -LiteralPath (Join-Path $tmp 'main.zip') -DestinationPath $tmp
        $src = Get-ChildItem -LiteralPath $tmp -Directory | Select-Object -First 1
        Install-Speedrun $src.FullName $game $log
    } finally { Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue }
}

if ($env:RE3SPEEDRUN_NOUI) { return }   # tests: load the functions only

# ---------- window ----------
$f = New-Object Windows.Forms.Form -Property @{ Text = 'RE3 Speedrun - Installer'; Size = '560,380'; StartPosition = 'CenterScreen'; FormBorderStyle = 'FixedDialog'; MaximizeBox = $false }
$lbl = New-Object Windows.Forms.Label -Property @{ Text = 'RE3 folder (the one with BIOHAZARD(R) 3 PC.exe and Classic REbirth):'; Location = '12,12'; AutoSize = $true }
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
    if (-not $g) { & $log "No RE3 found there. Pick the folder that contains $ExeOrig and ddraw.dll."; return }
    try { Install-Speedrun $Here $g $log; & $log 'Done. Launch the game with the RE3 Speedrun shortcut.' } catch { & $log "ERROR: $($_.Exception.Message)" }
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
