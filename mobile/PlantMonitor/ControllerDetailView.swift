import SwiftUI

struct ControllerDetailView: View {
    let controller: PlantController

    @State private var status: ControllerStatus?
    @State private var config: ControllerConfig?
    @State private var message: String?
    @State private var lastUpdated: Date?
    @State private var busy = false

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 12) {
                Text("Connection").font(.headline)
                Label("IP: \(controller.ip)", systemImage: "network")
                if let mac = status?.mac, !mac.isEmpty {
                    Label("MAC: \(mac)", systemImage: "laptopcomputer")
                }
                if let lastUpdated {
                    Label("Updated \(lastUpdated, style: .relative) ago", systemImage: "clock")
                }

                Divider()
                if let s = status {
                    Text("Status").font(.headline)
                    Label("Moisture: \(s.moisture.map { String(format: "%.0f%%", $0) } ?? "—")", systemImage: "drop.fill")
                    Label("Raw ADC: \(s.raw.map { String($0) } ?? "—")", systemImage: "gauge")
                    Label("Threshold: \(s.threshold.map { String(format: "%.0f%%", $0) } ?? "—")", systemImage: "target")
                    Label("Pump: \(s.pumpState == 1 ? "ON" : "off")\(s.pumpEnabled == false ? " (disabled)" : "")",
                          systemImage: "waveform")
                    Label("Wi-Fi: \(s.wifiConnected == true ? "\(s.wifiRssi ?? 0) dBm" : "down")", systemImage: "wifi")
                    Label("LED: \(s.led.label)", systemImage: "lightbulb.fill")
                        .foregroundStyle(s.led.colors.first ?? .gray)
                    let foodIntervalVal = Double(status?.foodInterval ?? 0) > 0 ? Double(status?.foodInterval ?? 0) : Double(config?.foodInterval ?? 0)
                    Label("Last Fed: \(foodAgo(s.lastFoodDate, interval: foodIntervalVal))", systemImage: "leaf.fill")
                        .foregroundStyle(foodColor(s.lastFoodDate, interval: foodIntervalVal))
                    if s.sensorFault == true {
                        Label("SENSOR FAULT", systemImage: "exclamationmark.triangle").foregroundStyle(.red)
                        if let reason = s.sensorFaultReason, !reason.isEmpty {
                            Text(reason).font(.caption).foregroundStyle(.red)
                        }
                        HStack(spacing: 12) {
                            if let rawMin = s.rawMin, let rawMax = s.rawMax {
                                Label("Raw range: \(rawMin)–\(rawMax)", systemImage: "waveform.path")
                            }
                            if let spread = s.rawSpread {
                                Label("Spread: \(spread)", systemImage: "arrow.left.arrow.right")
                            }
                        }.font(.caption).foregroundStyle(.secondary)
                    }
                    if let spread = s.rawSpread, spread > 50, s.sensorFault != true {
                        Label("Raw ADC unstable (spread \(spread))", systemImage: "exclamationmark.triangle")
                            .font(.caption).foregroundStyle(.yellow)
                    }
                } else {
                    ProgressView("Loading…")
                }

                Divider()
                Text("Actions").font(.headline)
                actionRow([
                    ("Trigger Pump", "triggerPump"),
                    ("Toggle Pump", "togglePumpEnable"),
                    ("Toggle LED", "toggleLedEnable"),
                ])
                actionRow([
                    ("Test LEDs", "testLeds"),
                    ("Mark Fed", "markFood"),
                ])

                if let config {
                    Divider()
                    Text("Settings").font(.headline)
                    SettingsForm(config: Binding($config)!) { Task { await save() } }
                }

                if let message {
                    Text(message).font(.caption).foregroundStyle(.secondary)
                }
            }
            .padding()
        }
        .navigationTitle(controller.name)
        .task { await refresh() }
        .refreshable { await refresh() }
    }

    private func actionRow(_ items: [(String, String)]) -> some View {
        HStack {
            ForEach(items, id: \.1) { title, action in
                Button(title) { Task { await act(action) } }
                    .buttonStyle(.bordered)
                    .buttonBorderShape(.roundedRectangle)
                    .controlSize(.small)
            }
        }
    }

    private func refresh() async {
        do {
            status = try await APIClient.status(of: controller)
            config = try? await APIClient.config(of: controller)
            lastUpdated = Date()
        } catch {
            message = "Status error: \(error.localizedDescription)"
        }
    }

    private func act(_ a: String) async {
        busy = true; defer { busy = false }
        let ok = (try? await APIClient.sendAction(a, to: controller)) != nil
        message = ok ? "\(a): ok" : "\(a): failed"
        try? await Task.sleep(nanoseconds: 400_000_000)
        await refresh()
    }

    private func save() async {
        guard let config else {
            message = "Cannot save: config not loaded. Pull to refresh."
            return
        }
        do {
            let ok = try await APIClient.saveConfig(config, to: controller)
            message = ok ? "Saved" : "Save rejected"
            await refresh()
        } catch {
            message = "Save error: \(error.localizedDescription)"
        }
    }
}

private struct SettingsForm: View {
    @Binding var config: ControllerConfig
    var onSave: () -> Void

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            settingField("Plant name",
                         "Name shown for this controller in the app list and title.") {
                TextField("", text: Binding(get: { config.plantName ?? "" },
                                            set: { config.plantName = $0.isEmpty ? nil : $0 }))
            }
            settingField("Moisture threshold (%)",
                         "Soil moisture at which the plant is considered dry. Below this the pump is allowed to water.") {
                TextField("", value: $config.moistureThreshold, format: .number)
            }
            settingField("Watering duration (ms)",
                         "How long the pump runs during a single watering cycle, in milliseconds.") {
                TextField("", value: $config.wateringDuration, format: .number)
            }
            settingField("Tolerance (%)",
                         "Band around the green zone that stays green. Default: 10.") {
                TextField("", value: $config.targetTolerance, format: .number)
            }
            settingField("Bandwidth (%)",
                         "Width of the green 'good' moisture band. Default: 20.") {
                TextField("", value: $config.ledBandWidth, format: .number)
            }
            settingField("Dry value (ADC)",
                         "Raw sensor reading in completely dry soil. Used to calibrate the moisture percentage.") {
                TextField("", value: $config.dryValue, format: .number)
            }
            settingField("Wet value (ADC)",
                         "Raw sensor reading in fully wet soil. Used to calibrate the moisture percentage.") {
                TextField("", value: $config.wetValue, format: .number)
            }
            settingField("Feed every (days)",
                         "Remind to feed the plant on this interval. Set to 0 to disable.") {
                TextField("", value: $config.foodInterval, format: .number)
            }
            Button("Save Settings", action: onSave).buttonStyle(.borderedProminent)
        }
    }

    private func settingField(_ title: String, _ caption: String, @ViewBuilder content: () -> some View) -> some View {
        VStack(alignment: .leading, spacing: 3) {
            Text(title).font(.subheadline.weight(.medium))
            content().textFieldStyle(.roundedBorder)
            Text(caption).font(.caption).foregroundStyle(.secondary)
        }
    }
}

private func foodAgo(_ ts: Double?, interval: Double?) -> String {
    guard let ts, ts > 0 else { return "Never" }
    let now = Date().timeIntervalSince1970
    let diff = now - ts
    if diff < 0 { return "Just now" }
    let days = Int(diff / 86400)
    if let interval, interval > 0 {
        let remaining = Int(interval) - days
        if remaining <= 0 { return "Overdue by \(abs(remaining)) days" }
        if remaining <= 3 { return "Feed in \(remaining) days" }
        return "\(days) days ago (next in \(remaining) days)"
    }
    if days == 0 { return "Today" }
    if days == 1 { return "Yesterday" }
    return "\(days) days ago"
}

private func foodColor(_ ts: Double?, interval: Double?) -> Color {
    guard let ts, ts > 0, let interval, interval > 0 else { return .green }
    let now = Date().timeIntervalSince1970
    let days = Int((now - ts) / 86400)
    let remaining = Int(interval) - days
    if remaining <= 0 { return .red }
    if remaining <= 3 { return .yellow }
    return .green
}
