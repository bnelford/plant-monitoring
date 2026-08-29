import SwiftUI

@main
struct PlantMonitorApp: App {
    @StateObject private var discovery = DiscoveryService()

    var body: some Scene {
        WindowGroup {
            ContentView()
                .environmentObject(discovery)
                .onAppear { discovery.start() }
                .onDisappear { discovery.stop() }
        }
    }
}
