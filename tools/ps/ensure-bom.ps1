#requires -Version 7.0

<#

ensure-bom.ps1 - normalize src\**\*.cpp|*.h to UTF-8 BOM + LF.

Needed because gen_offsets.py writes plain UTF-8 without BOM.

Idempotent; prints only files it changed.

#>

[CmdletBinding()]

param([string]$RepoRoot = (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)))



Set-StrictMode -Version Latest

$ErrorActionPreference = 'Stop'



$root = (Resolve-Path -LiteralPath $RepoRoot).Path.TrimEnd('\')

$files = Get-ChildItem -LiteralPath (Join-Path $root 'src') -Recurse -File |

         Where-Object { $_.Extension -in '.cpp', '.h' }

$fixed = 0



foreach ($f in $files) {

    $raw = [System.IO.File]::ReadAllBytes($f.FullName)

    $body = $raw

    $hasBom = ($raw.Length -ge 3 -and $raw[0] -eq 0xEF -and $raw[1] -eq 0xBB -and $raw[2] -eq 0xBF)

    if ($hasBom) {

        $body = New-Object byte[] ($raw.Length - 3)

        [Array]::Copy($raw, 3, $body, 0, $body.Length)

    }

    $clean = New-Object System.Collections.Generic.List[byte]

    for ($i = 0; $i -lt $body.Length; $i++) {

        if ($body[$i] -eq 13) { continue }

        $clean.Add($body[$i])

    }

    $out = New-Object byte[] ($clean.Count + 3)

    $out[0] = 0xEF; $out[1] = 0xBB; $out[2] = 0xBF

    [Array]::Copy($clean.ToArray(), 0, $out, 3, $clean.Count)



    $same = ($out.Length -eq $raw.Length)

    if ($same) {

        for ($i = 0; $i -lt $out.Length; $i++) { if ($out[$i] -ne $raw[$i]) { $same = $false; break } }

    }

    if (-not $same) {

        [System.IO.File]::WriteAllBytes($f.FullName, $out)

        Write-Output ("[BOM] " + $f.FullName.Substring($root.Length + 1))

        $fixed++

    }

}

if ($fixed -eq 0) { Write-Output "[BOM] all sources already UTF-8 BOM + LF" }

exit 0

