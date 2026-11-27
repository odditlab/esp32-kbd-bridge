<#
.SYNOPSIS
    Sends this PC's current local time to a paired "KBD Bridge" over Bluetooth LE.

.DESCRIPTION
    The bridge exposes the standard Current Time Service (0x1805). This script finds paired
    Bluetooth LE devices with the given name, and for each one that is connected right now,
    writes the local date and time to its Current Time characteristic (0x2A2B).

    Run it with Windows PowerShell 5.1 (powershell.exe). PowerShell 7 (pwsh.exe) cannot load
    the Windows Runtime types this script uses.

    This file is ASCII only on purpose: Windows PowerShell 5.1 misreads UTF-8 scripts without a BOM.

.PARAMETER DeviceName
    Bluetooth name of the bridge. Default: "KBD Bridge".

.PARAMETER Quiet
    Print nothing unless something fails. Use this from Task Scheduler.

.EXAMPLE
    powershell.exe -NoProfile -File .\Sync-KbdBridgeTime.ps1

.NOTES
    Exit codes: 0 = time sent to at least one device, 1 = no connected device found,
    2 = wrong PowerShell edition, 3 = found a device but the write failed.
#>
[CmdletBinding()]
param(
    [string]$DeviceName = 'KBD Bridge',
    [switch]$Quiet
)

$ErrorActionPreference = 'Stop'

$CurrentTimeServiceUuid = [Guid]'00001805-0000-1000-8000-00805f9b34fb'
$CurrentTimeUuid = [Guid]'00002a2b-0000-1000-8000-00805f9b34fb'
# Shown at the start of every run, so a log tells which version of the script produced it.
$ScriptVersion = '3 (2026-11-28)'
$AsyncTimeoutMs = 15000
$MaxAttempts = 3
$RetryDelaySeconds = 2

function Write-Info([string]$Message) {
    if (-not $Quiet) {
        Write-Host $Message
    }
}

if ($PSVersionTable.PSEdition -ne 'Desktop') {
    # Not Write-Error: with ErrorActionPreference = Stop it would end the script before "exit 2".
    [Console]::Error.WriteLine('Run this script with Windows PowerShell 5.1 (powershell.exe), not PowerShell 7 (pwsh.exe).')
    exit 2
}

# Load the Windows Runtime types.
Add-Type -AssemblyName System.Runtime.WindowsRuntime
[void][Windows.Devices.Enumeration.DeviceInformation, Windows.Devices.Enumeration, ContentType = WindowsRuntime]
[void][Windows.Devices.Bluetooth.BluetoothLEDevice, Windows.Devices.Bluetooth, ContentType = WindowsRuntime]
[void][Windows.Devices.Bluetooth.BluetoothCacheMode, Windows.Devices.Bluetooth, ContentType = WindowsRuntime]
[void][Windows.Devices.Bluetooth.GenericAttributeProfile.GattCharacteristic, Windows.Devices.Bluetooth, ContentType = WindowsRuntime]

# Windows Runtime calls are asynchronous. This turns one into a blocking call.
$AsTaskMethod = [System.WindowsRuntimeSystemExtensions].GetMethods() |
    Where-Object {
        $_.Name -eq 'AsTask' -and
        $_.GetParameters().Count -eq 1 -and
        $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1'
    } |
    Select-Object -First 1

function Wait-Async($Operation, [Type]$ResultType) {
    $task = $AsTaskMethod.MakeGenericMethod($ResultType).Invoke($null, @($Operation))
    if (-not $task.Wait($AsyncTimeoutMs)) {
        throw 'Timed out waiting for a Bluetooth operation.'
    }
    return $task.Result
}

# Which Bluetooth step is running. Shown when a step fails, so the message says where.
$script:Step = 'starting'

# Describes an error by its innermost cause. A failed Bluetooth call reaches PowerShell wrapped
# twice (MethodInvocationException, then AggregateException: "One or more errors occurred"),
# which hides the real message and error code.
function Get-ErrorText($ErrorRecord) {
    $exception = $ErrorRecord.Exception
    while ($null -ne $exception.InnerException) {
        $exception = $exception.InnerException
    }
    return '{0} (0x{1:X8}, {2})' -f $exception.Message, $exception.HResult, $exception.GetType().Name
}

# Current Time value: year (2 bytes, little endian), month, day, hour, minute, second,
# day of week (1 = Monday ... 7 = Sunday), fractions of a second, adjust reason.
function Get-CurrentTimeBytes {
    $now = Get-Date
    $dayOfWeek = [int]$now.DayOfWeek
    if ($dayOfWeek -eq 0) {
        $dayOfWeek = 7
    }
    return [byte[]]@(
        ($now.Year -band 0xFF), (($now.Year -shr 8) -band 0xFF),
        $now.Month, $now.Day, $now.Hour, $now.Minute, $now.Second,
        $dayOfWeek, 0, 0
    )
}

# Releases a Bluetooth object. Failing to release must never fail the script: on some systems
# Dispose() on a Windows Runtime object throws ("must not be a Windows Runtime type"), and the
# objects are released anyway when the script ends.
function Close-Quietly($Object) {
    try {
        $Object.Dispose()
    }
    catch {
    }
}

# Finds the time service. Windows remembers a paired device's services, so ask its memory
# (Cached) first: that needs no radio traffic. Only if the service is not there, ask the device
# itself (Uncached), which is needed once after a firmware update added the service.
# Asking the device can fail with 0x80070016 even when everything is fine (issue #16).
function Find-TimeService($Device) {
    $resultType = [Windows.Devices.Bluetooth.GenericAttributeProfile.GattDeviceServicesResult]
    $script:Step = 'finding the time service (cached)'
    $result = Wait-Async ($Device.GetGattServicesForUuidAsync($CurrentTimeServiceUuid, [Windows.Devices.Bluetooth.BluetoothCacheMode]::Cached)) $resultType
    if ($result.Status -eq 'Success' -and $result.Services.Count -gt 0) {
        return $result
    }
    $script:Step = 'finding the time service (uncached)'
    return Wait-Async ($Device.GetGattServicesForUuidAsync($CurrentTimeServiceUuid, [Windows.Devices.Bluetooth.BluetoothCacheMode]::Uncached)) $resultType
}

# Returns $true if the time was written to this device.
function Send-Time($Device) {
    $cached = [Windows.Devices.Bluetooth.BluetoothCacheMode]::Cached

    $servicesResult = Find-TimeService $Device
    if ($servicesResult.Status -ne 'Success' -or $servicesResult.Services.Count -eq 0) {
        Write-Warning "No Current Time Service on '$($Device.Name)' (status: $($servicesResult.Status)). The firmware may be too old, or the device may need to be removed and paired again."
        return $false
    }
    $service = $servicesResult.Services[0]

    try {
        $script:Step = 'finding the time characteristic'
        $characteristicsResult = Wait-Async ($service.GetCharacteristicsForUuidAsync($CurrentTimeUuid, $cached)) `
            ([Windows.Devices.Bluetooth.GenericAttributeProfile.GattCharacteristicsResult])
        if ($characteristicsResult.Status -ne 'Success' -or $characteristicsResult.Characteristics.Count -eq 0) {
            Write-Warning "No Current Time characteristic on '$($Device.Name)' (status: $($characteristicsResult.Status))."
            return $false
        }

        # Build the value as late as possible so the seconds are fresh.
        # The cast is needed: PowerShell unrolls the function's array into object[].
        [byte[]]$bytes = Get-CurrentTimeBytes
        # AsBuffer gives a .NET object that PowerShell can pass as an IBuffer. The buffer that
        # DataWriter.DetachBuffer() returns is a raw COM object, and PowerShell then fails to
        # find the method ("no overload for argument count 1").
        $buffer = [System.Runtime.InteropServices.WindowsRuntime.WindowsRuntimeBufferExtensions]::AsBuffer($bytes)
        $script:Step = 'writing the time'
        $status = Wait-Async ($characteristicsResult.Characteristics[0].WriteValueAsync($buffer)) `
            ([Windows.Devices.Bluetooth.GenericAttributeProfile.GattCommunicationStatus])
        if ($status -ne 'Success') {
            Write-Warning "Writing the time to '$($Device.Name)' failed (status: $status)."
            return $false
        }
        return $true
    }
    finally {
        Close-Quietly $service
    }
}

Write-Info "Sync-KbdBridgeTime.ps1 version $ScriptVersion"

$selector = [Windows.Devices.Bluetooth.BluetoothLEDevice]::GetDeviceSelectorFromPairingState($true)
$paired = Wait-Async ([Windows.Devices.Enumeration.DeviceInformation]::FindAllAsync($selector)) `
    ([Windows.Devices.Enumeration.DeviceInformationCollection])

$found = 0
$sent = 0
foreach ($info in $paired) {
    if ($info.Name -ne $DeviceName) {
        continue
    }
    $device = Wait-Async ([Windows.Devices.Bluetooth.BluetoothLEDevice]::FromIdAsync($info.Id)) `
        ([Windows.Devices.Bluetooth.BluetoothLEDevice])
    if ($null -eq $device) {
        continue
    }
    try {
        # Only talk to a bridge that is connected now. Asking a disconnected one would make
        # Windows try to connect and wait until the timeout.
        if ($device.ConnectionStatus -ne 'Connected') {
            continue
        }
        $found++
        Write-Info ("Found '{0}', address {1:X12}, connected" -f $device.Name, $device.BluetoothAddress)
        # A Bluetooth error or timeout on one device must not stop the others, and must end in
        # exit code 3 rather than a raw PowerShell error. Bluetooth calls fail now and then right
        # after the device connects, so try a few times before giving up.
        for ($attempt = 1; $attempt -le $MaxAttempts; $attempt++) {
            try {
                if (Send-Time $device) {
                    $sent++
                    Write-Info "Time sent to '$($device.Name)': $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')"
                }
                break
            }
            catch {
                Write-Warning "Attempt $attempt of $MaxAttempts for '$($device.Name)' failed while $($script:Step): $(Get-ErrorText $_)"
                if ($attempt -lt $MaxAttempts) {
                    Start-Sleep -Seconds $RetryDelaySeconds
                }
            }
        }
    }
    finally {
        Close-Quietly $device
    }
}

if ($sent -gt 0) {
    exit 0
}
if ($found -gt 0) {
    exit 3
}
Write-Info "No connected '$DeviceName' found."
exit 1
