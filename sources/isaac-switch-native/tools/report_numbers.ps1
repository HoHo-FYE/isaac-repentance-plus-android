$ErrorActionPreference = 'Stop'
$root = 'D:\aZATI\AI\chats\project1'
$dists = @(
  "$root\dist_darkos_rg52mini",
  "$root\isaac-switch-native\dist_darkos_rg52mini"
)
$sd = "$root\isaac-build-rg52\out\sd-card"
function Get-Hash($p) { if (Test-Path $p) { (Get-FileHash $p -Algorithm SHA256).Hash.ToLower() } else { 'MISSING' } }
function Get-Len($p) { if (Test-Path $p) { (Get-Item $p).Length } else { -1 } }
function Get-Sum($p) { if (Test-Path $p) { (Get-ChildItem $p -Recurse -File | Measure-Object Length -Sum).Sum } else { -1 } }

"sd-card source:"
$b = "$sd\ports\isaac-repentance\isaac.aarch64"
$g = "$sd\ports\isaac-repentance\isaac.segs.bin"
"  bin  $((Get-Len $b)) $((Get-Hash $b))"
"  segs $((Get-Len $g)) $((Get-Hash $g))"
"  sh   $((Get-Len "$sd\ports\IsaacRepentance.sh")) $((Get-Hash "$sd\ports\IsaacRepentance.sh"))"
foreach ($d in $dists) {
  ""
  "=== $d ==="
  "  bin       $((Get-Len "$d\ports\isaac-repentance\isaac.aarch64")) $((Get-Hash "$d\ports\isaac-repentance\isaac.aarch64"))"
  "  segs      $((Get-Len "$d\ports\isaac-repentance\isaac.segs.bin")) $((Get-Hash "$d\ports\isaac-repentance\isaac.segs.bin"))"
  "  launcher  $((Get-Len "$d\ports\IsaacRepentance.sh")) $((Get-Hash "$d\ports\IsaacRepentance.sh"))"
  "  guest     $((Get-Len "$d\ports\isaac-repentance\guest")) bytes"
  "  portdir   $((Get-Sum "$d\ports\isaac-repentance")) bytes"
  "  distall   $((Get-Sum $d)) bytes"
}
""
"=== card J: ==="
"  bin  $((Get-Len 'J:\ports\isaac-repentance\isaac.aarch64')) $((Get-Hash 'J:\ports\isaac-repentance\isaac.aarch64'))"
"  segs $((Get-Len 'J:\ports\isaac-repentance\isaac.segs.bin')) $((Get-Hash 'J:\ports\isaac-repentance\isaac.segs.bin'))"
"  sh   $((Get-Len 'J:\ports\IsaacRepentance.sh')) $((Get-Hash 'J:\ports\IsaacRepentance.sh'))"
""
"=== tolerances: every size/hash token found in docs ==="
$docs = @(
  "$root\isaac-switch-native\РЈРЎРўРђРќРћР’РљРђ-NA-KARTU.md",
  "$root\dist_darkos_rg52mini\РЈРЎРўРђРќРћР’РљРђ.txt",
  "$root\isaac-switch-native\dist_darkos_rg52mini\РЈРЎРўРђРќРћР’РљРђ.txt",
  "$sd\ports\isaac-repentance\README.txt"
)
foreach ($f in $docs) {
  $t = Get-Content -Raw -LiteralPath $f
  $hits = [regex]::Matches($t, '(?i)([0-9][0-9 ,\.]{5,})|([0-9a-f]{64})') | ForEach-Object { $_.Value } | Select-Object -Unique
  "--- $(Split-Path $f -Leaf) ---"
  $hits | ForEach-Object { "  $_" }
}

