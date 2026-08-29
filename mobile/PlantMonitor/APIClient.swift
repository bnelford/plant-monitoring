import Foundation

enum APIError: LocalizedError {
    case invalidURL
    case badStatus(Int)
    case transport(Error)
    case badBody(String)

    var errorDescription: String? {
        switch self {
        case .invalidURL: return "Invalid controller URL"
        case .badStatus(let c): return "HTTP \(c) from controller"
        case .transport(let e): return e.localizedDescription
        case .badBody(let b): return "Unexpected response: \(String(b.prefix(300)))"
        }
    }
}

/// Thin REST client that talks straight to a controller's IP:port.
/// Responses are parsed leniently so loosely-typed firmware JSON
/// (snake_case keys, numbers-as-strings, etc.) still decodes.
struct APIClient {
    static func status(of c: PlantController) async throws -> ControllerStatus? {
        guard let url = URL(string: "http://\(c.ip):\(c.port)/api/status") else { throw APIError.invalidURL }
        let (dict, raw) = try await getData(url)
        guard let dict else { throw APIError.badBody(raw) }
        return ControllerStatus(json: dict)
    }

    static func config(of c: PlantController) async throws -> ControllerConfig? {
        guard let url = URL(string: "http://\(c.ip):\(c.port)/api/config") else { throw APIError.invalidURL }
        let (dict, raw) = try await getData(url)
        guard let dict else { throw APIError.badBody(raw) }
        return ControllerConfig(json: dict)
    }

    @discardableResult
    static func sendAction(_ action: String, to c: PlantController) async throws -> ControllerStatus? {
        guard let url = URL(string: "http://\(c.ip):\(c.port)/api/action") else { throw APIError.invalidURL }
        var req = URLRequest(url: url); req.httpMethod = "POST"; req.timeoutInterval = 8
        req.setValue("application/json", forHTTPHeaderField: "Content-Type")
        req.httpBody = try JSONEncoder().encode(ActionRequest(action: action))
        let (data, resp) = try await URLSession.shared.data(for: req)
        try check(resp)
        guard let dict = extractDict(try? JSONSerialization.jsonObject(with: data)) else { return nil }
        return ControllerStatus(json: dict)
    }

    @discardableResult
    static func saveConfig(_ cfg: ControllerConfig, to c: PlantController) async throws -> Bool {
        guard let url = URL(string: "http://\(c.ip):\(c.port)/api/config") else { throw APIError.invalidURL }
        var req = URLRequest(url: url); req.httpMethod = "POST"; req.timeoutInterval = 8
        req.setValue("application/json", forHTTPHeaderField: "Content-Type")
        req.httpBody = try JSONEncoder().encode(cfg)
        let (_, resp) = try await URLSession.shared.data(for: req)
        if let http = resp as? HTTPURLResponse { return 200..<300 ~= http.statusCode }
        return false
    }

    // MARK: - helpers

    private static func getData(_ url: URL) async throws -> (dict: [String: Any]?, raw: String) {
        var req = URLRequest(url: url); req.timeoutInterval = 8
        let (data, resp) = try await URLSession.shared.data(for: req)
        try check(resp)
        // Strip a UTF-8 BOM and any trailing NULs that some embedded
        // firmware prepend/append, which otherwise make JSON parsing fail.
        var body = data
        if body.starts(with: [0xEF, 0xBB, 0xBF]) { body.removeFirst(3) }
        while body.last == 0 { body.removeLast() }
        let raw = String(data: body, encoding: .utf8) ?? ""
        guard let obj = try? JSONSerialization.jsonObject(with: body) else { return (nil, raw) }
        return (extractDict(obj), raw)
    }

    /// Accept a top-level object, a single-key wrapper ({"status": {...}}), or a one-element array.
    private static func extractDict(_ obj: Any?) -> [String: Any]? {
        if let d = obj as? [String: Any] {
            if d.count == 1, let inner = d.values.first as? [String: Any] { return inner }
            return d
        }
        if let arr = obj as? [[String: Any]], let first = arr.first { return first }
        return nil
    }

    private static func check(_ resp: URLResponse) throws {
        guard let http = resp as? HTTPURLResponse else { throw APIError.invalidURL }
        guard 200..<300 ~= http.statusCode else { throw APIError.badStatus(http.statusCode) }
    }
}
