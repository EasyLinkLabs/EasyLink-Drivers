# Developer staging only. This script is never run by CI or the Flutter app.
#Requires -RunAsAdministrator
[CmdletBinding(SupportsShouldProcess)]
param(
    [Parameter(Mandatory)]
    [ValidateSet('register-source','unregister-source')]
    [string] $Action
)

$ErrorActionPreference = 'Stop'
if (-not [Environment]::Is64BitProcess) { throw 'Use x64 PowerShell.' }
$clsid = '{EDB2BB1A-6B42-4EAB-9F85-2A89C8B2E38F}'
$key = "SOFTWARE\Classes\CLSID\$clsid"
$root = [Microsoft.Win32.Registry]::LocalMachine
$programs = [Environment]::GetFolderPath([Environment+SpecialFolder]::ProgramFiles)
$dll = Join-Path $programs 'EasyLink\Camera\EasyLinkCameraSource.dll'
$existing = $root.OpenSubKey($key)
if ($null -ne $existing) {
    try {
        $server = $existing.OpenSubKey('InprocServer32')
        if (-not $server -or $server.GetValue('') -ne $dll) {
            throw 'This CLSID already belongs to a different server.'
        }
    } finally {
        if ($server) { $server.Dispose() }
        $existing.Dispose()
    }
}
if ($Action -eq 'unregister-source') {
    if ($existing -and $PSCmdlet.ShouldProcess($key, 'Remove EasyLink COM registration')) {
        $root.DeleteSubKey("$key\InprocServer32")
        $root.DeleteSubKey($key)
    }
    return
}
# The administrator stages the DLL, never an arbitrary CLI-provided path.
# Refuse junctions or symbolic links to writable locations.
foreach ($path in @((Join-Path $programs 'EasyLink'), (Split-Path $dll), $dll)) {
    if ((Get-Item -LiteralPath $path -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) {
        throw 'Reparse points are not allowed in the COM server path.'
    }
}
if (-not (Test-Path -LiteralPath $dll -PathType Leaf)) { throw 'Missing EasyLinkCameraSource.dll' }
if ($PSCmdlet.ShouldProcess($dll, 'Register EasyLink x64 COM server')) {
    $server = $root.CreateSubKey("$key\InprocServer32")
    try {
        $server.SetValue('ThreadingModel', 'Both')
        $server.SetValue('', $dll)
    } finally { $server.Dispose() }
}
