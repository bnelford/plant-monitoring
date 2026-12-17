import Foundation
import Combine

/// Discovers plant monitors on the local network via Bonjour (`_plantmon._tcp`).
/// Resolves each service to its IPv4 address + TXT record (plant name) and
/// exposes the result on the main thread for SwiftUI.
final class DiscoveryService: NSObject, ObservableObject {
    @Published var controllers: [PlantController] = []
    private var browser: NetServiceBrowser?
    private var pending: [NetService] = []

    func start() {
        let b = NetServiceBrowser()
        b.delegate = self
        b.schedule(in: .main, forMode: .common)
        b.searchForServices(ofType: "_plantmon._tcp.", inDomain: "")
        browser = b
    }

    func stop() {
        browser?.stop(); browser = nil
        pending.forEach { $0.stop() }; pending.removeAll()
    }

    func refresh() {
        stop()
        start()
    }

    private func upsert(_ c: PlantController) {
        DispatchQueue.main.async {
            // Dedupe by IP: if another controller has the same IP, remove it
            if let i = self.controllers.firstIndex(where: { $0.ip == c.ip && $0.id != c.id }) {
                self.controllers.remove(at: i)
            }
            if let i = self.controllers.firstIndex(where: { $0.id == c.id }) {
                self.controllers[i] = c
            } else {
                self.controllers.append(c)
            }
        }
    }

    private func remove(id: String) {
        DispatchQueue.main.async { self.controllers.removeAll { $0.id == id } }
    }
}

extension DiscoveryService: NetServiceBrowserDelegate {
    func netServiceBrowser(_ browser: NetServiceBrowser, didFind service: NetService, moreComing: Bool) {
        service.delegate = self
        service.resolve(withTimeout: 5)
        pending.append(service)
    }
    func netServiceBrowser(_ browser: NetServiceBrowser, didRemove service: NetService, moreComing: Bool) {
        remove(id: service.name)
    }
}

extension DiscoveryService: NetServiceDelegate {
    func netServiceDidResolveAddress(_ sender: NetService) {
        guard let ip = sender.ipv4Address else { return }
        let txt = NetService.dictionary(fromTXTRecord: sender.txtRecordData() ?? Data())
        let name = txt["name"].flatMap { String(data: $0, encoding: .utf8) }
        let c = PlantController(id: sender.name,
                                name: (name?.isEmpty == false ? name : sender.name) ?? sender.name,
                                hostname: sender.hostName,
                                ip: ip,
                                port: sender.port)
        upsert(c)
        pending.removeAll { $0 === sender }
    }

    func netService(_ sender: NetService, didNotResolve errorDict: [String: NSNumber]) {
        pending.removeAll { $0 === sender }
    }
}

extension NetService {
    /// First IPv4 address from the resolved `addresses` list, or nil.
    var ipv4Address: String? {
        guard let addresses else { return nil }
        for data in addresses {
            var result: String?
            data.withUnsafeBytes { raw in
                guard let base = raw.baseAddress else { return }
                let sa = base.assumingMemoryBound(to: sockaddr.self)
                if sa.pointee.sa_family == sa_family_t(AF_INET) {
                    let sin = UnsafeRawPointer(sa).assumingMemoryBound(to: sockaddr_in.self).pointee
                    result = String(cString: inet_ntoa(sin.sin_addr))
                }
            }
            if let result { return result }
        }
        return nil
    }
}
