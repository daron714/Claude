import Foundation

/// Made-up data for the widget gallery and the tests. Real widgets never show it.
enum Sample {
    static func content(_ k: Kind, now: Date = .now) -> CardContent {
        switch k {
        case .performance: .performance(perf(now), SpeedResult(date: now, down: 312, up: 24, delay: 18))
        case .battery: .battery(battery(0.68, now), log(now))
        case .weather: .weather(weather(now), nil)
        case .stocks: .stocks(quotes(now), nil)
        case .calendar: .calendar(calendar(now))
        }
    }
    static func perf(_ now: Date) -> PerfReading {
        PerfReading(date: now, free: 84_000_000_000, total: 256_000_000_000, memUsed: 5.1e9, memTotal: 8e9, cpu: 0.12, heat: "Normal")
    }
    static func battery(_ l: Double, _ now: Date, _ s: BatteryReading.State = .unplugged, low: Bool = false) -> BatteryReading { .init(date: now, level: l, state: s, lowPower: low) }
    static func log(_ now: Date) -> [BatteryReading] {
        [0.45, 0.6, 0.8, 1, 1, 0.95, 0.9, 0.9, 0.85, 0.8, 0.75, 0.75, 0.7, 0.68].enumerated().map { battery($1, now.addingTimeInterval(Double($0 - 13) * 3600)) }
    }
    static func weather(_ now: Date, place: String = "Chicago") -> Weather {
        let c = Calendar.current, hour = c.dateInterval(of: .hour, for: now)!.start, day = c.startOfDay(for: now)
        let t: [Double] = [38, 40, 42, 43, 43, 41, 38, 36, 35, 34, 33, 32]
        let hi: [Double] = [43, 45, 39, 34, 36, 41, 47, 48], lo: [Double] = [29, 33, 27, 21, 24, 28, 35, 36], code = [2, 3, 61, 73, 1, 0, 2, 3]
        return Weather(date: now, place: place, zone: TimeZone.current.secondsFromGMT(for: now), fahrenheit: true, temp: 38, feels: 31, code: 2, isDay: true, wind: 14, humidity: 62, uv: 2, aqi: 41,
                       hours: (0..<36).map { .init(date: hour.addingTimeInterval(Double($0) * 3600), temp: t[$0 % 12], code: code[$0 % 8], day: true) },
                       days: (0..<8).map { i in
                           let d = c.date(byAdding: .day, value: i, to: day)!
                           return .init(date: d, hi: hi[i], lo: lo[i], code: code[i], rain: [0, 10, 80, 65, 5, 0, 20, 30][i], sunrise: d.addingTimeInterval(7.3 * 3600), sunset: d.addingTimeInterval(16.4 * 3600))
                       })
    }
    static func quotes(_ now: Date) -> [Quote] {
        let list: [(String, String, Double, Double)] = [("^GSPC", "S&P 500", 6912.4, 0.42), ("^IXIC", "Nasdaq Composite", 23480.1, 0.71), ("^DJI", "Dow Jones", 48305.2, -0.18),
                                                        ("AAPL", "Apple Inc.", 271.4, 1.12), ("MSFT", "Microsoft Corporation", 488.05, -0.36), ("AMZN", "Amazon.com, Inc.", 231.77, 0.58)]
        return list.enumerated().map { i, q in
            let prev = q.2 / (1 + q.3 / 100)
            let day = (0..<60).map { k -> Double in
                let f = Double(k) / 59, wave = sin(Double(k) * 0.31 + Double(i) * 2) * 0.22 + sin(Double(k) * 0.9 + Double(i)) * 0.09
                return prev + (q.2 - prev) * (f + wave * (1 - f))
            }
            return Quote(symbol: q.0, name: q.1, price: q.2, previous: prev, day: day, date: now)
        }
    }
    static func calendar(_ now: Date, mode: CalendarState.Mode = .day) -> CalendarSnapshot {
        let c = Calendar.current, today = c.startOfDay(for: now)
        func e(_ id: Int, _ t: String, _ start: Date, _ min: Double, place: String = "", join: Bool = false) -> Ev {
            Ev(id: "s\(id)", title: t, start: start, end: start.addingTimeInterval(min * 60), allDay: false, place: place, join: join ? URL(string: "https://meet.google.com/abc-defg-hij") : nil)
        }
        let next = now.addingTimeInterval(34 * 60)
        var all = [e(1, "Weekly planning review with the whole product and design team", next, 45, join: true), e(2, "Lunch with Sam", next.addingTimeInterval(8000), 60, place: "Corner Cafe"),
                   e(3, "Budget call", next.addingTimeInterval(17000), 30, join: true)]
        for i in [-9, -6, -4, -2, 1, 1, 2, 4, 5, 8, 11, 15] { all.append(e(10 + i, ["Dentist", "Studio time", "Team check-in"][abs(i) % 3], c.date(byAdding: .day, value: i, to: today)!.addingTimeInterval(Double(9 + abs(i) % 7) * 3600), 60)) }
        var s = CalendarSnapshot(now: now, state: CalendarState(mode: mode))
        let span = s.state.span(now)
        s.events = all.filter { span.contains($0.start) }.sorted { $0.start < $1.start }
        s.next = all[0]
        return s
    }
}
