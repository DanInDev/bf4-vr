# Starts a Warsaw Revamped dedicated server natively on Windows.
# Mirrors the startup command of WR's Pelican egg
# (gitlab.com/warsaw-revamped-oss/dedicated-server-hosting/pelican-egg), minus Wine.
#
# Layout of -Root (docs/warsaw-revamped.md): bf4\ a copy of the game WITHOUT the VR mod's dinput8.dll
# (docs/SAFETY.md rule 1), wr\ the three WR binaries, instance\Admin the server settings, and
# auth-code.txt holding only the server's auth code from Warsaw Revamped.
param(
	[string]$Root = 'E:\WR-Server',
	[string]$LogLevel = 'debug',
	[string]$Scripts = '[]',  # resolved mods as JSON, e.g. [{"name":"wr_official","version":"1.0.0"}]
	[string[]]$ExtraArgs = @()
)
$ErrorActionPreference = 'Stop'
$root = $Root
$wr = Join-Path $root 'wr'
$game = Join-Path $root 'bf4'

if (Test-Path (Join-Path $game 'dinput8.dll')) { throw "bf4\dinput8.dll exists: the VR mod must not load into a server" }
foreach ($f in 'wr_launcher.exe', 'wr_game.dll', 'wr_crash_handler.exe') {
	if (-not (Test-Path (Join-Path $wr $f))) { throw "missing wr\$f" }
}
$authFile = Join-Path $root 'auth-code.txt'
if (-not (Test-Path $authFile)) { throw "put the server auth code in $authFile" }
$auth = "$(Get-Content $authFile -Raw)".Trim()
if (-not $auth) { throw "$authFile is empty" }

New-Item -ItemType Directory -Force (Join-Path $wr 'packages'), (Join-Path $root 'instance\Logs') | Out-Null
$env:RUST_LOG = $LogLevel
$env:WR_NO_UPDATE_CHECK = '1'

Push-Location $game
try {
	& (Join-Path $wr 'wr_launcher.exe') --game-path bf4.exe `
		--wr-path (Join-Path $wr 'wr_game.dll') `
		--crash-handler-path (Join-Path $wr 'wr_crash_handler.exe') `
		--wait --realm server `
		--package-cache (Join-Path $wr 'packages') `
		--scripts $Scripts `
		--auth-code $auth `
		--headless @ExtraArgs `
		-- -serverInstancePath (Join-Path $root 'instance')
} finally {
	Pop-Location
}
