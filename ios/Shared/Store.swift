import Foundation

/// Everything the app and the widgets share. It lives only on this iPhone.
enum Store {
    static let groupID = Bundle.main.object(forInfoDictionaryKey: "DWAppGroup") as? String ?? ""
    /// False if the app was installed without the shared App Group. The widgets then still
    /// work, but with default settings, because they cannot see what the app saved.
    static let isShared = FileManager.default.containerURL(forSecurityApplicationGroupIdentifier: groupID) != nil
    nonisolated(unsafe) static let d: UserDefaults = (isShared ? UserDefaults(suiteName: groupID) : nil) ?? .standard

    static func get<T: Decodable>(_ key: String, _ type: T.Type = T.self) -> T? {
        d.data(forKey: key).flatMap { try? JSONDecoder().decode(T.self, from: $0) }
    }
    static func set<T: Encodable>(_ key: String, _ value: T?) {
        if let value, let data = try? JSONEncoder().encode(value) { d.set(data, forKey: key) } else { d.removeObject(forKey: key) }
    }

    static var look: Look {
        get { Look(rawValue: d.string(forKey: "look") ?? "") ?? .neon }
        set { d.set(newValue.rawValue, forKey: "look") }
    }
    /// A look chosen in the app for one kind of widget. Kinds that are missing follow the main look.
    static var ownLooks: [String: String] {
        get { d.dictionary(forKey: "ownLooks") as? [String: String] ?? [:] }
        set { d.set(newValue, forKey: "ownLooks") }
    }
    static func look(for k: Kind) -> Look { ownLooks[k.rawValue].flatMap(Look.init) ?? look }
    static var tickers: [String] {
        get { d.stringArray(forKey: "tickers") ?? ["^GSPC", "^IXIC", "^DJI", "AAPL", "MSFT", "AMZN"] }
        set { d.set(newValue, forKey: "tickers") }
    }
    /// nil means "use my location".
    static var city: Place? { get { get("city") } set { set("city", newValue) } }
    static var lastPlace: Place? { get { get("lastPlace") } set { set("lastPlace", newValue) } }
    static var units: Units {
        get { Units(rawValue: d.string(forKey: "units") ?? "") ?? .auto }
        set { d.set(newValue.rawValue, forKey: "units") }
    }
    static var weather: Weather? { get { get("weather") } set { set("weather", newValue) } }
    static var quotes: [Quote] { get { get("quotes") ?? [] } set { set("quotes", newValue) } }
    static var perf: PerfReading? { get { get("perf") } set { set("perf", newValue) } }
    static var speed: SpeedResult? { get { get("speed") } set { set("speed", newValue) } }
    static var battery: BatteryReading? { get { get("battery") } set { set("battery", newValue) } }
    static var batteryLog: [BatteryReading] { get { get("batteryLog") ?? [] } set { set("batteryLog", newValue) } }
    static var calendarState: CalendarState { get { get("calendarState") ?? CalendarState() } set { set("calendarState", newValue) } }
    /// Calendars chosen in the app. nil means "choose for me": Google calendars if there are any, else all.
    static var calendars: [String]? { get { get("calendars") } set { set("calendars", newValue) } }

    static func save(battery r: BatteryReading) {
        battery = r
        var log = batteryLog.filter { $0.date > r.date.addingTimeInterval(-86400) }
        if let last = log.last, last.level == r.level, r.date.timeIntervalSince(last.date) < 600 { return }
        log.append(r)
        batteryLog = Array(log.suffix(96))
    }
}

struct Place: Codable, Equatable, Identifiable {
    var name: String, detail: String = "", lat: Double, lon: Double
    var id: String { "\(lat),\(lon)" }
}

enum Units: String, CaseIterable {
    case auto, fahrenheit, celsius
    var name: String { self == .auto ? "Same as iPhone" : self == .fahrenheit ? "°F, mph" : "°C, km/h" }
    var isF: Bool { self == .auto ? Locale.current.measurementSystem == .us : self == .fahrenheit }
}

struct Problem: LocalizedError {
    var text: String
    init(_ t: String) { text = t }
    var errorDescription: String? { text }
}

enum Net {
    static func data(_ url: URL) async throws -> Data {
        var r = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 10)
        r.setValue("Mozilla/5.0", forHTTPHeaderField: "User-Agent")
        // One dropped request should not mark a widget as offline, so try twice.
        let (d, resp): (Data, URLResponse)
        do { (d, resp) = try await URLSession.shared.data(for: r) } catch {
            try await Task.sleep(for: .seconds(1))
            (d, resp) = try await URLSession.shared.data(for: r)
        }
        guard (resp as? HTTPURLResponse)?.statusCode == 200 else { throw Problem("The service did not answer") }
        return d
    }
}
