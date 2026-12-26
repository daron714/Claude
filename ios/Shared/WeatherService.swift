import CoreLocation
import Foundation

struct Weather: Codable, Equatable {
    struct Hour: Codable, Equatable { var date: Date, temp: Double, code: Int, day: Bool }
    struct Day: Codable, Equatable { var date: Date, hi: Double, lo: Double, code: Int, rain: Double, sunrise: Date, sunset: Date }
    var date: Date, place: String, zone: Int, fahrenheit: Bool
    var temp: Double, feels: Double, code: Int, isDay: Bool
    var wind: Double, humidity: Double, uv: Double, aqi: Double?
    var hours: [Hour], days: [Day]

    var timeZone: TimeZone { TimeZone(secondsFromGMT: zone) ?? .current }
    /// Hours from the one that `now` is in.
    func next(_ n: Int, from now: Date) -> [Hour] { Array(hours.filter { $0.date > now.addingTimeInterval(-3600) }.prefix(n)) }
    /// Days from today on, so that an old forecast never calls yesterday "today".
    func daysAhead(from now: Date) -> [Day] { days.filter { $0.date > now.addingTimeInterval(-86400) } }
    func clock(_ d: Date) -> String {
        var f = Date.FormatStyle(date: .omitted, time: .shortened); f.timeZone = timeZone
        return d.formatted(f)
    }
    func hourLabel(_ d: Date) -> String {
        var f = Date.FormatStyle().hour(.defaultDigits(amPM: .narrow)); f.timeZone = timeZone
        return d.formatted(f).replacingOccurrences(of: "\u{202F}", with: "").lowercased()
    }
    func weekday(_ d: Date) -> String {
        var f = Date.FormatStyle().weekday(.abbreviated); f.timeZone = timeZone
        return d.formatted(f)
    }
    static func about(_ code: Int, day: Bool = true) -> (text: String, symbol: String) {
        switch code {
        case 0: ("Clear", day ? "sun.max" : "moon.stars")
        case 1: ("Mostly clear", day ? "sun.max" : "moon.stars")
        case 2: ("Partly cloudy", day ? "cloud.sun" : "cloud.moon")
        case 3: ("Cloudy", "cloud")
        case 45, 48: ("Fog", "cloud.fog")
        case 51...57: ("Drizzle", "cloud.drizzle")
        case 61, 63, 80, 81: ("Rain", "cloud.rain")
        case 65, 82: ("Heavy rain", "cloud.heavyrain")
        case 66, 67: ("Freezing rain", "cloud.sleet")
        case 71...77, 85, 86: ("Snow", "cloud.snow")
        case 95...99: ("Thunderstorm", "cloud.bolt.rain")
        default: ("Unknown", "cloud")
        }
    }
}

/// Weather from Open-Meteo (open-meteo.com), which needs no key or account.
enum WeatherService {
    private struct Forecast: Decodable {
        struct Current: Decodable { var temperature_2m, apparent_temperature, relative_humidity_2m, wind_speed_10m: Double; var weather_code, is_day: Int }
        struct Hourly: Decodable { var time: [Double]; var temperature_2m, uv_index: [Double?]; var weather_code, is_day: [Int?] }
        struct Daily: Decodable { var time, sunrise, sunset: [Double]; var temperature_2m_max, temperature_2m_min, precipitation_probability_max: [Double?]; var weather_code: [Int?] }
        var utc_offset_seconds: Int, current: Current, hourly: Hourly, daily: Daily
    }
    private struct Air: Decodable { struct Current: Decodable { var us_aqi: Double? }; var current: Current }
    private struct Cities: Decodable {
        struct City: Decodable { var name: String, latitude, longitude: Double, admin1: String?, country: String? }
        var results: [City]?
    }

    static func fetch(_ p: Place, fahrenheit f: Bool) async throws -> Weather {
        // Two decimals is about 1 km: close enough for weather without giving away an address.
        let at = String(format: "latitude=%.2f&longitude=%.2f", p.lat, p.lon)
        let u = f ? "&temperature_unit=fahrenheit&wind_speed_unit=mph" : ""
        let url = "https://api.open-meteo.com/v1/forecast?\(at)&current=temperature_2m,apparent_temperature,relative_humidity_2m,wind_speed_10m,weather_code,is_day&hourly=temperature_2m,weather_code,is_day,uv_index&daily=temperature_2m_max,temperature_2m_min,weather_code,precipitation_probability_max,sunrise,sunset&timezone=auto&timeformat=unixtime&forecast_days=8" + u
        async let airData = try? Net.data(URL(string: "https://air-quality-api.open-meteo.com/v1/air-quality?\(at)&current=us_aqi")!)
        let x = try decode(await Net.data(URL(string: url)!), place: p.name, fahrenheit: f)
        var w = x
        if let a = await airData { w.aqi = (try? JSONDecoder().decode(Air.self, from: a))?.current.us_aqi }
        return w
    }

    static func decode(_ data: Data, place: String, fahrenheit: Bool, now: Date = .now) throws -> Weather {
        let x = try JSONDecoder().decode(Forecast.self, from: data)
        let h = x.hourly, d = x.daily
        let hours: [Weather.Hour] = h.time.indices.compactMap { i in
            guard let t = h.temperature_2m[i] else { return nil }
            return .init(date: Date(timeIntervalSince1970: h.time[i]), temp: t, code: h.weather_code[i] ?? 3, day: (h.is_day[i] ?? 1) == 1)
        }
        let days: [Weather.Day] = d.time.indices.compactMap { i in
            guard let hi = d.temperature_2m_max[i], let lo = d.temperature_2m_min[i] else { return nil }
            return .init(date: Date(timeIntervalSince1970: d.time[i]), hi: hi, lo: lo, code: d.weather_code[i] ?? 3, rain: d.precipitation_probability_max[i] ?? 0,
                         sunrise: Date(timeIntervalSince1970: d.sunrise[i]), sunset: Date(timeIntervalSince1970: d.sunset[i]))
        }
        guard !days.isEmpty else { throw Problem("No forecast for this place") }
        let uvAt = h.time.lastIndex { $0 <= now.timeIntervalSince1970 } ?? 0
        return Weather(date: now, place: place, zone: x.utc_offset_seconds, fahrenheit: fahrenheit, temp: x.current.temperature_2m,
                       feels: x.current.apparent_temperature, code: x.current.weather_code, isDay: x.current.is_day == 1,
                       wind: x.current.wind_speed_10m, humidity: x.current.relative_humidity_2m, uv: (h.uv_index.indices.contains(uvAt) ? h.uv_index[uvAt] : nil) ?? 0,
                       aqi: nil, hours: hours, days: days)
    }

    static func search(_ text: String) async throws -> [Place] {
        var c = URLComponents(string: "https://geocoding-api.open-meteo.com/v1/search")!
        c.queryItems = [.init(name: "name", value: text), .init(name: "count", value: "12")]
        return try JSONDecoder().decode(Cities.self, from: await Net.data(c.url!)).results?.map {
            Place(name: $0.name, detail: [$0.admin1, $0.country].compactMap { $0 }.joined(separator: ", "), lat: $0.latitude, lon: $0.longitude)
        } ?? []
    }

    /// The chosen city, or the phone's place. Throws a message that says what to do.
    @MainActor static func currentPlace() async throws -> Place {
        if let c = Store.city { return c }
        let l = Locator()
        switch l.status {
        case .denied, .restricted: throw Problem("Location is off")
        case .notDetermined: throw Problem("Choose a place")
        default: break
        }
        if let p = await l.locate() { Store.lastPlace = p; return p }
        if let p = Store.lastPlace { return p }
        throw Problem("Location not found yet")
    }
}

@MainActor final class Locator: NSObject, @preconcurrency CLLocationManagerDelegate {
    private let m = CLLocationManager()
    private var wait: CheckedContinuation<Place?, Never>?
    private var ask: CheckedContinuation<Void, Never>?
    override init() { super.init(); m.delegate = self; m.desiredAccuracy = kCLLocationAccuracyKilometer }
    var status: CLAuthorizationStatus { m.authorizationStatus }

    func requestPermission() async {
        guard status == .notDetermined else { return }
        await withCheckedContinuation { ask = $0; m.requestWhenInUseAuthorization() }
    }
    func locate() async -> Place? {
        if let l = m.location, l.timestamp.timeIntervalSinceNow > -900 { return place(l) }
        return await withCheckedContinuation { c in
            wait = c
            m.requestLocation()
            Task { try? await Task.sleep(for: .seconds(8)); self.finish(nil) }
        }
    }
    private func place(_ l: CLLocation) -> Place {
        Place(name: "My location", lat: (l.coordinate.latitude * 100).rounded() / 100, lon: (l.coordinate.longitude * 100).rounded() / 100)
    }
    private func finish(_ p: Place?) { wait?.resume(returning: p); wait = nil }
    func locationManager(_ manager: CLLocationManager, didUpdateLocations l: [CLLocation]) { finish(l.last.map(place)) }
    func locationManager(_ manager: CLLocationManager, didFailWithError error: any Error) { finish(manager.location.map(place)) }
    func locationManagerDidChangeAuthorization(_ manager: CLLocationManager) {
        if manager.authorizationStatus != .notDetermined { ask?.resume(); ask = nil }
    }
}
