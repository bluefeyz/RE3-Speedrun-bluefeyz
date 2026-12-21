# Signs a release: writes manifest.txt (SHA-256 of every file the installer uses) and manifest.sig (RSA signature of manifest.txt).
# The private key never goes in this repository. Usage: powershell -File tools\sign_release.ps1 <private key .xml>
param([Parameter(Mandatory)][string]$Key)
$root = Split-Path -Parent $PSScriptRoot
$files = @('Install RE3 Speedrun.bat', 'version.txt') + (Get-ChildItem -LiteralPath (Join-Path $root 'installer'), (Join-Path $root 'files') -Recurse -File | ForEach-Object { $_.FullName.Substring($root.Length + 1) })
$lines = $files | ForEach-Object { $_.Replace('\', '/') } | Sort-Object -Unique -CaseSensitive | ForEach-Object {
    $h = -join ([Security.Cryptography.SHA256]::Create().ComputeHash([IO.File]::ReadAllBytes((Join-Path $root $_))) | ForEach-Object { $_.ToString('x2') })
    "$h  $_"
}
$m = [Text.Encoding]::UTF8.GetBytes(($lines -join "`n") + "`n")
[IO.File]::WriteAllBytes((Join-Path $root 'manifest.txt'), $m)
$rsa = New-Object Security.Cryptography.RSACryptoServiceProvider
$rsa.FromXmlString([IO.File]::ReadAllText($Key))
if ($rsa.PublicOnly) { throw 'This is not the private key.' }
$sig = $rsa.SignData($m, [Security.Cryptography.CryptoConfig]::MapNameToOID('SHA256'))
[IO.File]::WriteAllText((Join-Path $root 'manifest.sig'), [Convert]::ToBase64String($sig))
"Signed $($lines.Count) files."
