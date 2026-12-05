#requires -Version 7.0

<#

pack.ps1 - build the release archive.



Layout of the zip:

  SR_DMM-vX.Y/

    SR_DMM.exe

    SR_DMM.dll

    README.md

    docs\*.md

    BUILD.txt          (version, source commit, build time)

    SHA256SUMS.txt     (hashes of exe / dll / docs)



Guards (all exit 1 unless noted):

  - artifacts missing -> exit 2 (run build.bat first)

  - version string drift between dm_build.h / exe / dll / README -> exit 1

Output is ASCII only so it stays readable in cmd.

#>

[CmdletBinding()]

param(

    [string]$RepoRoot = (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)),

    [string]$Version

)



Set-StrictMode -Version Latest

$ErrorActionPreference = 'Stop'



function Fail([string]$msg) { Write-Output ("[PACK] FAIL: " + $msg); exit 1 }



$root = (Resolve-Path -LiteralPath $RepoRoot).Path.TrimEnd('\')

$exe = Join-Path $root 'build\SR_DMM.exe'

$dll = Join-Path $root 'build\SR_DMM.dll'



if (-not (Test-Path -LiteralPath $exe) -or -not (Test-Path -LiteralPath $dll)) {

    Write-Output '[PACK] FAIL: artifacts missing, run build.bat first'

    exit 2

}



# --- version: prefer explicit arg, else dm_build.h -------------------------

if ([string]::IsNullOrWhiteSpace($Version)) {

    $hdr = Join-Path $root 'src\core\dm_build.h'

    $m = Select-String -LiteralPath $hdr -Pattern 'define\s+DMM_VERSION_STR\s+"([^"]+)"'

    if (-not $m) { Fail 'cannot read DMM_VERSION_STR from dm_build.h' }

    $Version = $m.Matches[0].Groups[1].Value

}

$ver = $Version.Trim().Trim('"').Trim()

if ($ver -notmatch '^v\d+\.\d+$') { Fail ("unexpected version string: '" + $ver + "'") }



# --- consistency: header vs exe vs dll vs README ---------------------------

function Get-BytesAsText([string]$path) {

    [System.Text.Encoding]::Latin1.GetString([System.IO.File]::ReadAllBytes($path))

}

foreach ($p in @($exe, $dll)) {

    if (-not (Get-BytesAsText $p).Contains($ver)) {

        Fail ((Split-Path -Leaf $p) + ' does not contain ' + $ver + ' (stale artifact, rebuild)')

    }

}

$readme = Join-Path $root 'README.md'

if (-not (Test-Path -LiteralPath $readme)) { Fail 'README.md missing' }

if (-not (Select-String -LiteralPath $readme -Pattern ([regex]::Escape($ver)) -Quiet)) {

    Fail ('README.md does not mention ' + $ver + ' (version drift: bump the README or dm_build.h)')

}



# --- stage ----------------------------------------------------------------

$name = 'SR_DMM-' + $ver

$stageRoot = Join-Path $root 'build\pack'

$stage = Join-Path $stageRoot $name

if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }

New-Item -ItemType Directory -Path (Join-Path $stage 'docs') -Force | Out-Null



Copy-Item -LiteralPath $exe -Destination $stage

Copy-Item -LiteralPath $dll -Destination $stage

Copy-Item -LiteralPath $readme -Destination $stage

Get-ChildItem -LiteralPath (Join-Path $root 'docs') -Filter '*.md' -File |

    ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $stage 'docs') }



$commit = ''

try { $commit = (& git -C $root rev-parse --short HEAD 2>$null | Select-Object -First 1) } catch { $commit = 'unknown' }

if ([string]::IsNullOrWhiteSpace($commit)) { $commit = 'unknown' }

$dirty = ''

try {

    $st = & git -C $root status --porcelain 2>$null

    if ($st) { $dirty = '-dirty' }

} catch { $dirty = '' }



$buildTxt = @(

    ('version : ' + $ver)

    ('commit  : ' + $commit + $dirty)

    ('built   : ' + (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'))

    ('notice  : single-player / offline use only, see README.md')

)

Set-Content -LiteralPath (Join-Path $stage 'BUILD.txt') -Value $buildTxt -Encoding utf8NoBOM



# --- hashes ---------------------------------------------------------------

$hashTargets = @('SR_DMM.exe', 'SR_DMM.dll', 'README.md', 'BUILD.txt') +

               (Get-ChildItem -LiteralPath (Join-Path $stage 'docs') -Filter '*.md' -File |

                Sort-Object Name | ForEach-Object { 'docs\' + $_.Name })

$sums = foreach ($rel in $hashTargets) {

    $h = (Get-FileHash -LiteralPath (Join-Path $stage $rel) -Algorithm SHA256).Hash.ToLowerInvariant()

    $h + '  ' + $rel

}

Set-Content -LiteralPath (Join-Path $stage 'SHA256SUMS.txt') -Value $sums -Encoding utf8NoBOM



# --- zip ------------------------------------------------------------------

$dist = Join-Path $root 'dist'

New-Item -ItemType Directory -Path $dist -Force | Out-Null

$zip = Join-Path $dist ($name + '.zip')

if (Test-Path -LiteralPath $zip) { Remove-Item -LiteralPath $zip -Force }

Compress-Archive -Path $stage -DestinationPath $zip -CompressionLevel Optimal



$zipLen = (Get-Item -LiteralPath $zip).Length

Write-Output ('[PACK] ' + $ver + '  commit ' + $commit + $dirty)

Write-Output ('[PACK] staged ' + ($hashTargets.Count) + ' files under ' + $name + '\')

foreach ($line in $sums) {

    if ($line -match '^(\S+)  (.*)$') { Write-Output ('    ' + $Matches[2].PadRight(24) + $Matches[1]) }

}

Write-Output ('[PACK] ' + $zip + '  ' + $zipLen + ' bytes')

exit 0

