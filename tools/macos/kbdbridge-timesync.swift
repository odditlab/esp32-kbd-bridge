// Sends this Mac's current local time to a paired "KBD Bridge" over Bluetooth LE.
//
// The bridge exposes the standard Current Time Service (0x1805). This tool looks for a
// Bluetooth LE device with the given name that is connected to this Mac right now, and
// writes the local date and time to its Current Time characteristic (0x2A2B).
//
// Usage: kbdbridge-timesync [--name "KBD Bridge"] [--quiet]
// Exit codes: 0 = time sent, 1 = no connected device found, 3 = found a device but the write
// failed, 4 = Bluetooth is off or this program is not allowed to use it, 64 = bad arguments.
//
// Build with build.sh: macOS only lets a program use Bluetooth if it comes with an Info.plist that
// says why, so the tool is wrapped in a small app bundle.

import CoreBluetooth
import Foundation

let toolVersion = "1 (2026-11-30)"
let currentTimeServiceUUID = CBUUID(string: "1805")
let currentTimeUUID = CBUUID(string: "2A2B")
let hidServiceUUID = CBUUID(string: "1812")
/// The whole run must finish within this time.
let timeoutSeconds = 15.0

var deviceName = "KBD Bridge"
var quiet = false

func info(_ message: String) {
    if !quiet {
        print(message)
    }
}

func fail(_ message: String, code: Int32) -> Never {
    FileHandle.standardError.write((message + "\n").data(using: .utf8)!)
    exit(code)
}

var arguments = Array(CommandLine.arguments.dropFirst())
while !arguments.isEmpty {
    let argument = arguments.removeFirst()
    switch argument {
    case "--quiet":
        quiet = true
    case "--name":
        if arguments.isEmpty {
            fail("--name needs a value.", code: 64)
        }
        deviceName = arguments.removeFirst()
    case "--help", "-h":
        print("Usage: kbdbridge-timesync [--name \"KBD Bridge\"] [--quiet]")
        exit(0)
    default:
        fail("Unknown argument: \(argument)", code: 64)
    }
}

/// Current Time value: year (2 bytes, little endian), month, day, hour, minute, second,
/// day of week (1 = Monday ... 7 = Sunday), fractions of a second, adjust reason.
/// The time zone is not sent: the bridge shows the local time it is given.
func currentTimeBytes(_ now: Date) -> Data {
    var calendar = Calendar(identifier: .gregorian)
    calendar.timeZone = TimeZone.current
    let parts = calendar.dateComponents([.year, .month, .day, .hour, .minute, .second, .weekday], from: now)
    let year = parts.year ?? 0
    // Calendar counts Sunday as 1. The Bluetooth value counts Monday as 1 and Sunday as 7.
    let weekday = parts.weekday ?? 1
    let dayOfWeek = weekday == 1 ? 7 : weekday - 1
    return Data([
        UInt8(year & 0xff), UInt8((year >> 8) & 0xff),
        UInt8(parts.month ?? 0), UInt8(parts.day ?? 0),
        UInt8(parts.hour ?? 0), UInt8(parts.minute ?? 0), UInt8(parts.second ?? 0),
        UInt8(dayOfWeek), 0, 0,
    ])
}

func timeText(_ now: Date) -> String {
    let formatter = DateFormatter()
    formatter.locale = Locale(identifier: "en_US_POSIX")
    formatter.dateFormat = "yyyy-MM-dd HH:mm:ss"
    return formatter.string(from: now)
}

final class TimeSync: NSObject, CBCentralManagerDelegate, CBPeripheralDelegate {
    private var central: CBCentralManager!
    /// Devices still waiting for their result. Kept here so they are not released mid-way.
    private var pending: [CBPeripheral] = []
    private var sent = 0
    private var failed = 0
    private var sentAt: [UUID: Date] = [:]

    func start() {
        central = CBCentralManager(delegate: self, queue: nil)
        DispatchQueue.main.asyncAfter(deadline: .now() + timeoutSeconds) {
            fail("Timed out after \(Int(timeoutSeconds)) seconds. Devices not finished: \(self.pending.count).", code: 3)
        }
    }

    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        switch central.state {
        case .poweredOn:
            findDevices()
        case .unauthorized:
            fail("This program is not allowed to use Bluetooth. Allow it in System Settings > Privacy & Security > Bluetooth.", code: 4)
        case .poweredOff:
            fail("Bluetooth is turned off.", code: 4)
        case .unsupported:
            fail("This Mac does not support Bluetooth LE.", code: 4)
        default:
            break // .unknown and .resetting: wait for the next update
        }
    }

    private func findDevices() {
        // macOS lists a connected device under the services it has seen on it. Ask for the time
        // service first, then for the keyboard (HID) service in case the time service is not listed.
        var found: [UUID: CBPeripheral] = [:]
        for service in [currentTimeServiceUUID, hidServiceUUID] {
            for peripheral in central.retrieveConnectedPeripherals(withServices: [service]) where peripheral.name == deviceName {
                found[peripheral.identifier] = peripheral
            }
        }
        if found.isEmpty {
            info("No connected '\(deviceName)' found.")
            exit(1)
        }
        for peripheral in found.values {
            info("Found '\(deviceName)', id \(peripheral.identifier.uuidString)")
            pending.append(peripheral)
            peripheral.delegate = self
            // The Mac already holds the connection (as a keyboard). This only gives this program access to it.
            central.connect(peripheral, options: nil)
        }
    }

    private func finish(_ peripheral: CBPeripheral, error: String?) {
        guard let index = pending.firstIndex(of: peripheral) else {
            return
        }
        pending.remove(at: index)
        if let error = error {
            failed += 1
            FileHandle.standardError.write(("'\(deviceName)' (\(peripheral.identifier.uuidString)): \(error)\n").data(using: .utf8)!)
        } else {
            sent += 1
        }
        central.cancelPeripheralConnection(peripheral) // releases this program's access only
        if pending.isEmpty {
            exit(sent > 0 ? 0 : 3)
        }
    }

    func centralManager(_ central: CBCentralManager, didConnect peripheral: CBPeripheral) {
        peripheral.discoverServices([currentTimeServiceUUID])
    }

    func centralManager(_ central: CBCentralManager, didFailToConnect peripheral: CBPeripheral, error: Error?) {
        finish(peripheral, error: "connecting failed: \(error?.localizedDescription ?? "unknown error")")
    }

    func peripheral(_ peripheral: CBPeripheral, didDiscoverServices error: Error?) {
        if let error = error {
            finish(peripheral, error: "finding the time service failed: \(error.localizedDescription)")
            return
        }
        guard let service = peripheral.services?.first(where: { $0.uuid == currentTimeServiceUUID }) else {
            finish(peripheral, error: "no Current Time Service. The firmware may be too old, or the device may need to be removed and paired again.")
            return
        }
        peripheral.discoverCharacteristics([currentTimeUUID], for: service)
    }

    func peripheral(_ peripheral: CBPeripheral, didDiscoverCharacteristicsFor service: CBService, error: Error?) {
        if let error = error {
            finish(peripheral, error: "finding the time characteristic failed: \(error.localizedDescription)")
            return
        }
        guard let characteristic = service.characteristics?.first(where: { $0.uuid == currentTimeUUID }) else {
            finish(peripheral, error: "no Current Time characteristic.")
            return
        }
        let now = Date()
        sentAt[peripheral.identifier] = now
        peripheral.writeValue(currentTimeBytes(now), for: characteristic, type: .withResponse)
    }

    func peripheral(_ peripheral: CBPeripheral, didWriteValueFor characteristic: CBCharacteristic, error: Error?) {
        if let error = error {
            finish(peripheral, error: "writing the time failed: \(error.localizedDescription)")
            return
        }
        info("Time sent to '\(deviceName)': \(timeText(sentAt[peripheral.identifier] ?? Date()))")
        finish(peripheral, error: nil)
    }
}

info("kbdbridge-timesync version \(toolVersion)")
let sync = TimeSync()
sync.start()
RunLoop.main.run()
