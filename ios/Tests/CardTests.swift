import EventKit
import SwiftUI
import XCTest
@testable import DeskWidgets

let shots = URL(fileURLWithPath: "/tmp/deskshots")

@MainActor final class CardTests: XCTestCase {
    /// Widget sizes: iPhone SE (the smallest that runs iOS 18), a standard iPhone, and a Pro Max.
    static let phones: [(String, [CardSize: CGSize])] = [
        ("se", [.small: .init(width: 148, height: 148), .medium: .init(width: 321, height: 148), .large: .init(width: 321, height: 324)]),
        ("std", [.small: .init(width: 158, height: 158), .medium: .init(width: 338, height: 158), .large: .init(width: 338, height: 354)]),
        ("max", [.small: .init(width: 170, height: 170), .medium: .init(width: 364, height: 170), .large: .init(width: 364, height: 382)]),
    ]
    let now = Calendar.current.date(from: DateComponents(year: 2026, month: 12, day: 28, hour: 9, minute: 41))!

    override func setUp() { FitCheck.on = true; FitCheck.bad = [:]; FitCheck.good = []; try? FileManager.default.createDirectory(at: shots, withIntermediateDirectories: true) }

    func card(_ l: Look, _ k: Kind, _ s: CardSize, _ c: CardContent, _ size: CGSize, accented: Bool = false, tag: String = "") -> some View {
        let shape = RoundedRectangle(cornerRadius: 23, style: .continuous)
        return ZStack {
            if accented { LinearGradient(colors: [Color(white: 0.34), Color(white: 0.22)], startPoint: .top, endPoint: .bottom) } else { CardBackground(t: Theme(look: l, kind: k, alert: c.alert)) }
            WidgetCard(look: l, kind: k, size: s, content: c, now: now, accented: accented, tag: tag)
        }.frame(width: size.width, height: size.height).containerShape(shape).clipShape(shape)
    }
    func save(_ v: some View, _ name: String) throws {
        let r = ImageRenderer(content: v.padding(10).background(Color(red: 0.55, green: 0.6, blue: 0.66)))
        r.scale = 2
        let i = try XCTUnwrap(r.uiImage)
        try XCTUnwrap(i.jpegData(compressionQuality: 0.8)).write(to: shots.appendingPathComponent(name + ".jpg"))
    }

    /// 5 widgets x 3 sizes x 7 looks, on 3 phone sizes: 315 cards. Nothing may be cut or too tall.
    func testEveryCardFits() throws {
        for l in Look.allCases {
            for (phone, sizes) in Self.phones {
                try save(sheet(l, sizes, accented: false), "\(l.rawValue)-\(phone)")
            }
            try save(sheet(l, Self.phones[1].1, accented: true), "\(l.rawValue)-tinted")
        }
        report()
    }
    func sheet(_ l: Look, _ sizes: [CardSize: CGSize], accented: Bool) -> some View {
        HStack(alignment: .top, spacing: 10) {
            ForEach(Kind.allCases) { k in
                VStack(alignment: .leading, spacing: 10) {
                    ForEach(CardSize.allCases, id: \.self) { s in self.card(l, k, s, Sample.content(k, now: self.now), sizes[s]!, accented: accented) }
                }
            }
        }
    }

    /// Trouble: no data, offline, refused, empty, very long, extreme values, low battery, week and month.
    func testTroubleStatesFit() throws {
        let n = now
        var long = Sample.calendar(n)
        long.events = (0..<11).map { (i: Int) -> Ev in
            let start: Date = n.addingTimeInterval(7000 + 900 * Double(i))
            let title = "Quarterly cross-functional strategy alignment workshop with external partners and the entire leadership team, part \(i + 1)"
            return Ev(id: "\(i)", title: title, start: start, end: start.addingTimeInterval(2000), allDay: i == 0, place: "Room with an extremely long name on the 14th floor of the north building")
        }
        long.next = long.events[1]
        var far = CalendarSnapshot(now: n); far.next = Ev(id: "x", title: "Flight", start: n.addingTimeInterval(86400 * 12), end: n.addingTimeInterval(86400 * 12 + 3600), allDay: false)
        var hours = Sample.calendar(n); hours.next?.start = n.addingTimeInterval(83000)
        var cold = Sample.weather(n, place: "San Fernando del Valle de Catamarca"); cold.temp = -18; cold.feels = -27; cold.code = 66; cold.aqi = 312
        cold.hours = cold.hours.map { var h = $0; h.temp = -h.temp; return h }; cold.days = cold.days.map { var d = $0; d.hi = -d.lo; d.lo = -40; d.rain = 100; return d }
        var full = Sample.perf(n); full.free = 1_400_000_000; full.total = 1_024_000_000_000; full.cpu = 1; full.memUsed = 8e9; full.heat = "Very hot"
        var big = Sample.quotes(n); big[0].price = 748_321; big[0].previous = 300_000; big[1].symbol = "BRK-B.LONGNAME"; big[2].day = []; big += [Quote(symbol: "PENNY", name: "Penny", price: 0.02, previous: 0.2, day: [1, 1, 1], date: n), Quote(symbol: "X7", name: "Seven", price: 7, previous: 7, day: [1], date: n), Quote(symbol: "X8", name: "Eight", price: 8, previous: 8, day: [], date: n)]
        let states: [(String, Kind, CardContent)] = [
            ("week", .calendar, .calendar(Sample.calendar(n, mode: .week))), ("month", .calendar, .calendar(Sample.calendar(n, mode: .month))),
            ("long", .calendar, .calendar(long)), ("hours", .calendar, .calendar(hours)), ("far", .calendar, .calendar(far)), ("empty", .calendar, .calendar(CalendarSnapshot(now: n))),
            ("refused", .calendar, .calendar(CalendarSnapshot(access: .no, now: n))), ("notasked", .calendar, .calendar(CalendarSnapshot(access: .notAsked, now: n))),
            ("bat20", .battery, .battery(Sample.battery(0.2, n), [])), ("bat10", .battery, .battery(Sample.battery(0.1, n, low: true), Sample.log(n))),
            ("bat100", .battery, .battery(Sample.battery(1, n, .charging, low: true), Sample.log(n))), ("batnone", .battery, .battery(nil, [])),
            ("offline", .weather, .weather(Sample.weather(n), "Offline")), ("cold", .weather, .weather(cold, nil)), ("denied", .weather, .weather(nil, "Location is off")), ("nonet", .weather, .weather(nil, "Weather unavailable")),
            ("offline", .stocks, .stocks(Sample.quotes(n), "Prices not available")), ("extreme", .stocks, .stocks(big, nil)), ("none", .stocks, .stocks([], nil)), ("nonet", .stocks, .stocks([], "Prices not available")),
            ("full", .performance, .performance(full, SpeedResult(date: n, down: 1240, up: 988, delay: 240))), ("nospeed", .performance, .performance(Sample.perf(n), nil)), ("none", .performance, .performance(nil, nil)),
        ]
        for l in Look.allCases {
            for (part, group) in [("a", states.prefix(12)), ("b", states.dropFirst(12))] {
                let sheet = VStack(alignment: .leading, spacing: 10) {
                    ForEach(0..<3, id: \.self) { r in
                        HStack(alignment: .top, spacing: 10) {
                            ForEach(Array(group.dropFirst(r * 4).prefix(4).enumerated()), id: \.offset) { _, x in
                                self.card(l, x.1, .small, x.2, Self.phones[0].1[.small]!, tag: x.0)
                                self.card(l, x.1, .medium, x.2, Self.phones[0].1[.medium]!, tag: x.0)
                            }
                        }
                    }
                }
                try save(sheet, "\(l.rawValue)-trouble-\(part)")
            }
            let picked = [0, 1, 2, 4, 5, 9, 10, 12, 13, 17, 20].map { states[$0] }
            let large = HStack(spacing: 10) {
                ForEach(Array(picked.enumerated()), id: \.offset) { _, x in self.card(l, x.1, .large, x.2, Self.phones[0].1[.large]!, tag: x.0) }
            }
            try save(large, "\(l.rawValue)-trouble-large")
        }
        report()
    }
    func report() {
        let f = FitCheck.faults
        try? f.joined(separator: "\n").write(to: shots.appendingPathComponent("faults-\(name.filter(\.isLetter)).txt"), atomically: true, encoding: .utf8)
        XCTAssert(f.isEmpty, "\(f.count) things do not fit:\n" + f.prefix(60).joined(separator: "\n"))
    }

    /// Text needs 4.5:1 against its background, in every look, widget and battery state.
    func testContrast() {
        for l in Look.allCases { for k in Kind.allCases { for a in k == .battery ? [0, 1, 2] : [0] {
            let p = Palette.of(l, k, alert: a)
            for b in p.bg { for (n, c) in [("ink", p.ink), ("dim", p.dim), ("good", p.good), ("bad", p.bad), ("warn", p.warn), ("crit", p.crit)] {
                XCTAssertGreaterThanOrEqual(c.contrast(b), 4.5, "\(l) \(k) \(a) \(n)")
            } }
            XCTAssertGreaterThanOrEqual(p.ink.contrast(p.tile), 4.5, "\(l) \(k) ink on tile")
            XCTAssertGreaterThanOrEqual(p.accent.contrast(p.track), 1.5, "\(l) \(k) \(a) bar on its track")
        } } }
    }
}

final class LogicTests: XCTestCase {
    func testOwnLook() {
        let old = (Store.look, Store.ownLooks); defer { (Store.look, Store.ownLooks) = old }
        Store.look = .neon; Store.ownLooks = ["stocks": "blueprint"]
        XCTAssertEqual(LookChoice.app.look(for: .stocks), .blueprint)
        XCTAssertEqual(LookChoice.app.look(for: .weather), .neon)
        XCTAssertEqual(LookChoice.phosphor.look(for: .stocks), .phosphor)
    }
    func testLiveWeatherAndStocks() async throws {
        let w = try await WeatherService.fetch(Place(name: "Chicago", lat: 41.88, lon: -87.63), fahrenheit: true)
        XCTAssertGreaterThanOrEqual(w.daysAhead(from: .now).count, 7); XCTAssertEqual(w.next(8, from: .now).count, 8); XCTAssertNotNil(w.aqi)
        let sunrise = Calendar(identifier: .gregorian).dateComponents(in: w.timeZone, from: w.days[0].sunrise).hour!
        XCTAssert((4...9).contains(sunrise), "sunrise at \(sunrise)")
        let cities = try await WeatherService.search("Austin"); XCTAssert(cities.contains { $0.detail.contains("Texas") })
        for s in ["^GSPC", "^IXIC", "^DJI", "AAPL", "MSFT", "AMZN"] {
            let q = try await StockService.source.quote(s)
            XCTAssertGreaterThan(q.price, 0); XCTAssertGreaterThan(q.previous, 0); XCTAssertLessThan(abs(q.change), 30)
        }
        let f = try await StockService.source.search("nvidia"); XCTAssert(f.contains { $0.symbol == "NVDA" })
    }
    func testLiveSpeedTest() async throws {
        let s = try await SpeedTest.run { _ in }
        XCTAssertGreaterThan(s.down, 0); XCTAssertGreaterThan(s.up, 0); XCTAssert(s.delay > 0 && s.delay < 5000)
    }
    func testDeviceReadings() async {
        let r = await Device.performance()
        XCTAssertGreaterThan(r.free, 0); XCTAssertGreaterThan(r.total, r.free); XCTAssertNotNil(r.cpu); XCTAssert(r.memShare > 0 && r.memShare <= 1)
    }
    func testSharedStorage() { XCTAssert(Store.isShared, "App Group \(Store.groupID)") }
    func testJoinLinks() {
        XCTAssertEqual(CalendarService.joinLink([nil, "Room 4", "Join: https://us02web.zoom.us/j/123?pwd=a\nBye"])?.host(), "us02web.zoom.us")
        XCTAssertEqual(CalendarService.joinLink(["https://meet.google.com/abc-defg-hij"])?.absoluteString, "https://meet.google.com/abc-defg-hij")
        XCTAssertNil(CalendarService.joinLink(["https://notzoom.us.evil.com/x", "https://example.com"]))
        XCTAssertNil(CalendarService.joinLink(["https://evilzoom.us/x"]))
    }
    func testCalendarSteps() {
        let c = Calendar.current, now = c.date(from: DateComponents(year: 2026, month: 1, day: 31, hour: 10))!
        var s = CalendarState(); s.step(1, now: now)
        XCTAssertEqual(c.component(.day, from: s.date(now)), 1)
        s.step(-1, now: now); XCTAssertNil(s.anchor)
        s.mode = .month; s.step(1, now: now); XCTAssertEqual(c.component(.month, from: s.date(now)), 2)
        s.step(0, now: now); XCTAssertEqual(s.date(now), now)
        s.step(1, now: now); XCTAssertEqual(s.date(now.addingTimeInterval(7300)), now.addingTimeInterval(7300), "goes back to today by itself")
    }
    func testCountdown() {
        let now = Date.now
        func at(_ s: Double) -> String { var x = CalendarSnapshot(now: now); x.next = Ev(id: "", title: "", start: now.addingTimeInterval(s), end: now, allDay: false); return x.countdown.map { $0.value + " " + $0.unit }! }
        XCTAssertEqual(at(34 * 60), "34 min"); XCTAssertEqual(at(30), "1 min"); XCTAssertEqual(at(3 * 3600 + 300), "3:05 hours")
    }
    func testBatteryWarnings() {
        XCTAssertEqual([0.25, 0.2, 0.15, 0.1, 0.05].map { Sample.battery($0, .now).alert }, [0, 1, 1, 2, 2])
        XCTAssertEqual(Sample.battery(0.1, .now, .charging).alert, 0)
    }
    /// The Simulator has no Google account, so this makes test events in the Simulator's own calendar and reads them through the app's code.
    func testReadsRealCalendar() async throws {
        guard CalendarService.access == .yes else { return XCTFail("Calendar access was not granted to the Simulator") }
        let st = CalendarService.store
        XCTAssertNotNil(st.defaultCalendarForNewEvents)
        for (t, h, notes) in [("Design review with the whole product team and guests", 0.6, "https://meet.google.com/abc-defg-hij"), ("Lunch", 3.0, ""), ("Tomorrow's stand-up", 24.0, "")] {
            let e = EKEvent(eventStore: st); e.title = t; e.startDate = .now.addingTimeInterval(h * 3600); e.endDate = e.startDate.addingTimeInterval(1800); e.notes = notes; e.calendar = st.defaultCalendarForNewEvents
            try st.save(e, span: .thisEvent)
        }
        Store.calendarState = CalendarState()
        let s = CalendarService.snapshot()
        let n = try XCTUnwrap(s.next)
        XCTAssert(n.title.hasPrefix("Design review")); XCTAssertEqual(n.join?.host(), "meet.google.com"); XCTAssertNotNil(CalendarService.find(id: n.id, start: n.start))
    }
}
