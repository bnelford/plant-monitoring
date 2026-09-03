import SwiftUI
import Combine
import Foundation

struct ContentView: View {
    @EnvironmentObject var discovery: DiscoveryService
    @State private var order: [String] = (UserDefaults.standard.array(forKey: "plantOrder") as? [String]) ?? []
    @State private var editMode: EditMode = .inactive

    var body: some View {
        NavigationStack {
            Group {
                if displayed.isEmpty {
                    VStack(spacing: 10) {
                        Image(systemName: "leaf").font(.largeTitle)
                        Text("Searching for monitors…")
                    }
                    .foregroundStyle(.secondary)
                } else {
                    List {
                        ForEach(displayed) { c in
                            NavigationLink {
                                ControllerDetailView(controller: c)
                            } label: {
                                ControllerRow(controller: c)
                            }
                            .buttonStyle(.plain)
                            .listRowSeparator(.hidden)
                            .listRowInsets(.init(top: 6, leading: 16, bottom: 6, trailing: 16))
                            .listRowBackground(Color.clear)
                        }
                        .onMove { from, to in
                            var ids = displayedIds
                            ids.move(fromOffsets: from, toOffset: to)
                            order = ids
                            UserDefaults.standard.set(order, forKey: "plantOrder")
                        }
                    }
                    .listStyle(.plain)
                }
            }
            .navigationTitle("Plant Monitors")
            .toolbar {
                if !displayed.isEmpty {
                    EditButton()
                }
            }
            .environment(\.editMode, $editMode)
        }
    }

    /// Controller ids in the user's saved order, with any newly discovered
    /// controllers (absent from `order`) appended at the end.
    private var displayedIds: [String] {
        let existing = discovery.controllers.map(\.id)
        let known = order.filter { existing.contains($0) }
        let fresh = existing.filter { !order.contains($0) }
        return known + fresh
    }

    private var displayed: [PlantController] {
        displayedIds.compactMap { id in discovery.controllers.first { $0.id == id } }
    }
}

private struct ControllerRow: View {
    let controller: PlantController

    @State private var status: ControllerStatus?
    private let timer = Timer.publish(every: 10, on: .main, in: .common).autoconnect()

    var body: some View {
        HStack(spacing: 14) {
            gauge
            VStack(alignment: .leading, spacing: 4) {
                Text(controller.name).font(.headline)
                Text(controller.hostname ?? controller.ip)
                    .font(.subheadline)
                    .foregroundStyle(.secondary)
                if let status {
                    MoistureBarView(
                        moisture: status.moisture,
                        threshold: status.threshold,
                        greenLo: status.greenLo,
                        greenHi: status.greenHi,
                        targetTolerance: status.targetTolerance,
                        ledBandWidth: status.ledBandWidth
                    )
                    HStack(spacing: 10) {
                        if status.pumpState == 1 {
                            Label("Pump", systemImage: "drop.fill").foregroundStyle(.blue)
                        }
                        if status.wifiConnected == true {
                            Image(systemName: "wifi")
                        } else {
                            Image(systemName: "wifi.slash").foregroundStyle(.red)
                        }
                        if status.sensorFault == true {
                            Image(systemName: "exclamationmark.triangle").foregroundStyle(.orange)
                        }
                        if status.pumpEnabled == false {
                            Label("Disabled", systemImage: "pause.fill").foregroundStyle(.secondary)
                        }
                        if status.led != .off {
                            Text(status.led.label)
                                .foregroundStyle(status.led.colors.first ?? .gray)
                        }
                    }
                    .font(.caption)
                    .foregroundStyle(.secondary)
                }
            }
            Spacer(minLength: 0)
            if let led = status?.led, led != .off {
                LEDIndicatorView(state: led)
            }
        }
        .padding()
        .background(.ultraThinMaterial, in: RoundedRectangle(cornerRadius: 16))
        .task { await load() }
        .onReceive(timer) { _ in Task { await load() } }
    }

    private var gauge: some View {
        let value = status?.moisture ?? 0
        let tickAngle = Angle.degrees(min(max(status?.threshold ?? 0, 0), 100) / 100 * 360)
        return ZStack {
            Circle().stroke(Color.secondary.opacity(0.2), lineWidth: 6)
            Circle()
                .trim(from: 0, to: CGFloat(min(max(value, 0), 100) / 100))
                .stroke(moistureColor, style: StrokeStyle(lineWidth: 6, lineCap: .round))
                .rotationEffect(.degrees(-90))
            if status?.threshold != nil {
                Rectangle()
                    .fill(Color.primary)
                    .frame(width: 2.5, height: 9)
                    .offset(y: -21)
                    .rotationEffect(tickAngle)
            }
            Text(status == nil ? "?" : "\(Int(value))%")
                .font(.caption2.bold())
                .foregroundStyle(moistureColor)
        }
        .frame(width: 46, height: 46)
    }

    private var moistureColor: Color {
        status?.led.gaugeColor ?? .gray
    }

    private func load() async {
        guard let s = try? await APIClient.status(of: controller) else { return }
        status = s
    }
}

private struct LEDIndicatorView: View {
    let state: LEDIndicator
    @State private var phase = false

    var body: some View {
        Circle()
            .fill(currentColor)
            .frame(width: 16, height: 16)
            .opacity(state.blinking ? (phase ? 1 : 0.25) : 1)
            .overlay(Circle().stroke(Color.primary.opacity(0.15), lineWidth: 1))
            .accessibilityLabel("LED: \(state.label)")
            .onAppear {
                withAnimation(.easeInOut(duration: 0.5).repeatForever(autoreverses: true)) {
                    phase.toggle()
                }
            }
    }

    private var currentColor: Color {
        if state.colors.count == 2 && phase {
            return state.colors[1]
        }
        return state.colors.first ?? .gray
    }
}
