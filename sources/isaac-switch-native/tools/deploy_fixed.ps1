$ErrorActionPreference = 'Stop'
$src = 'D:\aZATI\AI\chats\project1\isaac-build-rg52\out\sd-card\ports'
$targets = @(
  'J:\ports',
  'D:\aZATI\AI\chats\project1\dist_darkos_rg52mini\ports',
  'D:\aZATI\AI\chats\project1\isaac-switch-native\dist_darkos_rg52mini\ports'
)
$bin = Join-Path $src 'isaac-repentance\isaac.aarch64'
$segs = Join-Path $src 'isaac-repentance\isaac.segs.bin'
"source bin : $((Get-FileHash $bin -Algorithm SHA256).Hash.ToLower())  $((Get-Item $bin).Length) B"
"source segs: $((Get-FileHash $segs -Algorithm SHA256).Hash.ToLower())  $((Get-Item $segs).Length) B"
foreach ($t in $targets) {
  if (-not (Test-Path $t)) { "MISSING TARGET: $t"; continue }
  Copy-Item -Force $bin  (Join-Path $t 'isaac-repentance\isaac.aarch64')
  Copy-Item -Force $segs (Join-Path $t 'isaac-repentance\isaac.segs.bin')
  Copy-Item -Force (Join-Path $src 'IsaacRepentance.sh') (Join-Path $t 'IsaacRepentance.sh')
  Copy-Item -Force (Join-Path $src 'isaac-repentance\README.txt') (Join-Path $t 'isaac-repentance\README.txt')
  Remove-Item -Force (Join-Path $t 'isaac-repentance\crash.txt') -ErrorAction SilentlyContinue
  $rb = (Get-FileHash (Join-Path $t 'isaac-repentance\isaac.aarch64') -Algorithm SHA256).Hash.ToLower()
  $rs = (Get-FileHash (Join-Path $t 'isaac-repentance\isaac.segs.bin') -Algorithm SHA256).Hash.ToLower()
  $rl = (Get-FileHash (Join-Path $t 'IsaacRepentance.sh') -Algorithm SHA256).Hash.ToLower()
  $sz = (Get-Item (Join-Path $t 'isaac-repentance\isaac.aarch64')).Length
  "$t : bin $rb ($sz B) $([bool]($rb -eq '56b6d994ba56c27a9927ec97557f9ddc2ccd229123b57b3834257809ed3bafbf')) ; segs $rs $([bool]($rs -eq '9856bef6f1f90f3672b5507a6992d99949c70a97df15157bb4995c39a66bc743'))"
  "    libs.aarch64 present: $(Test-Path (Join-Path $t 'isaac-repentance\libs.aarch64'))"
  # A copy that was cut short keeps the file's size, so a size check proves
  # nothing: one earlier copy landed as 2 MB of data and 51 MB of zeros at the
  # right length. Compare hashes and refuse to call it deployed.
  $want = (Get-FileHash $bin -Algorithm SHA256).Hash.ToLower()
  $wantSh = (Get-FileHash (Join-Path $src 'IsaacRepentance.sh') -Algorithm SHA256).Hash.ToLower()
  if ($rb -ne $want) { throw "$t : the binary copy does not match the source ($rb vs $want)" }
  if ($rl -ne $wantSh) { throw "$t : the launcher copy does not match the source ($rl vs $wantSh)" }
}
