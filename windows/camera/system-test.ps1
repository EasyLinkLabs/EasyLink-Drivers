# On a clean GitHub-hosted Server 2025 image only. No user device is opened.
[CmdletBinding()]
param([Parameter(Mandatory)][string] $Build)

$ErrorActionPreference = 'Stop'
if (($env:GITHUB_ACTIONS -ne 'true') -or ($env:RUNNER_ENVIRONMENT -ne 'github-hosted') -or
    ($env:GITHUB_REPOSITORY -ne 'EasyLinkLabs/EasyLink-Drivers') -or
    ($env:GITHUB_REF -ne 'refs/heads/main') -or
    ($env:GITHUB_EVENT_NAME -notin @('push','workflow_dispatch')) -or
    ![Environment]::Is64BitProcess) { throw 'Hosted main-branch x64 CI only' }

function Write-Unavailable([string] $Reason) {
    Write-Host "::warning title=System camera NOT verified::$Reason"
    "**System camera NOT verified.** $Reason" >> $env:GITHUB_STEP_SUMMARY
}

$service = Get-Service -Name FrameServer -ErrorAction SilentlyContinue
if (!$service -or $service.StartType -eq 'Disabled') {
    Write-Unavailable 'Frame Server is missing or disabled. No registration attempted.'
    return
}
$programs = [Environment]::GetFolderPath([Environment+SpecialFolder]::ProgramFiles)
$app = Join-Path $programs 'EasyLink'
$dir = Join-Path $app 'Camera'
$key = 'SOFTWARE\Classes\CLSID\{EDB2BB1A-6B42-4EAB-9F85-2A89C8B2E38F}'
if ((Test-Path $app) -or (Test-Path "HKLM:\$key") -or (Test-Path "HKCU:\$key")) {
    throw 'Refusing to modify existing software or registration.'
}
$source = 'EasyLinkCameraSource.dll'
$helper = 'EasyLinkCameraControl.exe'
$register = Join-Path $PSScriptRoot 'source-registration.ps1'
$verified = $false
New-Item -ItemType Directory -Path $app | Out-Null
try {
    New-Item -ItemType Directory -Path $dir | Out-Null
    foreach ($file in $source, $helper) {
        Copy-Item -LiteralPath (Join-Path $Build $file) -Destination $dir
    }
    & $register register-source
    python (Join-Path $PSScriptRoot 'session_test.py') (Join-Path $dir $helper) (Join-Path $Build 'CameraActivationTest.exe')
    $result = $LASTEXITCODE
    if ($result -eq 77) {
        Write-Unavailable 'The runner could not start a session. See the HRESULT warning.'
    } elseif ($result -ne 0) {
        throw 'System camera or lifecycle test failed.'
    } else {
        $verified = $true
    }
} finally {
    if (Test-Path "HKLM:\$key") { & $register unregister-source }
    if (Test-Path "HKLM:\$key") { throw 'Failed to remove registration.' }
    # Frame Server may release its last module reference asynchronously.
    foreach ($file in $source, $helper) {
        $path = Join-Path $dir $file
        for ($i = 0; $i -lt 45 -and (Test-Path $path); $i++) {
            try { Remove-Item -LiteralPath $path -Force }
            catch [System.IO.IOException] { Start-Sleep -Seconds 1 }
        }
        if (Test-Path $path) { throw "Failed to release $file" }
    }
    if (Test-Path $dir) { [System.IO.Directory]::Delete($dir) }
    [System.IO.Directory]::Delete($app)
    'Removed isolated COM registration and test binaries.' >> $env:GITHUB_STEP_SUMMARY
}
if ($verified) {
    'Verified current-user session lifecycle, production PipeWriter, two distinct NV12 frames and blackout on this host.' >> $env:GITHUB_STEP_SUMMARY
}
# Keep nonzero native codes from a reported capability skip out of pwsh's exit code.
$global:LASTEXITCODE = 0
