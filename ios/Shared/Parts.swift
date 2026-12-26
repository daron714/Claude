import SwiftUI
import WidgetKit

// MARK: Drawing helpers

struct Draw: Shape {
    let make: @Sendable (CGRect) -> Path
    init(_ make: @escaping @Sendable (CGRect) -> Path) { self.make = make }
    func path(in rect: CGRect) -> Path { make(rect) }
}

func point(_ c: CGPoint, _ r: CGFloat, _ degrees: Double) -> CGPoint {
    CGPoint(x: c.x + r * cos(degrees * .pi / 180), y: c.y + r * sin(degrees * .pi / 180))
}

/// Diagonal drafting lines. Clip it to a shape.
struct Hatch: View {
    var color: Color
    var gap: CGFloat = 4
    var body: some View {
        let gap = gap
        Draw { r in
            var p = Path()
            var x = -r.height
            while x < r.width { p.move(to: CGPoint(x: x, y: r.maxY)); p.addLine(to: CGPoint(x: x + r.height, y: r.minY)); x += gap }
            return p
        }.stroke(color, lineWidth: 0.9)
    }
}

/// Used by the tests only: notes every text that does not fit and every card that is too tall.
enum FitCheck {
    nonisolated(unsafe) static var on = false
    /// Layout tries several sizes, so something only counts as cut if it never got enough room.
    nonisolated(unsafe) static var bad: [String: String] = [:]
    nonisolated(unsafe) static var good: Set<String> = []
    static var faults: [String] { bad.filter { !good.contains($0.key) }.map(\.value).sorted() }
    static func note(_ key: String, need: CGFloat, has: CGFloat) {
        if need <= has + 1 { good.insert(key) } else if has > 0 { bad[key] = "\(key): needs \(Int(need)) pt, has \(Int(has))" }
    }
}
struct FitProbe: Layout {
    var name: String
    var minScale: CGFloat
    var vertical = false
    func sizeThatFits(proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) -> CGSize {
        subviews[0].sizeThatFits(proposal)
    }
    func placeSubviews(in b: CGRect, proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) {
        if vertical {
            let need = subviews[0].sizeThatFits(ProposedViewSize(width: b.width, height: nil)).height
            FitCheck.note(name + " height", need: need, has: b.height)
        } else {
            let need = subviews[0].sizeThatFits(.unspecified).width * minScale
            FitCheck.note(name, need: need, has: b.width)
        }
        subviews[0].place(at: b.origin, proposal: ProposedViewSize(b.size))
    }
}

// MARK: Lettering

/// Themed one-line text. `mayCut` marks names that can be longer than any widget.
struct Lbl: View {
    @Environment(\.theme) private var t
    var s: String, size: CGFloat, dim = false, strong = false, color: Color? = nil, mayCut = false
    init(_ s: String, _ size: CGFloat = 12, dim: Bool = false, strong: Bool = false, color: Color? = nil, mayCut: Bool = false) {
        self.s = s; self.size = size; self.dim = dim; self.strong = strong; self.color = color; self.mayCut = mayCut
    }
    var body: some View {
        let text = Text(s).font(t.text(size, strong: strong)).foregroundStyle(color ?? (dim ? t.dim : t.ink))
            .lineLimit(1).minimumScaleFactor(mayCut ? 1 : 0.75).truncationMode(.tail).fixedSize(horizontal: false, vertical: true)
        if FitCheck.on && !mayCut { FitProbe(name: t.tag + " '" + s + "'", minScale: 0.75) { text } } else { text }
    }
}

/// A headline number: split-flap tiles in Departures, glowing in Neon, plain type elsewhere.
struct Num: View {
    @Environment(\.theme) private var t
    var s: String, size: CGFloat, unit: String? = nil, color: Color? = nil
    init(_ s: String, _ size: CGFloat, unit: String? = nil, color: Color? = nil) {
        self.s = s; self.size = size; self.unit = unit; self.color = color
    }
    var body: some View {
        HStack(alignment: .lastTextBaseline, spacing: size * 0.09) {
            digits
            if let unit { Text(unit).font(t.text(max(11, size * 0.36), strong: ![.daylight, .glass, .blueprint].contains(t.look))).foregroundStyle(color ?? t.ink).lineLimit(1).fixedSize() }
        }
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(s + (unit.map { " " + $0 } ?? ""))
    }
    @ViewBuilder private var digits: some View {
        if t.look == .departures {
            HStack(spacing: size > 25 ? 2 : 1.2) {
                ForEach(Array(s.enumerated()), id: \.offset) { _, c in Flap(c: String(c), size: size, color: color ?? t.ink) }
            }
        } else {
            let text = Text(s).font(t.num(size)).monospacedDigit().foregroundStyle(color ?? t.ink)
                .lineLimit(1).minimumScaleFactor(0.6).fixedSize(horizontal: false, vertical: true)
                .shadow(color: t.look == .neon && !t.accented && size > 20 ? t.accent.opacity(0.75) : .clear, radius: size * 0.14)
            if FitCheck.on { FitProbe(name: t.tag + " '" + s + "'", minScale: 0.6) { text } } else { text }
        }
    }
}

struct Flap: View {
    @Environment(\.theme) private var t
    var c: String, size: CGFloat, color: Color
    var body: some View {
        let s = size * t.k
        let narrow = c == "," || c == "." || c == ":" || c == "−"
        ZStack {
            RoundedRectangle(cornerRadius: s * 0.09).fill(t.tile)
            Text(c).font(t.num(size)).foregroundStyle(color).fixedSize()
            Rectangle().fill(t.accented ? Color.black.opacity(0.5) : t.paper).frame(height: max(0.7, s * 0.026))
        }
        .frame(width: s * (narrow ? 0.36 : 0.6), height: s * 1.12)
        .alignmentGuide(.lastTextBaseline) { $0.height * 0.8 }
    }
}

/// "Updated 9:41 AM", with the weekday once the reading is from another day.
func stamp(_ d: Date, _ word: String = "Updated") -> String {
    let time = d.formatted(date: .omitted, time: .shortened)
    let day = Calendar.current.isDateInToday(d) || FitCheck.on ? "" : d.formatted(.dateTime.weekday(.abbreviated)) + " "
    return [word, day + time].filter { !$0.isEmpty }.joined(separator: " ")
}

// MARK: Gauge

/// A round gauge, 0...1, drawn in the look's own way. `text` sits where that gauge leaves room for it.
struct GaugeView: View {
    @Environment(\.theme) private var t
    var value: Double, size: CGFloat, text: String
    /// Marks the 20% and 10% zones on the battery dial.
    var zones = false
    private var v: Double { min(1, max(0, value)) }

    var body: some View {
        gauge.frame(width: size, height: size)
            .accessibilityElement(children: .ignore).accessibilityLabel(text)
    }

    @ViewBuilder private var gauge: some View {
        let v = v, size = size
        switch t.look {
        case .neon:
            let w = size * 0.085
            ZStack {
                Circle().stroke(t.track, lineWidth: w)
                Circle().trim(from: 0, to: v)
                    .stroke(AngularGradient(colors: t.alert > 0 ? [t.fill, t.fill] : [t.accent2, t.accent], center: .center,
                                            startAngle: .zero, endAngle: .degrees(max(1, 360 * v))),
                            style: StrokeStyle(lineWidth: w, lineCap: .round))
                    .rotationEffect(.degrees(-90))
                    .shadow(color: t.accented ? .clear : t.fill.opacity(0.8), radius: size * 0.06)
                    .widgetAccentable()
                Num(text, size * 0.27).padding(.horizontal, size * 0.14)
            }.padding(w / 2)
        case .daylight:
            ZStack {
                ticks(0.0...1.0, major: false).stroke(t.ink, lineWidth: 0.6)
                ticks(0.0...1.0, major: true).stroke(t.ink, lineWidth: 1.3)
                if zones {
                    ticks(0.1...0.2, major: false).stroke(t.warn, lineWidth: 1.4)
                    ticks(0.0...0.1, major: false).stroke(t.crit, lineWidth: 1.6)
                }
                Draw { r in
                    let c = CGPoint(x: r.midX, y: r.midY), a = 135 + 270 * v
                    var p = Path()
                    p.move(to: point(c, -r.width * 0.09, a)); p.addLine(to: point(c, r.width * 0.36, a))
                    return p
                }.stroke(t.accent, style: StrokeStyle(lineWidth: max(1.5, size * 0.016), lineCap: .round)).widgetAccentable()
                Circle().fill(t.accent).frame(width: size * 0.075)
                Lbl(text, max(11.5, size * 0.12)).offset(y: size * 0.4)
            }
        case .phosphor:
            VStack(spacing: size * 0.07) {
                VStack(spacing: size * 0.035) {
                    ForEach(0..<5, id: \.self) { row in
                        HStack(spacing: size * 0.035) {
                            ForEach(0..<8, id: \.self) { col in
                                Rectangle().fill(Double((4 - row) * 8 + col) < (v * 40).rounded() ? t.fill : t.track)
                            }
                        }
                    }
                }.widgetAccentable()
                Num(text, size * 0.24).frame(height: size * 0.24)
            }
        case .colorBlock:
            let w = size * 0.2
            ZStack {
                Circle().stroke(t.track, lineWidth: w)
                Circle().trim(from: 0, to: v).stroke(t.fill, style: StrokeStyle(lineWidth: w, lineCap: .round))
                    .rotationEffect(.degrees(-90)).widgetAccentable()
                Num(text, size * 0.25).padding(.horizontal, w * 0.62)
            }.padding(w / 2)
        case .blueprint:
            ZStack {
                let half = Draw { r in wedge(r, 1) }
                Hatch(color: t.fill, gap: max(3, size * 0.045)).clipShape(Draw { r in wedge(r, v) }).widgetAccentable()
                Draw { r in wedge(r, v) }.stroke(t.fill, lineWidth: 1.3)
                half.stroke(t.ink, lineWidth: 0.9)
                Draw { r in
                    let c = CGPoint(x: r.midX, y: r.height * 0.62)
                    var p = Path()
                    for i in 0...10 {
                        let a = 180 + 18 * Double(i)
                        p.move(to: point(c, r.width * 0.42, a)); p.addLine(to: point(c, r.width * 0.49, a))
                    }
                    return p
                }.stroke(t.ink, lineWidth: 0.9)
                Num(text, size * 0.24).offset(y: size * 0.29)
            }
        case .departures:
            ZStack {
                ForEach(0..<24, id: \.self) { i in
                    Circle().fill(Double(i) < (v * 24).rounded() ? t.fill : t.track)
                        .frame(width: size * 0.075, height: size * 0.075)
                        .offset(y: -size * 0.45).rotationEffect(.degrees(Double(i) * 15))
                }
                Num(text.replacingOccurrences(of: "%", with: ""), size * 0.36)
            }
        case .glass:
            ZStack {
                Circle().stroke(t.track, lineWidth: 1)
                Circle().inset(by: size * 0.06).trim(from: 0, to: v)
                    .stroke(t.fill, style: StrokeStyle(lineWidth: max(1.6, size * 0.02), lineCap: .round))
                    .rotationEffect(.degrees(-90)).widgetAccentable()
                Circle().fill(t.fill).frame(width: size * 0.07).offset(y: -size * 0.44).rotationEffect(.degrees(360 * v))
                Num(text, size * 0.28).padding(.horizontal, size * 0.16)
            }.padding(1)
        }
    }

    private func ticks(_ range: ClosedRange<Double>, major: Bool) -> Draw {
        Draw { r in
            let c = CGPoint(x: r.midX, y: r.midY), R = r.width / 2 - 1
            var p = Path()
            for i in 0...50 {
                let f = Double(i) / 50, isMajor = i % 10 == 0
                if !range.contains(f) || (major && !isMajor) { continue }
                let a = 135 + 270 * f
                p.move(to: point(c, R, a)); p.addLine(to: point(c, R - r.width * (isMajor ? 0.12 : 0.07), a))
            }
            return p
        }
    }
}

@Sendable private func wedge(_ r: CGRect, _ v: Double) -> Path {
    let c = CGPoint(x: r.midX, y: r.height * 0.62)
    var p = Path()
    p.move(to: c)
    p.addArc(center: c, radius: r.width * 0.42, startAngle: .degrees(180), endAngle: .degrees(180 + 180 * v), clockwise: false)
    p.closeSubpath()
    return p
}

// MARK: Bar

/// A horizontal bar from `from` to `to`, both 0...1.
struct BarView: View {
    @Environment(\.theme) private var t
    var from: Double = 0
    var to: Double
    var height: CGFloat = 8
    var body: some View {
        GeometryReader { g in bar(g.size.width) }
            .frame(height: drawnHeight).accessibilityHidden(true)
    }
    private var drawnHeight: CGFloat { t.look == .colorBlock ? height * 1.35 : height }

    @ViewBuilder private func bar(_ w: CGFloat) -> some View {
        let a = min(1, max(0, from)), b = min(1, max(a, to)), h = drawnHeight
        switch t.look {
        case .neon:
            ZStack(alignment: .leading) {
                Capsule().fill(t.track).frame(height: h * 0.6)
                Capsule().fill(LinearGradient(colors: t.alert > 0 ? [t.fill, t.fill] : [t.accent2, t.accent], startPoint: .leading, endPoint: .trailing))
                    .frame(width: max(h * 0.6, w * (b - a)), height: h * 0.6).offset(x: w * a)
                    .shadow(color: t.accented ? .clear : t.fill.opacity(0.8), radius: 4).widgetAccentable()
            }.frame(height: h)
        case .daylight:
            ZStack(alignment: .bottomLeading) {
                Draw { r in
                    var p = Path()
                    for i in 0...40 {
                        let x = 0.5 + (r.width - 1) * CGFloat(i) / 40
                        p.move(to: CGPoint(x: x, y: r.maxY)); p.addLine(to: CGPoint(x: x, y: r.maxY - r.height * (i % 10 == 0 ? 1 : 0.5)))
                    }
                    return p
                }.stroke(t.ink.opacity(0.65), lineWidth: 0.6)
                Rectangle().fill(t.fill).frame(width: max(2, w * (b - a)), height: 2).offset(x: w * a).widgetAccentable()
            }
        case .phosphor, .departures:
            let round = t.look == .departures
            let pitch = round ? h * 1.5 : max(5, h * 0.8)
            let n = max(6, Int((w + pitch - h) / pitch)), step = w / CGFloat(n)
            ZStack(alignment: .leading) {
                ForEach(0..<n, id: \.self) { i in
                    let f = (Double(i) + 0.5) / Double(n)
                    let on = f >= a && f <= b || (Int(a * Double(n)) == i && b > 0)
                    Group {
                        if round { Circle().frame(width: h, height: h) } else { Rectangle().frame(width: step * 0.72, height: h) }
                    }.foregroundStyle(on ? t.fill : t.track).offset(x: CGFloat(i) * step)
                }
            }
        case .colorBlock:
            ZStack(alignment: .leading) {
                Capsule().fill(t.track)
                Capsule().fill(t.fill).frame(width: max(h, w * (b - a))).offset(x: min(w * a, w - h)).widgetAccentable()
            }
        case .blueprint:
            ZStack(alignment: .leading) {
                Rectangle().stroke(t.ink.opacity(0.75), lineWidth: 0.8)
                Hatch(color: t.fill, gap: 3.5).frame(width: max(3, w * (b - a))).clipped()
                    .overlay(Rectangle().stroke(t.fill, lineWidth: 1.1)).offset(x: w * a).widgetAccentable()
            }
        case .glass:
            ZStack(alignment: .leading) {
                Capsule().fill(t.track).frame(height: 1)
                Capsule().fill(t.fill).frame(width: max(2, w * (b - a)), height: 2.4).offset(x: w * a).widgetAccentable()
                Circle().fill(t.fill).frame(width: 6, height: 6).offset(x: min(w - 6, max(0, w * b - 3)))
            }.frame(height: h)
        }
    }
}

// MARK: Chart

/// A small line of history. Values are scaled to their own range.
struct Spark: View {
    @Environment(\.theme) private var t
    var values: [Double]
    var color: Color? = nil
    var body: some View {
        GeometryReader { g in chart(g.size) }.accessibilityHidden(true)
    }

    private func thin(_ n: Int) -> [Double] {
        guard values.count > n, n > 1 else { return values }
        return (0..<n).map { values[$0 * (values.count - 1) / (n - 1)] }
    }

    @ViewBuilder private func chart(_ s: CGSize) -> some View {
        let c = color ?? t.accent
        if values.count > 1, let lo = values.min(), let hi = values.max() {
            let span = hi - lo == 0 ? 1 : hi - lo
            let y: @Sendable (Double) -> Double = { hi == lo ? 0.5 : ($0 - lo) / span }
            switch t.look {
            case .phosphor:
                let v = thin(max(6, Int(s.width / 5)))
                HStack(alignment: .bottom, spacing: 1.4) {
                    ForEach(Array(v.enumerated()), id: \.offset) { _, d in
                        Rectangle().fill(c).frame(height: max(2, ((y(d) * 6).rounded() + 1) / 7 * s.height))
                    }
                }.frame(height: s.height, alignment: .bottom)
            case .departures:
                let v = thin(max(6, Int(s.width / 5.2)))
                Draw { r in
                    var p = Path()
                    for (i, d) in v.enumerated() {
                        let x = 1.5 + (r.width - 3) * CGFloat(i) / CGFloat(v.count - 1)
                        p.addEllipse(in: CGRect(x: x - 1.5, y: (r.height - 3) * (1 - y(d)), width: 3, height: 3))
                    }
                    return p
                }.fill(c)
            default:
                let v = thin(max(8, Int(s.width / (t.look == .colorBlock ? 6 : 2))))
                let thick: CGFloat = t.look == .colorBlock ? 3.6 : t.look == .neon ? 1.8 : 1.1
                let line: @Sendable (CGRect) -> Path = { r in
                    let q = r.insetBy(dx: thick, dy: thick)
                    var p = Path()
                    p.addLines(v.enumerated().map { CGPoint(x: q.minX + q.width * CGFloat($0) / CGFloat(v.count - 1), y: q.maxY - q.height * y($1)) })
                    return p
                }
                let area: @Sendable (CGRect) -> Path = { r in
                    var p = line(r)
                    p.addLine(to: CGPoint(x: r.maxX - thick, y: r.maxY)); p.addLine(to: CGPoint(x: r.minX + thick, y: r.maxY)); p.closeSubpath()
                    return p
                }
                ZStack {
                    if t.look == .neon {
                        Draw(area).fill(LinearGradient(colors: [c.opacity(0.35), .clear], startPoint: .top, endPoint: .bottom))
                    }
                    if t.look == .blueprint { Hatch(color: c.opacity(0.65), gap: 4).clipShape(Draw(area)) }
                    Draw(line).stroke(c, style: StrokeStyle(lineWidth: thick, lineCap: .round, lineJoin: .round))
                        .shadow(color: t.look == .neon && !t.accented ? c.opacity(0.8) : .clear, radius: 3)
                    if t.look != .colorBlock && t.look != .neon {
                        let end = CGPoint(x: s.width - thick, y: s.height - thick - (s.height - 2 * thick) * y(v[v.count - 1]))
                        if t.look == .blueprint { Rectangle().fill(c).frame(width: 4, height: 4).position(end) }
                        else { Circle().fill(t.look == .daylight ? t.accent : c).frame(width: 3.6, height: 3.6).position(end) }
                    }
                }
            }
        }
    }
}

struct HourPoint: Identifiable {
    var id: Int
    var label: String, symbol: String, temp: Double
}

/// The next hours: a drawn curve in most looks, stacked blocks or dots in the two "machine" looks.
struct HourStrip: View {
    @Environment(\.theme) private var t
    var hours: [HourPoint]
    var icons = false

    var body: some View {
        let lo = hours.map(\.temp).min() ?? 0, span = max(4, (hours.map(\.temp).max() ?? 1) - lo)
        let stacked = t.look == .phosphor || t.look == .departures
        VStack(spacing: 3) {
            if stacked { row { Num("\(Int($0.temp.rounded()))", 15) } }
            GeometryReader { g in
                let cw = g.size.width / CGFloat(max(1, hours.count))
                if stacked {
                    let n = 5, m = min(g.size.height / CGFloat(n) * 0.72, 6)
                    HStack(spacing: 0) {
                        ForEach(hours) { h in
                            VStack(spacing: 0) {
                                ForEach(0..<n, id: \.self) { i in
                                    let on = Double(n - 1 - i) <= ((h.temp - lo) / span * Double(n - 1)).rounded()
                                    Group { if t.look == .phosphor { Rectangle().frame(width: m * 3, height: m) } else { Circle().frame(width: m, height: m) } }
                                        .foregroundStyle(on ? t.accent : t.track).frame(maxHeight: .infinity)
                                }
                            }.frame(width: cw)
                        }
                    }
                } else {
                    let top: CGFloat = 17 * t.k, H = g.size.height - top - 4
                    let pts = hours.enumerated().map { CGPoint(x: cw * (CGFloat($0) + 0.5), y: top + H * (1 - ($1.temp - lo) / span)) }
                    ZStack {
                        if t.look == .blueprint {
                            Draw { r in
                                var p = Path()
                                for q in pts { p.move(to: q); p.addLine(to: CGPoint(x: q.x, y: r.maxY)) }
                                return p
                            }.stroke(t.ink.opacity(0.6), style: StrokeStyle(lineWidth: 0.7, dash: [2, 2]))
                        }
                        Draw { _ in Path { $0.addLines(pts) } }
                            .stroke(t.look == .daylight ? t.ink : t.accent, style: StrokeStyle(lineWidth: t.look == .colorBlock ? 5 : t.look == .neon ? 2 : 1, lineCap: .round, lineJoin: .round))
                            .shadow(color: t.look == .neon && !t.accented ? t.accent : .clear, radius: 4).widgetAccentable()
                        ForEach(Array(hours.enumerated()), id: \.offset) { i, h in
                            if t.look != .colorBlock {
                                let d: CGFloat = i == 0 ? 6 : 3.4
                                Group { if t.look == .blueprint { Rectangle() } else { Circle() } }
                                    .foregroundStyle(i == 0 ? t.accent : t.look == .daylight ? t.ink : t.accent)
                                    .frame(width: d, height: d).position(pts[i])
                            }
                            // Lift the number clear of a steep line beside it.
                            let steep = [i - 1, i + 1].filter { pts.indices.contains($0) }.map { pts[i].y - pts[$0].y }.max() ?? 0
                            Lbl("\(Int(h.temp.rounded()))°", 12, strong: true).frame(width: cw).position(x: pts[i].x, y: pts[i].y - 11 * t.k - min(9, max(0, steep / cw * 10)))
                        }
                    }
                }
            }
            if icons { row { Image(systemName: $0.symbol).font(.system(size: 12 * t.k)).foregroundStyle(t.ink).frame(height: 15 * t.k) } }
            row { Lbl($0.label, 11, dim: true) }
        }
    }
    private func row<V: View>(@ViewBuilder _ v: @escaping (HourPoint) -> V) -> some View {
        HStack(spacing: 0) { ForEach(hours) { v($0).frame(maxWidth: .infinity) } }
    }
}

// MARK: Buttons, rules, backgrounds

struct Chip: View {
    @Environment(\.theme) private var t
    var label: String, on = false, symbol: String? = nil
    var body: some View {
        let onInk = t.accented ? Color.white : t.paper
        let c = on && t.look != .glass ? onInk : t.ink
        Group {
            if let symbol { Image(systemName: symbol).font(.system(size: 12 * t.k, weight: .semibold)).foregroundStyle(c) }
            else { Lbl(label, 12, strong: on, color: c) }
        }
        .padding(.horizontal, 3)
        .frame(maxWidth: .infinity).frame(height: 28)
        .background { shape }
        .contentShape(Rectangle())
        .accessibilityLabel(label)
    }
    @ViewBuilder private var shape: some View {
        let fill = t.accented ? Color.white.opacity(0.38) : t.ink
        switch t.look {
        case .neon: RoundedRectangle(cornerRadius: 9).fill(on ? (t.accented ? fill : t.accent) : t.tile)
                .overlay(RoundedRectangle(cornerRadius: 9).stroke(t.accent.opacity(0.45), lineWidth: 0.8))
        case .daylight: Capsule().fill(on ? fill : .clear).overlay(Capsule().stroke(t.ink.opacity(0.35), lineWidth: 0.8))
        case .phosphor: Rectangle().fill(on ? fill : .clear).overlay(Rectangle().stroke(t.ink.opacity(0.7), lineWidth: 1))
        case .colorBlock: Capsule().fill(on ? fill : t.tile)
        case .blueprint: Rectangle().fill(on ? fill : .clear).overlay(Rectangle().stroke(t.ink.opacity(0.85), lineWidth: 0.8))
        case .departures: RoundedRectangle(cornerRadius: 4).fill(on ? fill : t.tile)
        case .glass: Capsule().fill(.white.opacity(on ? 0.3 : 0.08)).overlay(Capsule().stroke(.white.opacity(0.45), lineWidth: 0.6))
        }
    }
}

struct Rule: View {
    @Environment(\.theme) private var t
    var body: some View {
        let dash: [CGFloat] = t.look == .phosphor ? [5, 3] : t.look == .departures ? [1.5, 3] : t.look == .blueprint ? [8, 2, 2, 2] : []
        Draw { r in Path { $0.move(to: CGPoint(x: 0, y: r.midY)); $0.addLine(to: CGPoint(x: r.maxX, y: r.midY)) } }
            .stroke(t.track, style: StrokeStyle(lineWidth: t.look == .colorBlock ? 2 : 1, dash: dash)).frame(height: 2)
    }
}

struct CardBackground: View {
    var t: Theme
    var body: some View {
        ZStack {
            LinearGradient(colors: t.p.bg.map(\.color), startPoint: .topLeading, endPoint: .bottomTrailing)
            switch t.look {
            case .neon:
                RadialGradient(colors: [t.accent.opacity(0.16), .clear], center: .topLeading, startRadius: 0, endRadius: 220)
                RadialGradient(colors: [t.accent2.opacity(0.16), .clear], center: .bottomTrailing, startRadius: 0, endRadius: 200)
                ContainerRelativeShape().strokeBorder(LinearGradient(colors: [t.accent.opacity(0.6), t.accent2.opacity(0.35)], startPoint: .topLeading, endPoint: .bottomTrailing), lineWidth: 1)
            case .phosphor:
                Draw { r in Path { p in stride(from: 1.5, to: r.height, by: 3).forEach { p.addRect(CGRect(x: 0, y: $0, width: r.width, height: 1)) } } }
                    .fill(t.ink.opacity(0.055))
            case .blueprint:
                Draw { r in Path { p in
                    stride(from: 13, to: r.width, by: 13).forEach { p.move(to: CGPoint(x: $0, y: 0)); p.addLine(to: CGPoint(x: $0, y: r.height)) }
                    stride(from: 13, to: r.height, by: 13).forEach { p.move(to: CGPoint(x: 0, y: $0)); p.addLine(to: CGPoint(x: r.width, y: $0)) }
                } }.stroke(.white.opacity(0.09), lineWidth: 0.6)
            case .glass:
                LinearGradient(colors: [.white.opacity(0.12), .clear, .black.opacity(0.06)], startPoint: .topLeading, endPoint: .bottomTrailing)
                ContainerRelativeShape().strokeBorder(LinearGradient(colors: [.white.opacity(0.7), .white.opacity(0.15), .white.opacity(0.4)], startPoint: .topLeading, endPoint: .bottomTrailing), lineWidth: 0.8)
            default: EmptyView()
            }
        }
    }
}
