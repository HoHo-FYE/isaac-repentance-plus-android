$ErrorActionPreference = 'Stop'
$locs = @(
  'D:\aZATI\AI\chats\project1\isaac-build-rg52\out\sd-card\ports',
  'D:\aZATI\AI\chats\project1\dist_darkos_rg52mini\ports',
  'D:\aZATI\AI\chats\project1\isaac-switch-native\dist_darkos_rg52mini\ports',
  'J:\ports'
)
foreach ($l in $locs) {
  $b = Join-Path $l 'isaac-repentance\isaac.aarch64'
  $s = Join-Path $l 'isaac-repentance\isaac.segs.bin'
  $h = Join-Path $l 'IsaacRepentance.sh'
  if (-not ((Test-Path $b) -and (Test-Path $s) -and (Test-Path $h))) { "MISSING FILES in $l"; continue }
  $hb = (Get-FileHash $b -Algorithm SHA256).Hash.ToLower()
  $hs = (Get-FileHash $s -Algorithm SHA256).Hash.ToLower()
  $hh = (Get-FileHash $h -Algorithm SHA256).Hash.ToLower()
  $gb = (Get-ChildItem (Join-Path $l 'isaac-repentance\guest') -Recurse -File | Measure-Object Length -Sum).Sum
  $gn = (Get-ChildItem (Join-Path $l 'isaac-repentance\guest') -Recurse -File | Measure-Object).Count
  $ln = (Get-ChildItem (Join-Path $l 'isaac-repentance\libs.aarch64') -File -ErrorAction SilentlyContinue | Measure-Object).Count
  "$l"
  "  bin  $hb $((Get-Item $b).Length)"
  "  segs $hs $((Get-Item $s).Length)"
  "  sh   $hh $((Get-Item $h).Length)"
  "  guest $gn files $gb B"
  "  libs $ln files"
  "  crash.txt $(Test-Path (Join-Path $l 'isaac-repentance\crash.txt'))"
}
""
"=== dist root txt drift ==="
$da = Get-ChildItem 'D:\aZATI\AI\chats\project1\dist_darkos_rg52mini' -File -Filter '*.txt'
$db = Get-ChildItem 'D:\aZATI\AI\chats\project1\isaac-switch-native\dist_darkos_rg52mini' -File -Filter '*.txt'
"$($da.Name): $((Get-FileHash $da.FullName -Algorithm SHA256).Hash.ToLower())"
"$($db.Name): $((Get-FileHash $db.FullName -Algorithm SHA256).Hash.ToLower())"
"same: $((Get-FileHash $da.FullName -Algorithm SHA256).Hash -eq (Get-FileHash $db.FullName -Algorithm SHA256).Hash)"
