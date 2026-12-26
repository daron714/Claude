import AppIntents
import SwiftUI
import WidgetKit

enum CardContent {
    case performance(PerfReading?, SpeedResult?)
    case battery(BatteryReading?, [BatteryReading])
    /// The message says what went wrong with the newest refresh, if anything.
    case weather(Weather?, String?)
    case stocks([Quote], String?)
    case calendar(CalendarSnapshot)

    var alert: Int { if case .battery(let r?, _) = self { return r.alert }; return 0 }
}

/// One widget's face, used by the widgets, the app and the tests alike.
struct WidgetCard: View {
    var look: Look, kind: Kind, size: CardSize, content: CardContent, now: Date = .now
    var accented = false
    var tag = ""

    static func pad(_ s: CardSize) -> CGFloat { s == .large ? 17 : 14 }

    var body: some View {
        GeometryReader { g in
            let name = "\(look.rawValue) \(kind.rawValue) \(size.rawValue) \(tag) \(Int(g.size.width))"
            let base: CGSize = size == .small ? .init(width: 158, height: 158) : size == .medium ? .init(width: 338, height: 158) : .init(width: 338, height: 354)
            let t = Theme(look: look, kind: kind, accented: accented, alert: content.alert, k: min(1.1, max(0.86, min(g.size.width / base.width, g.size.height / base.height))), tag: name)
            let inner = face.padding(Self.pad(size) * t.k)
            Group {
                if FitCheck.on { FitProbe(name: name, minScale: 1, vertical: true) { inner } } else { inner }
            }
            .frame(width: g.size.width, height: g.size.height)
            .overlay {
                // Part of the drawing, not the background, so it survives when iOS removes backgrounds.
                if look == .blueprint { ContainerRelativeShape().inset(by: 5).strokeBorder(t.ink.opacity(0.55), lineWidth: 0.7).allowsHitTesting(false) }
            }
            .environment(\.theme, t)
        }
    }

    @ViewBuilder private var face: some View {
        switch content {
        case .performance(let r?, let s): PerformanceFace(size: size, r: r, speed: s)
        case .performance: Notice(icon: "gauge.with.dots.needle.50percent", title: "No reading yet", hint: "Open app to update")
        case .battery(let r?, let log): BatteryFace(size: size, r: r, log: log)
        case .battery: Notice(icon: "battery.50percent", title: "No reading yet", hint: "Open app to update")
        case .weather(let w?, let problem): WeatherFace(size: size, w: w, problem: problem, now: now)
        case .weather(nil, let problem): Notice(icon: "location.slash", title: problem ?? "No weather yet", hint: problem == "Weather unavailable" ? "It will try again soon" : "Tap to set it up")
        case .stocks(let q, let problem):
            if q.isEmpty { Notice(icon: "chart.line.uptrend.xyaxis", title: problem ?? "No stocks", hint: problem == nil ? "Add some in the app" : "It will try again soon") }
            else { StocksFace(size: size, quotes: q, problem: problem) }
        case .calendar(let s):
            if s.access == .yes { CalendarFace(size: size, s: s) }
            else { Notice(icon: "calendar.badge.exclamationmark", title: s.access == .no ? "Calendar is off" : "Calendar not set up", hint: s.access == .no ? "Allow it in Settings" : "Tap to allow it") }
        }
    }
}

struct Notice: View {
    @Environment(\.theme) private var t
    var icon: String, title: String, hint: String
    var body: some View {
        VStack(spacing: 6) {
            Image(systemName: icon).font(.system(size: 26 * t.k, weight: .light)).foregroundStyle(t.mark)
            Lbl(title, 14, strong: true)
            Lbl(hint, 11.5, dim: true)
        }.frame(maxWidth: .infinity, maxHeight: .infinity)
    }
}

func pct(_ v: Double) -> String { "\(Int((v * 100).rounded()))%" }
func gb(_ b: Double) -> String { let g = b / 1e9; return g >= 100 || g == g.rounded() ? "\(Int(g.rounded()))" : g.formatted(.number.precision(.fractionLength(g < 10 ? 1 : 0))) }
func speedText(_ v: Double) -> String { v >= 10 ? "\(Int(v.rounded()))" : v.formatted(.number.precision(.fractionLength(1))) }

// MARK: Performance

struct PerformanceFace: View {
    @Environment(\.theme) private var t
    var size: CardSize, r: PerfReading, speed: SpeedResult?
    private var cpu: String { r.cpu.map(pct) ?? "–" }

    var body: some View {
        switch size {
        case .small:
            VStack(alignment: .leading, spacing: 0) {
                Lbl("Storage free", 12, dim: true)
                Num(gb(Double(r.free)), 40, unit: "GB").widgetAccentable()
                Spacer(minLength: 4)
                BarView(to: r.usedShare, height: 7)
                Spacer(minLength: 5)
                HStack { Lbl("Memory", 11.5, dim: true); Spacer(minLength: 2); Lbl(pct(r.memShare), 12, strong: true) }
                HStack { Lbl("Processor", 11.5, dim: true); Spacer(minLength: 2); Lbl(cpu, 12, strong: true) }
                Lbl(stamp(r.date), 10.5, dim: true).padding(.top, 2)
            }.frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .leading)
        case .medium:
            VStack(spacing: 0) {
                HStack(alignment: .center, spacing: 12) {
                    storage(42).frame(maxWidth: .infinity, alignment: .leading)
                    if t.prefersBars {
                        VStack(spacing: 9) { bar("Memory", r.memShare, pct(r.memShare)); bar("Processor", r.cpu ?? 0, cpu) }.frame(width: 136 * t.k)
                    } else {
                        HStack(spacing: 12) { dial("Memory", r.memShare, pct(r.memShare), 66); dial("Processor", r.cpu ?? 0, cpu, 66) }
                    }
                }.frame(maxHeight: .infinity)
                Rule().padding(.vertical, 3)
                HStack(spacing: 6) {
                    if let s = speed {
                        Lbl("↓ \(speedText(s.down))  ↑ \(speedText(s.up)) Mbps  \(Int(s.delay.rounded())) ms", 12)
                    } else { Lbl("No speed test yet", 12, dim: true) }
                    Spacer(minLength: 0)
                }
                HStack { Lbl("Heat: \(r.heat.lowercased())", 11, dim: true); Spacer(minLength: 4); Lbl(stamp(r.date), 11, dim: true) }
            }
        case .large:
            VStack(alignment: .leading, spacing: 0) {
                HStack(alignment: .top) { storage(48, total: false); Spacer(); VStack(alignment: .trailing, spacing: 1) { Lbl("Heat", 12, dim: true); Lbl(r.heat, 17, strong: true) } }
                BarView(to: r.usedShare, height: 10).padding(.top, 8)
                Lbl("\(pct(r.usedShare)) used of \(gb(Double(r.total))) GB", 11.5, dim: true).padding(.top, 3)
                Spacer(minLength: 6); Rule(); Spacer(minLength: 6)
                if t.prefersBars {
                    VStack(spacing: 12) { bar("Memory (est.)", r.memShare, pct(r.memShare), 9); bar("Processor", r.cpu ?? 0, cpu, 9) }
                } else {
                    HStack(spacing: 14) {
                        dial("Memory (est.)", r.memShare, pct(r.memShare), 80).frame(maxWidth: .infinity)
                        dial("Processor", r.cpu ?? 0, cpu, 80).frame(maxWidth: .infinity)
                    }
                }
                Spacer(minLength: 6); Rule(); Spacer(minLength: 6)
                if let s = speed {
                    HStack(alignment: .top, spacing: 8) {
                        fact("Down", speedText(s.down), "Mbps"); fact("Up", speedText(s.up), "Mbps"); fact("Delay", "\(Int(s.delay.rounded()))", "ms")
                    }
                } else { Lbl("No speed test yet. Run one in the app.", 13, dim: true) }
                Spacer(minLength: 4)
                HStack { if let s = speed { Lbl(stamp(s.date, "Speed"), 11, dim: true) }; Spacer(minLength: 4); Lbl(stamp(r.date), 11, dim: true) }
            }
        }
    }
    private func storage(_ s: CGFloat, total: Bool = true) -> some View {
        VStack(alignment: .leading, spacing: 2) {
            Lbl("Storage free", 12, dim: true)
            Num(gb(Double(r.free)), s, unit: "GB").widgetAccentable()
            if total { Lbl("of \(gb(Double(r.total))) GB", 12, dim: true) }
        }
    }
    private func dial(_ n: String, _ v: Double, _ s: String, _ d: CGFloat) -> some View {
        VStack(spacing: 3) { GaugeView(value: v, size: d * t.k, text: s); Lbl(n, 11, dim: true) }
    }
    private func bar(_ n: String, _ v: Double, _ s: String, _ h: CGFloat = 7) -> some View {
        VStack(spacing: 4) { HStack { Lbl(n, 12, dim: true); Spacer(minLength: 2); Lbl(s, 13, strong: true) }; BarView(to: v, height: h) }
    }
    private func fact(_ n: String, _ v: String, _ u: String) -> some View {
        VStack(alignment: .leading, spacing: 2) { Lbl(n, 11.5, dim: true); Num(v, 24); Lbl(u, 11, dim: true) }.frame(maxWidth: .infinity, alignment: .leading)
    }
}

// MARK: Battery

struct BatteryFace: View {
    @Environment(\.theme) private var t
    var size: CardSize, r: BatteryReading, log: [BatteryReading]
    private var level: String { "\(Int((r.level * 100).rounded()))" }
    private var headline: String { r.alert == 2 ? "Very low" : r.alert == 1 ? "Low" : r.stateText }

    var body: some View {
        switch size {
        case .small:
            VStack(alignment: .leading, spacing: 0) {
                HStack(alignment: .top) {
                    Num(level, 50, unit: "%", color: hue).widgetAccentable()
                    Spacer(minLength: 0)
                    symbol(15)
                }
                Spacer(minLength: 4)
                BarView(to: r.level, height: 10)
                Spacer(minLength: 6)
                Lbl(headline, 14, strong: true, color: hue)
                Lbl(r.lowPower ? "Low Power on" : "Low Power off", 11.5, dim: true)
                Lbl(stamp(r.date, "Read"), 10.5, dim: true).padding(.top, 1)
            }.frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .leading)
        case .medium:
            HStack(spacing: 20) {
                if t.prefersBars { side.frame(maxWidth: .infinity, alignment: .leading) } else {
                    GaugeView(value: r.level, size: 116 * t.k, text: t.look == .daylight ? "" : level + "%", zones: true)
                    side.frame(maxWidth: .infinity, alignment: .leading)
                }
            }.frame(maxHeight: .infinity)
        case .large:
            VStack(spacing: 0) {
                HStack(spacing: 18) {
                    GaugeView(value: r.level, size: 142 * t.k, text: t.look == .daylight ? "" : level + "%", zones: true)
                    VStack(alignment: .leading, spacing: 4) {
                        if t.look == .daylight { Num(level, 54, unit: "%") }
                        symbol(20)
                        Lbl(headline, 17, strong: true, color: hue)
                        if r.alert > 0 { Lbl(r.stateText, 13) }
                        Lbl(r.lowPower ? "Low Power on" : "Low Power off", 13, dim: true)
                    }.frame(maxWidth: .infinity, alignment: .leading)
                }
                Spacer(minLength: 8); Rule(); Spacer(minLength: 8)
                HStack { Lbl("Saved readings, last 24 hours", 12, dim: true); Spacer(minLength: 0) }
                if log.count > 2 { Spark(values: log.map(\.level), color: t.fill).frame(height: 78 * t.k).padding(.top, 6) }
                else { Lbl("The chart fills in as readings are saved", 12.5, dim: true).frame(maxWidth: .infinity, minHeight: 78 * t.k) }
                Spacer(minLength: 6)
                HStack { Lbl(stamp(r.date, "Read"), 11, dim: true); Spacer(minLength: 4); Lbl("In steps of about 5%", 11, dim: true) }
            }
        }
    }
    private var hue: Color? { r.alert == 0 ? nil : t.fill }
    private func symbol(_ s: CGFloat) -> some View {
        Image(systemName: r.state == .charging || r.state == .full ? "bolt.fill" : r.alert > 0 ? "exclamationmark.triangle.fill" : r.lowPower ? "leaf.fill" : "battery.100percent")
            .font(.system(size: s * t.k)).foregroundStyle(hue ?? t.mark).accessibilityHidden(true)
    }
    private var side: some View {
        VStack(alignment: .leading, spacing: 3) {
            if t.look == .daylight || t.prefersBars {
                HStack(alignment: .center, spacing: 14) {
                    Num(level, 56, unit: "%", color: hue).widgetAccentable()
                    if t.prefersBars { facts }
                }
            }
            if t.prefersBars { BarView(to: r.level, height: 14).padding(.top, 8) } else { facts }
        }
    }
    private var facts: some View {
        VStack(alignment: .leading, spacing: 3) {
            HStack(spacing: 5) { if r.alert > 0 || r.state != .unplugged { symbol(13) }; Lbl(headline, 16, strong: true, color: hue) }
            Lbl(r.lowPower ? "Low Power on" : "Low Power off", 12.5)
            Lbl(stamp(r.date, "Read"), 11.5, dim: true)
        }
    }
}

// MARK: Weather

struct WeatherFace: View {
    @Environment(\.theme) private var t
    var size: CardSize, w: Weather, problem: String?, now: Date
    private func deg(_ v: Double) -> String { "\(Int(v.rounded()))°" }
    private var today: Weather.Day? { w.daysAhead(from: now).first }
    private var about: (text: String, symbol: String) { Weather.about(w.code, day: w.isDay) }
    private var time: String { (problem == nil ? "" : "Offline, ") + stamp(w.date, problem == nil ? "Updated" : "") }

    private func points(_ n: Int) -> [HourPoint] {
        w.next(n, from: now).enumerated().map { HourPoint(id: $0, label: $0 == 0 ? "Now" : w.hourLabel($1.date), symbol: Weather.about($1.code, day: $1.day).symbol, temp: $0 == 0 && abs(now.timeIntervalSince(w.date)) < 3600 ? w.temp : $1.temp) }
    }

    var body: some View {
        switch size {
        case .small:
            VStack(alignment: .leading, spacing: 1) {
                HStack(alignment: .top) {
                    Num(deg(w.temp), 40).widgetAccentable()
                    Spacer(minLength: 0)
                    icon(20)
                }
                Spacer(minLength: 2)
                Lbl(about.text, 14, strong: true)
                Lbl("Feels \(deg(w.feels))", 12, dim: true)
                if let d = today { Lbl("H \(deg(d.hi))  L \(deg(d.lo))", 12, dim: true) }
                Lbl(w.place, 11, dim: true, mayCut: true)
                Lbl(time, 10.5, dim: true)
            }.frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .leading)
        case .medium:
            VStack(spacing: 5) { header(42); HourStrip(hours: points(7)) }
        case .large:
            VStack(spacing: 0) {
                header(46)
                HourStrip(hours: points(8)).frame(height: 70 * t.k).padding(.top, 5)
                Spacer(minLength: 3); Rule(); Spacer(minLength: 3)
                days
                Spacer(minLength: 3); Rule(); Spacer(minLength: 3)
                facts
            }
        }
    }
    private func icon(_ s: CGFloat) -> some View {
        Image(systemName: about.symbol).font(.system(size: s * t.k, weight: t.look == .colorBlock ? .heavy : .light)).foregroundStyle(t.mark).accessibilityHidden(true)
    }
    private func header(_ s: CGFloat) -> some View {
        HStack(alignment: .center, spacing: 8) {
            Num(deg(w.temp), s).widgetAccentable().layoutPriority(2)
            VStack(alignment: .leading, spacing: 1) {
                Lbl(about.text, 15, strong: true)
                Lbl("Feels \(deg(w.feels))" + (today.map { "  H \(deg($0.hi))  L \(deg($0.lo))" } ?? ""), 12, dim: true)
            }.layoutPriority(1)
            Spacer(minLength: 0)
            VStack(alignment: .trailing, spacing: 1) {
                Lbl(w.place, 11, dim: true, mayCut: true)
                Lbl(problem == nil ? stamp(w.date, "") : "Offline", 11, dim: true, color: problem == nil ? nil : t.warn)
                if problem != nil { Lbl(stamp(w.date, ""), 11, dim: true) }
            }.frame(minWidth: 44 * t.k, maxWidth: 80 * t.k, alignment: .trailing)
        }
    }
    private var days: some View {
        let list = Array(w.daysAhead(from: now).prefix(7))
        let lo = list.map(\.lo).min() ?? 0, span = max(1, (list.map(\.hi).max() ?? 1) - lo)
        return VStack(spacing: 0) {
            ForEach(Array(list.enumerated()), id: \.offset) { i, d in
                HStack(spacing: 7) {
                    Lbl(i == 0 ? "Today" : w.weekday(d.date), 12.5, strong: i == 0).frame(width: 46 * t.k, alignment: .leading)
                    Image(systemName: Weather.about(d.code).symbol).font(.system(size: 11.5 * t.k)).foregroundStyle(t.ink).frame(width: 20 * t.k)
                        .accessibilityLabel(Weather.about(d.code).text)
                    Lbl(d.rain >= 10 ? "\(Int(d.rain))%" : "", 11, dim: true).frame(width: 34 * t.k, alignment: .trailing)
                    Lbl(deg(d.lo), 12.5, dim: true).frame(width: 32 * t.k, alignment: .trailing)
                    BarView(from: (d.lo - lo) / span, to: (d.hi - lo) / span, height: 7)
                    Lbl(deg(d.hi), 12.5, strong: true).frame(width: 32 * t.k, alignment: .leading)
                }.frame(maxHeight: .infinity)
            }
        }
    }
    private var facts: some View {
        let d = today
        let items = [("Wind", "\(Int(w.wind.rounded())) \(w.fahrenheit ? "mph" : "km/h")"), ("Humidity", "\(Int(w.humidity))%"), ("UV index", "\(Int(w.uv.rounded()))"),
                     ("Air quality", w.aqi.map { "\(Int($0))" } ?? "–"), ("Sunrise", d.map { w.clock($0.sunrise) } ?? "–"), ("Sunset", d.map { w.clock($0.sunset) } ?? "–")]
        return Grid(horizontalSpacing: 8, verticalSpacing: 3) {
            ForEach(0..<2, id: \.self) { row in
                GridRow {
                    ForEach(0..<3, id: \.self) { col in
                        let i = items[row * 3 + col]
                        VStack(alignment: .leading, spacing: 0) { Lbl(i.0, 10.5, dim: true); Lbl(i.1, 13, strong: true) }.frame(maxWidth: .infinity, alignment: .leading)
                    }
                }
            }
        }
    }
}

// MARK: Stocks

struct StocksFace: View {
    @Environment(\.theme) private var t
    var size: CardSize, quotes: [Quote], problem: String?
    private func hue(_ q: Quote) -> Color { q.up ? t.good : t.bad }
    private func change(_ q: Quote) -> String { (q.up ? "▲ " : "▼ ") + q.changeText.dropFirst() }
    private var latest: Date { quotes.map(\.date).max() ?? .now }

    var body: some View {
        switch size {
        case .small:
            let q = quotes[0]
            VStack(alignment: .leading, spacing: 1) {
                Lbl(q.short, 12.5, strong: true, mayCut: true)
                Num(q.priceText, 27).widgetAccentable()
                Lbl(change(q), 13, strong: true, color: hue(q))
                Spark(values: q.day, color: hue(q)).frame(minHeight: 14)
                ForEach(quotes.dropFirst().prefix(1)) { r in
                    HStack(spacing: 4) { Lbl(r.short, 11.5, dim: true, mayCut: true); Spacer(minLength: 2); Lbl(change(r), 11.5, color: hue(r)).layoutPriority(1) }
                }
                Lbl(problem == nil ? stamp(latest, "As of") : "Offline, " + stamp(latest, ""), 10, dim: true)
            }.frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .leading)
        case .medium:
            VStack(spacing: 3) {
                let list = Array(quotes.prefix(6))
                Grid(horizontalSpacing: 18, verticalSpacing: 0) {
                    ForEach(0..<3, id: \.self) { row in
                        GridRow {
                            ForEach(0..<2, id: \.self) { col in
                                if row * 2 + col < list.count { cell(list[row * 2 + col]) } else { Color.clear }
                            }
                        }.frame(maxHeight: .infinity)
                    }
                }
                footer
            }
        case .large:
            let list = Array(quotes.prefix(8))
            VStack(spacing: 3) {
                ForEach(list) { q in
                    HStack(spacing: 10) {
                        VStack(alignment: .leading, spacing: 0) {
                            Lbl(q.short, 14, strong: true, mayCut: true)
                            if q.short == q.symbol { Lbl(q.name, 10.5, dim: true, mayCut: true) }
                        }.frame(width: 96 * t.k, alignment: .leading)
                        Spark(values: q.day, color: hue(q)).frame(maxHeight: 26)
                        VStack(alignment: .trailing, spacing: 1) {
                            Num(q.priceText, 15)
                            Lbl(change(q), 12, color: hue(q))
                        }.frame(width: 88 * t.k, alignment: .trailing)
                    }.frame(maxHeight: 48 * t.k)
                }
                Spacer(minLength: 0)
                footer
            }
        }
    }
    private func cell(_ q: Quote) -> some View {
        VStack(spacing: 1) {
            HStack(spacing: 4) { Lbl(q.short, 12, strong: true, mayCut: true); Spacer(minLength: 2); Lbl(change(q), 11.5, color: hue(q)).layoutPriority(1) }
            HStack(spacing: 8) { Num(q.priceText, 14).layoutPriority(1); Spark(values: q.day, color: hue(q)).frame(height: 15) }
        }
    }
    private var footer: some View {
        HStack {
            Lbl(quotes.count > (size == .medium ? 6 : 8) ? "May be delayed, more in app" : "May be delayed", 10.5, dim: true)
            Spacer(minLength: 4)
            Lbl(problem == nil ? stamp(latest, "As of") : "Offline, " + stamp(latest, ""), 10.5, dim: true, color: problem == nil ? nil : t.warn)
        }
    }
}

// MARK: Calendar

struct CalendarFace: View {
    @Environment(\.theme) private var t
    var size: CardSize, s: CalendarSnapshot
    private var cal: Calendar { .current }
    private var day: Date { s.state.date(s.now) }
    private var isToday: Bool { cal.isDate(day, inSameDayAs: s.now) }

    var body: some View {
        switch size {
        case .small:
            VStack(spacing: 4) {
                modes(short: true)
                VStack(alignment: .leading, spacing: 0) { smallMiddle }.frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .leading)
                arrows
            }
        case .medium:
            VStack(spacing: 7) {
                HStack(spacing: 5) { arrows.frame(width: 126 * t.k); Spacer(minLength: 4); modes(short: false).frame(width: 162 * t.k) }
                switch s.state.mode {
                case .day:
                    HStack(alignment: .top, spacing: 12) {
                        countdown(38).frame(width: 80 * t.k, alignment: .leading)
                        VStack(alignment: .leading, spacing: 2) { Lbl(s.state.title(s.now), 11.5, dim: true); list(eventsToShow, max: 3) }.frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
                    }.frame(maxHeight: .infinity)
                case .week: week(titles: false)
                case .month:
                    HStack(alignment: .top, spacing: 12) {
                        month(big: false).frame(width: 156 * t.k)
                        VStack(alignment: .leading, spacing: 2) {
                            Lbl(s.state.title(s.now), 12.5, strong: true)
                            Lbl(count(s.events.count), 11.5, dim: true)
                            nextLine
                        }.frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
                    }.frame(maxHeight: .infinity)
                }
            }
        case .large:
            VStack(spacing: 7) {
                HStack(spacing: 5) { arrows.frame(width: 126 * t.k); Spacer(minLength: 4); modes(short: false).frame(width: 162 * t.k) }
                switch s.state.mode {
                case .day:
                    HStack(alignment: .bottom) { countdown(50); Spacer(minLength: 8); Lbl(s.state.title(s.now), 14, strong: true) }
                    Rule()
                    list(eventsToShow, max: 5, two: true).frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
                case .week:
                    HStack { Lbl(s.state.title(s.now), 14, strong: true); Spacer(minLength: 4); Lbl(count(s.events.count), 12, dim: true) }
                    week(titles: false).frame(height: 78 * t.k)
                    Rule()
                    list(s.events.filter { $0.end > s.now || !isThisSpan }, max: 7, days: true, two: false).frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
                case .month:
                    HStack { Lbl(s.state.title(s.now), 14, strong: true); Spacer(minLength: 4); Lbl(count(s.events.count), 12, dim: true) }
                    month(big: true)
                    Rule()
                    nextLine.frame(maxWidth: .infinity, alignment: .leading)
                }
            }
        }
    }

    private var isThisSpan: Bool { s.state.span(s.now).contains(s.now) }
    /// Today hides what is already over, unless that leaves nothing.
    private var eventsToShow: [Ev] {
        let all = s.events(on: day)
        let left = all.filter { $0.end > s.now }
        return isToday ? left : all
    }
    private func count(_ n: Int) -> String { n == 0 ? "No events" : n == 1 ? "1 event" : "\(n) events" }

    // Buttons
    private func modes(short: Bool) -> some View {
        HStack(spacing: 5) {
            ForEach(CalendarState.Mode.allCases, id: \.self) { m in
                Button(intent: CalendarModeIntent(m)) { Chip(label: short ? String(m.name.prefix(1)) : m.name, on: s.state.mode == m).accessibilityLabel(m.name) }.buttonStyle(.plain)
            }
        }
    }
    private var arrows: some View {
        HStack(spacing: 5) {
            Button(intent: CalendarStepIntent(-1)) { Chip(label: "Back", symbol: "chevron.left") }.buttonStyle(.plain).frame(width: 32 * t.k)
            Button(intent: CalendarStepIntent(0)) { Chip(label: "Today") }.buttonStyle(.plain)
            Button(intent: CalendarStepIntent(1)) { Chip(label: "Forward", symbol: "chevron.right") }.buttonStyle(.plain).frame(width: 32 * t.k)
        }
    }

    @ViewBuilder private var smallMiddle: some View {
        switch s.state.mode {
        case .day:
            if isToday, let c = s.countdown, let n = s.next {
                Num(c.value, 27, unit: c.unit).widgetAccentable()
                Lbl(n.title, 12, strong: true, mayCut: true)
            } else {
                Lbl(isToday ? "Today" : s.state.title(s.now), 14, strong: true)
                Lbl(isToday ? "Nothing coming up" : eventsToShow.first?.title ?? "No events", 12, dim: true, mayCut: true)
            }
        case .week, .month:
            Num("\(s.events.count)", 27, unit: s.events.count == 1 ? "event" : "events").widgetAccentable()
            Lbl(s.state.title(s.now), 12, dim: true)
        }
    }

    @ViewBuilder private func countdown(_ size: CGFloat) -> some View {
        VStack(alignment: .leading, spacing: 1) {
            if let c = s.countdown, self.size == .large { Lbl("Next in", 11.5, dim: true); Num(c.value, c.value.count > 4 ? size * 0.8 : size, unit: c.unit).widgetAccentable() }
            else if let c = s.countdown { Lbl("Next in", 11.5, dim: true); Num(c.value, c.value.count > 4 ? size * 0.72 : c.value.count > 2 ? size * 0.82 : size).widgetAccentable(); Lbl(c.unit, 12, dim: true) }
            else { Lbl("All clear", 15, strong: true); Lbl("for 2 weeks", 12, dim: true) }
        }
    }
    @ViewBuilder private var nextLine: some View {
        if let n = s.next, let c = s.countdown {
            Link(destination: n.url) {
                VStack(alignment: .leading, spacing: 1) {
                    Lbl("Next in \(c.value) \(c.unit)", 11.5, dim: true)
                    Lbl(n.title, 13, strong: true, mayCut: true)
                }
            }
        } else { Lbl("Nothing coming up", 12, dim: true) }
    }

    @ViewBuilder private func list(_ e: [Ev], max n: Int, days: Bool = false, two: Bool = false) -> some View {
        if e.isEmpty {
            Lbl(isToday && s.state.mode == .day && !s.events.isEmpty ? "Nothing more today" : "No events", 14, strong: true).padding(.top, 6)
        } else {
            let shown = e.count > n ? n - (two ? 1 : 0) : n
            VStack(alignment: .leading, spacing: two ? 7 : 4) {
                ForEach(Array(e.prefix(shown).enumerated()), id: \.offset) { _, x in
                    Link(destination: x.url) {
                        HStack(alignment: .firstTextBaseline, spacing: 8) {
                            Lbl(days ? x.start.formatted(.dateTime.weekday(.abbreviated)) + " " + when(x, short: true) : when(x), 12, dim: true)
                                .frame(width: (days ? 96 : 60) * t.k, alignment: .leading)
                            VStack(alignment: .leading, spacing: 0) {
                                Lbl(x.title, 13, strong: true, mayCut: true)
                                if two { Lbl(x.allDay ? (x.place.isEmpty ? "All day" : x.place) : "Until " + clock(x.end) + (x.join != nil ? ", video call" : x.place.isEmpty ? "" : ", " + x.place), 11, dim: true, mayCut: true) }
                            }
                            Spacer(minLength: 0)
                        }.contentShape(Rectangle())
                    }
                }
                if e.count > shown && two { Lbl("\(e.count - shown) more", 12, dim: true) }
            }
        }
    }
    private func clock(_ d: Date) -> String { d.formatted(date: .omitted, time: .shortened).replacingOccurrences(of: "\u{202F}", with: " ") }
    private func when(_ e: Ev, short: Bool = false) -> String { e.allDay ? "All day" : clock(e.start) }

    private func week(titles: Bool) -> some View {
        let start = s.state.span(s.now).start
        return HStack(spacing: 5) {
            ForEach(0..<7, id: \.self) { i in
                let d = cal.date(byAdding: .day, value: i, to: start)!, n = s.events(on: d).count, now = cal.isDate(d, inSameDayAs: s.now)
                Button(intent: CalendarGoIntent(d)) {
                    VStack(spacing: 2) {
                        Lbl(String(d.formatted(.dateTime.weekday(.abbreviated)).prefix(2)), 11, dim: true)
                        Num("\(cal.component(.day, from: d))", 17)
                        marks(n, 5)
                        Lbl(n == 0 ? " " : "\(n)", 10.5, dim: true)
                    }
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                    .background { if now { cellShape.stroke(t.accent, lineWidth: 1.4) } }
                    .contentShape(Rectangle())
                }.buttonStyle(.plain).accessibilityLabel("\(d.formatted(.dateTime.weekday(.wide).day())), \(count(n))")
            }
        }
    }
    private var cellShape: AnyShape {
        switch t.look {
        case .phosphor, .blueprint: AnyShape(Rectangle())
        case .departures: AnyShape(RoundedRectangle(cornerRadius: 4))
        case .colorBlock: AnyShape(RoundedRectangle(cornerRadius: 14))
        default: AnyShape(RoundedRectangle(cornerRadius: 9))
        }
    }
    private func marks(_ n: Int, _ d: CGFloat) -> some View {
        HStack(spacing: d * 0.4) {
            ForEach(0..<max(1, min(3, n)), id: \.self) { _ in
                Group { if t.look == .phosphor || t.look == .blueprint { Rectangle() } else { Circle() } }.foregroundStyle(n == 0 ? .clear : t.accent).frame(width: d, height: d)
            }
        }
    }
    private func month(big: Bool) -> some View {
        let first = s.state.span(s.now).start
        let lead = (cal.component(.weekday, from: first) - cal.firstWeekday + 7) % 7
        let n = cal.range(of: .day, in: .month, for: first)!.count
        let rows = (lead + n + 6) / 7
        let busy = Set(s.events.flatMap { e -> [Int] in
            var out: [Int] = [], d = max(e.start, first)
            while d < e.end || d == e.start { if cal.isDate(d, equalTo: first, toGranularity: .month) { out.append(cal.component(.day, from: d)) }; d = cal.startOfDay(for: cal.date(byAdding: .day, value: 1, to: d)!); if out.count > 31 { break } }
            return out
        })
        let letters = (0..<7).map { cal.veryShortWeekdaySymbols[(cal.firstWeekday - 1 + $0) % 7] }
        return VStack(spacing: 0) {
            HStack(spacing: 0) { ForEach(0..<7, id: \.self) { Lbl(letters[$0], big ? 11.5 : 9.5, dim: true).frame(maxWidth: .infinity) } }
            ForEach(0..<rows, id: \.self) { r in
                HStack(spacing: 0) {
                    ForEach(0..<7, id: \.self) { c in
                        let d = r * 7 + c - lead + 1
                        if d < 1 || d > n { Color.clear.frame(maxWidth: .infinity) } else {
                            let date = cal.date(byAdding: .day, value: d - 1, to: first)!, now = cal.isDate(date, inSameDayAs: s.now)
                            let cell = VStack(spacing: big ? 2 : 0) {
                                Text("\(d)").font(t.text(big ? 14 : 10.5, strong: now || busy.contains(d))).foregroundStyle(busy.contains(d) || now ? t.ink : t.dim).fixedSize()
                                if big { marks(busy.contains(d) ? 1 : 0, 4) }
                            }
                            .frame(maxWidth: .infinity, maxHeight: .infinity)
                            .background { if now { cellShape.stroke(t.accent, lineWidth: 1.3).padding(.horizontal, big ? 5 : 1) } }
                            .overlay(alignment: .bottom) { if !big && busy.contains(d) { Rectangle().fill(t.accent).frame(width: 9, height: 1.2) } }
                            .contentShape(Rectangle())
                            if big {
                                Button(intent: CalendarGoIntent(date)) { cell }.buttonStyle(.plain)
                            } else { cell }
                        }
                    }
                }.frame(maxHeight: .infinity)
            }
        }
    }
}
