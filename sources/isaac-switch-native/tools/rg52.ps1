# Run a command on the RG52 Mini over SSH (Wi-Fi, 192.168.1.117).
#
# The console has key auth for user ark (key ~/.ssh/rg52, password ark as a
# fallback), so this is the normal way to drive it from the PC:
#
#   powershell -ExecutionPolicy Bypass -File tools\rg52.ps1 -Command "id"
#   powershell -ExecutionPolicy Bypass -File tools\rg52.ps1 -Command "ls /roms/ports"
#   powershell -ExecutionPolicy Bypass -File tools\rg52.ps1 -Sudo -Command "systemctl restart ssh"
#
# -Sudo wraps the command in `sudo -n sh -c '...'` (ark has passwordless sudo).
param(
    [Parameter(Mandatory = $true, Position = 0)][string]$Command,
    [switch]$Sudo,
    [string]$HostIp = "192.168.1.117",
    [string]$User = "ark",
    [string]$Key = "$HOME\.ssh\rg52",
    [int]$TimeoutSec = 0
)
$ErrorActionPreference = "Stop"
$ssh = "C:\Windows\System32\OpenSSH\ssh.exe"
if (-not (Test-Path $ssh)) { $ssh = (Get-Command ssh).Source }

$remote = $Command
if ($Sudo) { $remote = "sudo -n sh -c " + "'" + ($Command -replace "'", "'\''") + "'" }

$args = @("-i", $Key, "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=NUL",
          "-o", "BatchMode=yes", "-o", "LogLevel=ERROR", "-o", "ConnectTimeout=8")
# A remote command passed as one argument: OpenSSH hands the rest to the login
# shell, so quotes survive exactly as written here.
& $ssh @args "$User@$HostIp" $remote
exit $LASTEXITCODE
