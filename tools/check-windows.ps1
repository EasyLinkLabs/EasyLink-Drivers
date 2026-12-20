# Run with inbox Windows PowerShell 5.1. Enumerate WinRT capture endpoints only.
param([string]$Target = 'both')

$ErrorActionPreference = 'Stop'
if ($Target -notin 'camera','microphone','both' -or $args.Count -gt 0) {
    [Console]::Error.WriteLine('Usage: check-windows.ps1 [camera|microphone|both]')
    exit 2
}
if ($PSVersionTable.PSEdition -ne 'Desktop') {
    [Console]::Error.WriteLine('Use Windows PowerShell 5.1 (powershell.exe).')
    exit 2
}

try {
    Add-Type -AssemblyName System.Runtime.WindowsRuntime
    $deviceInfo = [Windows.Devices.Enumeration.DeviceInformation, Windows.Devices.Enumeration, ContentType=WindowsRuntime]
    $deviceClass = [Windows.Devices.Enumeration.DeviceClass, Windows.Devices.Enumeration, ContentType=WindowsRuntime]
    $collection = [Windows.Devices.Enumeration.DeviceInformationCollection, Windows.Devices.Enumeration, ContentType=WindowsRuntime]

    # Select AsTask<TResult>(IAsyncOperation<TResult>) to await WinRT in PowerShell.
    $method = [System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object {
        $_.Name -eq 'AsTask' -and $_.IsGenericMethod -and
        $_.GetParameters().Count -eq 1 -and
        $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1'
    }
    $asTask = $method.MakeGenericMethod($collection)
    $checks = [ordered]@{
        camera = $deviceClass::VideoCapture
        microphone = $deviceClass::AudioCapture
    }
    $missing = $false
    foreach ($kind in $checks.Keys) {
        if ($Target -ne 'both' -and $Target -ne $kind) { continue }
        $operation = $deviceInfo::FindAllAsync($checks[$kind])
        $task = $asTask.Invoke($null, @($operation))
        if (-not $task.Wait(15000)) { throw 'Device enumeration timed out.' }
        # Windows may add localized text to a virtual camera's name.
        $found = $task.Result | Where-Object { $_.IsEnabled -and $_.Name -like "*EasyLink $kind*" }
        if ($found) { Write-Output "$kind FOUND" }
        else { Write-Output "$kind MISSING"; $missing = $true }
    }
    if ($missing) { exit 1 }
    exit 0
}
catch {
    [Console]::Error.WriteLine("Capture device query failed: $($_.Exception.Message)")
    exit 2
}
