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
                    .refreshable {
                        discovery.refresh()
                    }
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
        let tol = Double(status?.targetTolerance ?? 10)
        let bw = Double(status?.ledBandWidth ?? 20)
        let th = Double(status?.threshold ?? 10)
        let gl = status?.greenLo ?? (th + tol)
        let gh = status?.greenHi ?? (th + bw + tol)
        let oh = (status?.greenHi ?? (th + bw + tol)) + tol
        let barMax = max(100.0, oh + 10)

        func arc(_ v: Double) -> Double { min(max(v / barMax, 0), 1) }

        return ZStack {
            // Tapered ring: thin at top (dry), fat at bottom (wet)
            let segments = 30
            ForEach(0..<segments, id: \.self) { i in
                let t = Double(i) / Double(segments)
                let tNext = Double(i + 1) / Double(segments)
                let fromFrac = t
                let toFrac = tNext
                // Width tapers linearly from 2 at top to 10 just before completing circle
                let w = 2 + 8 * t
                // Find which band this segment falls in
                let segMid = (fromFrac + toFrac) / 2
                let segColor: Color = {
                    if segMid < arc(th) { return .red }
                    if segMid < arc(gl) { return .yellow }
                    if segMid < arc(gh) { return .green }
                    if segMid < arc(oh) { return .yellow }
                    return .red
                }()
                Circle()
                    .trim(from: CGFloat(fromFrac), to: CGFloat(toFrac))
                    .stroke(segColor, style: StrokeStyle(lineWidth: w, lineCap: .butt))
                    .rotationEffect(.degrees(-90))
            }

            // Threshold tick
            if status?.threshold != nil {
                let tickAngle = Angle.degrees(arc(th) * 360)
                let tickW: CGFloat = 2 + 8 * CGFloat(arc(th))
                let tickR: CGFloat = 25 - tickW / 2
                Rectangle()
                    .fill(Color.primary)
                    .frame(width: 1.5, height: tickW + 2)
                    .offset(y: -tickR)
                    .rotationEffect(tickAngle)
            }

            // Moisture marker
            let markerAngle = Angle.degrees(arc(value) * 360)
            let markerW: CGFloat = 2 + 8 * CGFloat(arc(value))
            let markerR: CGFloat = 25 - markerW / 2
            Circle()
                .fill(Color.white)
                .frame(width: 3, height: 3)
                .overlay(Circle().stroke(Color.black.opacity(0.3), lineWidth: 0.5))
                .offset(y: -markerR)
                .rotationEffect(markerAngle)

            // Center text
            Text(status == nil ? "?" : "\(Int(value))%")
                .font(.caption2.bold())
                .foregroundStyle(moistureColor)
        }
        .frame(width: 50, height: 50)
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
