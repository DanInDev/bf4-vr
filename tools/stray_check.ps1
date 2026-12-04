param([string]$OutDir, [string]$Give = 'givegun U_Type88 0 U_Type88_PKA', [int]$Shots = 8, [string]$Modes = '1 0',
	[string]$Configs = '', [switch]$NoHold)
# #162: the second-eye stray (gun pieces drawn with the first eye's camera). Holds an optic at the right eye (fake head
# and hands, as optic_shots.ps1), then per configuration takes $Shots second-eye shots of the same pose and scores each
# shot's lower half against the median shot (mean absolute difference, 0-255): a steady eye stays below ~0.5.
# -Modes '1 0': eyefix values (the short form). -Configs 'eyearenas 8,eyefix 1;eyearenas 32,eyefix 1': pipe commands
# per configuration (comma-separated), configurations separated by ';'. Each configuration also reports fps and the
# eye pass's arena evictions. -NoHold keeps the current hold (a second run on the same pose).
$ErrorActionPreference = 'Continue'
Set-Location (Split-Path -Parent $PSScriptRoot)
function Pipe([string]$c) { (tools\pipe.ps1 $c) -join "`n" }
if (-not $NoHold) { $null = tools\optic_shots.ps1 -OutDir $OutDir -Give $Give -Name stray_hold }
$list = if ($Configs) { $Configs -split ';' } else { $Modes -split ' ' | ForEach-Object { "eyefix $_" } }
$tags = @()
$index = 0
foreach ($config in $list) {
	$tag = 'c{0}' -f $index; $index++; $tags += $tag
	foreach ($command in $config -split ',') { Pipe $command.Trim() | Out-Null }
	Pipe 'pad 0 0 0 0 9000 0300' | Out-Null
	Start-Sleep -Milliseconds 800
	$before = Pipe 'status'
	for ($i = 0; $i -lt $Shots; $i++) {
		Pipe ("eyeshot2 " + (Join-Path $OutDir ("stray_{0}_{1}.png" -f $tag, $i))) | Out-Null
		Start-Sleep -Milliseconds 450
	}
	$after = Pipe 'status'
	$fps = if ($after -match 'fps=([\d.]+)') { $Matches[1] } else { '-' }
	$e0 = if ($before -match 'arena_evictions=(\d+)') { [uint64]$Matches[1] } else { 0 }
	$e1 = if ($after -match 'arena_evictions=(\d+)') { [uint64]$Matches[1] } else { 0 }
	"{0} [{1}]: fps {2}, arena evictions during the shots {3}" -f $tag, $config, $fps, ($e1 - $e0)
	Pipe 'pad 0 0 0 0 9000 0300' | Out-Null
}
if (-not $Configs) { Pipe 'eyefix 1' | Out-Null }
python -E -c @"
import sys, glob, os
from PIL import Image, ImageChops, ImageStat
d = sys.argv[1]
for tag in sys.argv[2].split():
    files = sorted(glob.glob(os.path.join(d, 'stray_%s_*.png' % tag)))
    imgs = []
    for f in files:
        im = Image.open(f).convert('L'); w, h = im.size
        imgs.append(im.crop((0, h // 2, w, h)).resize((240, 120)))
    scores = []
    for a in imgs:
        scores.append(sorted(ImageStat.Stat(ImageChops.difference(a, b)).mean[0] for b in imgs)[len(imgs) // 2])
    print('%s: ' % tag + ' '.join('%.1f' % s for s in scores) + '  (shots over 1.0: %d of %d)' % (sum(s > 1.0 for s in scores), len(scores)))
"@ $OutDir ($tags -join ' ')
