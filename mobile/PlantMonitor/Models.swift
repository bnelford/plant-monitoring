import Foundation
import SwiftUI

/// A discovered/connected plant monitor.
struct PlantController: Identifiable {
    let id: String          // Bonjour service name, e.g. "eva._plantmon._tcp.local."
    let name: String        // plant name (from TXT) or hostname fallback
    let hostname: String?   // mDNS hostname (e.g. "eva.local")
    let ip: String
    let port: Int
    var status: ControllerStatus?
    var config: ControllerConfig?
}

/// Mirrors the firmware's GET /api/status JSON. Extra keys are ignored on decode.
struct ControllerStatus: Codable, Equatable {
    let plantName: String?
    let hostname: String?
    let ip: String?
    let mac: String?
    let moisture: Double?
    let raw: Int?
    let threshold: Double?
    let pumpState: Int?          // 1 = pump active, 0 = off
    let pumpEnabled: Bool?
    let pumpSafetyError: Bool?
    let ledEnabled: Bool?
    let ledState: Int?
    let sensorFault: Bool?
    let wifiConnected: Bool?
    let wifiRssi: Int?
    let dryValue: Int?
    let wetValue: Int?
    let wateringDuration: Int?
    let greenLo: Double?
    let greenHi: Double?
    let targetTolerance: Double?
    let ledBandWidth: Double?
    let lastFoodDate: Double?
    let foodInterval: Double?
    let sensorFaultReason: String?
    let rawMin: Int?
    let rawMax: Int?
    let rawSpread: Int?
}

/// Mirrors the firmware's GET/POST /api/config JSON.
struct ControllerConfig: Codable {
    var plantName: String?
    var hostname: String?
    var moistureThreshold: Double?
    var wateringDuration: Int?
    var targetTolerance: Int?
    var ledBandWidth: Int?
    var dryValue: Int?
    var wetValue: Int?
    var lastFoodDate: Double?
    var foodInterval: Int?
}

struct ActionRequest: Codable {
    let action: String
}

// MARK: - Tolerant decoding from loosely-typed firmware JSON

private func jget(_ dict: [String: Any], _ keys: [String]) -> Any? {
    for k in keys where dict[k] != nil { return dict[k] }
    return nil
}

extension Dictionary where Key == String {
    func double(_ keys: [String]) -> Double? {
        guard let v = jget(self, keys) else { return nil }
        if let n = v as? NSNumber { return n.doubleValue }
        if let s = v as? String, let d = Double(s) { return d }
        return nil
    }
    func int(_ keys: [String]) -> Int? {
        guard let v = jget(self, keys) else { return nil }
        if let n = v as? NSNumber { return n.intValue }
        if let s = v as? String, let i = Int(s) { return i }
        return nil
    }
    func bool(_ keys: [String]) -> Bool? {
        guard let v = jget(self, keys) else { return nil }
        if let n = v as? NSNumber { return n.boolValue }
        if let s = v as? String { return ["1", "true", "on", "yes"].contains(s.lowercased()) }
        return nil
    }
    func string(_ keys: [String]) -> String? {
        guard let v = jget(self, keys) else { return nil }
        if let s = v as? String { return s.isEmpty ? nil : s }
        if let n = v as? NSNumber { return n.stringValue }
        return nil
    }
}

extension ControllerStatus {
    init(json: [String: Any]) {
        self.plantName = json.string(["plantName", "plant_name", "name"])
        self.hostname = json.string(["hostname"])
        self.ip = json.string(["ip"])
        self.mac = json.string(["mac", "macAddress", "mac_address", "ethaddr", "macAddr"])
        self.moisture = json.double(["moisture", "moisture_pct", "soil_moisture", "moisture_percent"])
        self.raw = json.int(["raw", "raw_value", "adc"])
        self.threshold = json.double(["threshold", "moisture_threshold", "moistureTrigger"])
        self.pumpState = json.int(["pumpState", "pump_state", "pump"])
        self.pumpEnabled = json.bool(["pumpEnabled", "pump_enabled", "pump_enable"])
        self.pumpSafetyError = json.bool(["pumpSafetyError", "pump_safety_error"])
        self.ledEnabled = json.bool(["ledEnabled", "led_enabled"])
        self.ledState = json.int(["ledState", "led_state"])
        self.sensorFault = json.bool(["sensorFault", "sensor_fault"])
        self.wifiConnected = json.bool(["wifiConnected", "wifi_connected", "wifi"])
        self.wifiRssi = json.int(["wifiRssi", "wifi_rssi", "rssi"])
        self.dryValue = json.int(["dryValue", "dry_value", "dry"])
        self.wetValue = json.int(["wetValue", "wet_value", "wet"])
        self.wateringDuration = json.int(["wateringDuration", "watering_duration"])
        self.greenLo = json.double(["greenLo", "green_lo"])
        self.greenHi = json.double(["greenHi", "green_hi"])
        self.targetTolerance = json.double(["targetTolerance", "target_tolerance", "tolerance"])
        self.ledBandWidth = json.double(["ledBandWidth", "led_band_width", "bandwidth"])
        self.lastFoodDate = json.double(["lastFoodDate", "last_food_date"])
        self.foodInterval = json.double(["foodInterval", "food_interval"])
        self.sensorFaultReason = json.string(["sensorFaultReason", "sensor_fault_reason"])
        self.rawMin = json.int(["rawMin", "raw_min"])
        self.rawMax = json.int(["rawMax", "raw_max"])
        self.rawSpread = json.int(["rawSpread", "raw_spread"])
    }
}

extension ControllerConfig {
    init(json: [String: Any]) {
        self.plantName = json.string(["plantName", "plant_name", "name"])
        self.hostname = json.string(["hostname"])
        self.moistureThreshold = json.double(["moistureThreshold", "moisture_threshold", "threshold"])
        self.wateringDuration = json.int(["wateringDuration", "watering_duration"])
        self.targetTolerance = json.int(["targetTolerance", "target_tolerance", "tolerance"])
        self.ledBandWidth = json.int(["ledBandWidth", "led_band_width", "bandwidth"])
        self.dryValue = json.int(["dryValue", "dry_value", "dry"])
        self.wetValue = json.int(["wetValue", "wet_value", "wet"])
        self.lastFoodDate = json.double(["lastFoodDate", "last_food_date"])
        self.foodInterval = json.int(["foodInterval", "food_interval"])
    }
}

// MARK: - LED status indicator

/// Mirrors the firmware's LED state encoding:
/// 0 off · 1 green (OK) · 2 solid yellow (mild over) · 3 solid red (severe over)
/// 4 blinking yellow (mild under) · 5 blinking red (severe under) · 6 blinking yellow+red (fault)
enum LEDIndicator {
    case off, ok, mildOver, severeOver, mildUnder, severeUnder, fault

    var colors: [Color] {
        switch self {
        case .off:         return [.gray]
        case .ok:          return [.green]
        case .mildOver:    return [.yellow]
        case .severeOver:  return [.red]
        case .mildUnder:   return [.yellow]
        case .severeUnder: return [.red]
        case .fault:       return [.yellow, .red]
        }
    }

    var blinking: Bool {
        switch self {
        case .mildUnder, .severeUnder, .fault: return true
        default: return false
        }
    }

    /// Color used for the moisture gauge ring, matching the LED health state.
    var gaugeColor: Color {
        switch self {
        case .off:         return .gray
        case .ok:          return .green
        case .mildOver:    return .yellow
        case .severeOver:  return .red
        case .mildUnder:   return .yellow
        case .severeUnder: return .red
        case .fault:       return .red
        }
    }

    var label: String {
        switch self {
        case .off:         return "Off"
        case .ok:          return "OK"
        case .mildOver:    return "Mild over"
        case .severeOver:  return "Severe over"
        case .mildUnder:   return "Mild under"
        case .severeUnder: return "Severe under"
        case .fault:       return "Fault"
        }
    }
}

extension ControllerStatus {
    var led: LEDIndicator {
        guard ledEnabled != false else { return .off }
        switch ledState {
        case 1: return .ok
        case 2: return .mildOver
        case 3: return .severeOver
        case 4: return .mildUnder
        case 5: return .severeUnder
        case 6: return .fault
        default: return .off
        }
    }
}
