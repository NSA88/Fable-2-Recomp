# Windows PowerShell 5.1 and PowerShell 7. Changes only the new game's environment.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Bin,
    [Parameter(Mandatory)][string]$Content,
    [Parameter(Mandatory)][Alias('Profile')][string]$ProfilePath,
    [switch]$Coop,
    [switch]$Villagers,
    [switch]$SynchronizedGpu,
    [switch]$UseProfileGraphics,
    [switch]$CheckOnly
)
$ErrorActionPreference = 'Stop'
$utf8 = New-Object System.Text.UTF8Encoding($false)
function Resolve-N7Path([string]$path) {
    $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($path)
}
function Confirm-N7File([string]$path) {
    if (![IO.File]::Exists($path)) { throw "Required file missing: $path" }
}
function Set-N7Text([string]$path, [string]$text) {
    if ([IO.File]::Exists($path) -and [IO.File]::ReadAllText($path) -ceq $text) { return }
    $stage = $path + '.' + [Guid]::NewGuid().ToString('N') + '.tmp'
    [IO.File]::WriteAllText($stage, $text, $utf8)
    if ([IO.File]::Exists($path)) { [IO.File]::Replace($stage, $path, [NullString]::Value) }
    else { [IO.File]::Move($stage, $path) }
}
function Get-N7Mirror {
    if (!(Get-Process -Name DS4Windows -ErrorAction SilentlyContinue)) { return }
    # Ignore a duplicate only if one matching physical pad and a virtual Xbox
    # output are both present. Never change OS devices or store hardware IDs.
    try {
        $devices = @(Get-CimInstance Win32_PnPEntity -Filter 'Present=True')
        $pads = @($devices | Where-Object { $_.DeviceID -match '^HID\\VID_054C&PID_05C4\\' })
        if ($pads.Count -ne 1) { return }
        foreach ($device in $devices) {
            if ($device.DeviceID -notmatch '^USB\\VID_045E&PID_028E\\') { continue }
            $parent = (Get-PnpDeviceProperty -InstanceId $device.DeviceID -KeyName 'DEVPKEY_Device_Parent').Data
            if ($devices | Where-Object { $_.DeviceID -eq $parent -and $_.Service -eq 'ViGEmBus' }) {
                return $pads[0].DeviceID.Replace('\', '#')
            }
        }
    } catch { Write-Warning 'Controller detection unavailable. Keeping all input devices.' }
}

$Bin = Resolve-N7Path $Bin
$Content = Resolve-N7Path $Content
$ProfilePath = Resolve-N7Path $ProfilePath
$game = Join-Path $Bin 'fable_2.exe'
$warm = Join-Path $Bin 'Vorladen.exe'
$settings = Join-Path $ProfilePath 'fable2_config.toml'
$graphics = Join-Path $ProfilePath 'fable_2.toml'
$marker = Join-Path $ProfilePath '.n7-profile'
$kind = if ($Villagers) { 'modified' } else { 'standard' }
Confirm-N7File $game
Confirm-N7File (Join-Path $Bin 'rexruntime.dll')
Confirm-N7File (Join-Path $Bin 'rexgpu-xenos-vulkan.dll')
Confirm-N7File (Join-Path $Content 'default.xex')
Confirm-N7File (Join-Path $Content 'data\dir.manifest')
if ($Villagers) { Confirm-N7File (Join-Path $Content 'data\scripts\recomp\n7_villagers.lua') }
if (Test-Path -LiteralPath $ProfilePath) {
    $folder = Get-Item -LiteralPath $ProfilePath -Force
    if (!$folder.PSIsContainer -or ($folder.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw 'Choose a regular local N7 profile folder.'
    }
    $entries = @(Get-ChildItem -LiteralPath $ProfilePath -Force)
    if ($entries | Where-Object { $_.Attributes -band [IO.FileAttributes]::ReparsePoint }) {
        throw 'The N7 profile contains a link. Choose a separate folder.'
    }
    if ([IO.File]::Exists($marker)) {
        if ([IO.File]::ReadAllText($marker).Trim() -cne $kind) {
            throw 'Use a separate profile for the selected villager rules.'
        }
    } else {
        $other = @($entries | Where-Object {
            !$UseProfileGraphics -or $_.PSIsContainer -or
                $_.Name -notmatch '^(fable2_config|fable_2|launcher-settings)\.toml(\.launcher-backup)?$'
        })
        if ($other.Count) { throw 'Choose an empty directory for a new N7 profile.' }
    }
}

$template = $settings
if (![IO.File]::Exists($template)) { $template = Join-Path $PSScriptRoot '..\..\config\fable2_config.toml' }
if (![IO.File]::Exists($template)) { $template = Join-Path $Bin 'fable2_config.toml' }
Confirm-N7File $template
$cfg = [IO.File]::ReadAllText($template)
$inputValues = [ordered]@{
    enable_coop = 'false'
    coop_join_in_game_only = 'true'
    coop_player2_profile = 'true'
    device_assignment = '"P1:keyboard,P2:gamepad1"'
    player1_device = '"keyboard"'
    player2_device = '"gamepad1"'
    toggle_key = '"F6"'
}
if ($Coop) {
    $inputValues.enable_coop = 'true'
    $inputValues.device_assignment = '"P1:gamepad1,P2:gamepad2"'
    $inputValues.player1_device = '"gamepad1"'
    $inputValues.player2_device = '"gamepad2"'
    $inputValues.toggle_key = '"P"'
}
foreach ($key in $inputValues.Keys) {
    $pattern = [regex]("(?m)^" + $key + '[ \t]*=[^\r\n]*')
    if ($pattern.Matches($cfg).Count -ne 1) { throw "Check the configuration entry for $key." }
    $cfg = $pattern.Replace($cfg, $key + ' = ' + $inputValues[$key])
}

$info = New-Object System.Diagnostics.ProcessStartInfo
$info.FileName = $game
$info.WorkingDirectory = $ProfilePath
$info.UseShellExecute = $false
$arguments = @('--game_data_root="' + $Content.TrimEnd('\') + '"')
if ($UseProfileGraphics) {
    Confirm-N7File $graphics
    $video = [IO.File]::ReadAllText($graphics)
    if ($video -notmatch '(?m)^gpu_plugin\s*=\s*"xenos-vulkan"') { throw 'N7 requires the Vulkan renderer.' }
} else {
    $arguments += '--gpu_plugin=xenos-vulkan','--resolution_scale=1','--frame_limit=60','--host_frame_limit=60','--guest_vblank_pacing=false'
}
$arguments += '--gpu_sync_at_frame_start=' + $SynchronizedGpu.IsPresent.ToString().ToLowerInvariant()
$arguments += '--fable_ring_progress=true'
$info.Arguments = $arguments -join ' '
$vars = $info.EnvironmentVariables
foreach ($key in @($vars.Keys)) {
    if ($key -match '^FABLE2?_') { $vars.Remove($key) }
}
$vars['RECOMPLAUNCHER_DATA'] = $ProfilePath
foreach ($feature in 'N7_MENU','N7_GC','N7_WORLD_GC','N7_LOOKUP','N6_DRAW','N6_COPY','N6_MENU','N6_CACHE',
                        'N5_STREAM','N5_PARTICLES','N5_FX','N4_CURVES','N1_NO_PACING') {
    $vars['FABLE_' + $feature] = '1'
}
$vars['FABLE2_STREAM_CACHE'] = '1'
$vars['FABLE2_CONSOLE'] = '0'
if ($Coop) {
    $vars['FABLE_N7_PADS'] = '1'
    $vars['FABLE_N6_F6'] = '1'
    $vars['FABLE2_PRIMARY_SLOT_REMAP'] = '0'
    $vars['FABLE_N7_PAD_FILE'] = Join-Path $ProfilePath 'controls.txt'
}
if ($Villagers) { $vars['FABLE_N7_NPC'] = '1' }
if ($CheckOnly) {
    [PSCustomObject]@{ Game = $game; Profile = $ProfilePath; Rules = $kind; Coop = $Coop.IsPresent
        Arguments = $info.Arguments; Preloader = [IO.File]::Exists($warm) }
    return
}
if (Get-Process -Name fable_2 -ErrorAction SilentlyContinue) { throw 'Close Fable II before starting another copy.' }
[void][IO.Directory]::CreateDirectory($ProfilePath)
if (![IO.File]::Exists($marker)) { Set-N7Text $marker $kind }
Set-N7Text $settings $cfg
$mirror = Get-N7Mirror
if ($mirror) { $vars['FABLE_N6_MIRROR'] = $mirror }
if ([IO.File]::Exists($warm)) {
    Start-Process -FilePath $warm -WorkingDirectory $Content -ArgumentList '--preload' -WindowStyle Hidden
}
$process = [Diagnostics.Process]::Start($info)
try {
    if ($process.WaitForExit(1500)) { throw "N7 exited during startup. Check the logs under $ProfilePath." }
} finally { $process.Dispose() }
