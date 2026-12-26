import SwiftUI

/// The seven looks. Each one has its own colors, lettering (here) and its own
/// gauges, bars and charts (Parts.swift).
enum Look: String, CaseIterable, Codable, Identifiable {
    case neon, daylight, phosphor, colorBlock, blueprint, departures, glass
    var id: String { rawValue }
    var name: String {
        switch self {
        case .neon: "Neon"
        case .daylight: "Daylight"
        case .phosphor: "Phosphor"
        case .colorBlock: "Color Block"
        case .blueprint: "Blueprint"
        case .departures: "Departures"
        case .glass: "Clear Glass"
        }
    }
}

enum Kind: String, CaseIterable, Identifiable {
    case performance, battery, weather, stocks, calendar
    var id: String { rawValue }
    var name: String { rawValue.capitalized }
    var url: URL { URL(string: "deskwidgets://\(rawValue)")! }
}

enum CardSize: String, CaseIterable { case small, medium, large }

struct RGB: Equatable {
    let r, g, b: Double
    init(_ hex: UInt32) {
        r = Double(hex >> 16 & 255) / 255
        g = Double(hex >> 8 & 255) / 255
        b = Double(hex & 255) / 255
    }
    var color: Color { Color(.sRGB, red: r, green: g, blue: b) }
    var luminance: Double {
        func f(_ c: Double) -> Double { c <= 0.03928 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4) }
        return 0.2126 * f(r) + 0.7152 * f(g) + 0.0722 * f(b)
    }
    func contrast(_ o: RGB) -> Double {
        let a = max(luminance, o.luminance), b = min(luminance, o.luminance)
        return (a + 0.05) / (b + 0.05)
    }
}

struct Palette {
    var bg: [RGB], ink, dim, accent, accent2, good, bad, warn, crit, track, tile: RGB
    init(_ bg: [UInt32], ink: UInt32, dim: UInt32, accent: UInt32, accent2: UInt32, good: UInt32,
         bad: UInt32, warn: UInt32, crit: UInt32, track: UInt32, tile: UInt32) {
        self.bg = bg.map(RGB.init); self.ink = RGB(ink); self.dim = RGB(dim)
        self.accent = RGB(accent); self.accent2 = RGB(accent2); self.good = RGB(good)
        self.bad = RGB(bad); self.warn = RGB(warn); self.crit = RGB(crit)
        self.track = RGB(track); self.tile = RGB(tile)
    }

    /// `alert` is 0 (fine), 1 (battery at 20% or less) or 2 (10% or less).
    static func of(_ look: Look, _ kind: Kind, alert: Int = 0) -> Palette {
        switch look {
        case .neon:
            return Palette([0x0B1626, 0x05070F], ink: 0xE8FBFF, dim: 0x93B8CC, accent: 0x22E6FF, accent2: 0xA98BFF,
                           good: 0x3DF5B0, bad: 0xFF7BA5, warn: 0xFFC247, crit: 0xFF6680, track: 0x1E3048, tile: 0x14243C)
        case .daylight:
            return Palette([0xFFFFFF], ink: 0x111111, dim: 0x5C5C5C, accent: 0xDD1C1C, accent2: 0x111111,
                           good: 0x0B7A3B, bad: 0xC81E1E, warn: 0xA85A00, crit: 0xC81E1E, track: 0xD5D5D5, tile: 0xEFEFEF)
        case .phosphor:
            return Palette([0x0B0700], ink: 0xFFB32B, dim: 0xD0901F, accent: 0xFFB32B, accent2: 0xFFDD94,
                           good: 0xFFDD94, bad: 0xFF8A4A, warn: 0xFFDD94, crit: 0xFF8A4A, track: 0x3D2A08, tile: 0x2B1D05)
        case .colorBlock:
            switch kind {
            case .performance:
                return Palette([0x6535D8], ink: 0xFFFFFF, dim: 0xE6DDFF, accent: 0xFFFFFF, accent2: 0xFFFFFF,
                               good: 0xFFFFFF, bad: 0xFFFFFF, warn: 0xFFE27A, crit: 0xFFD0D0, track: 0x8C66EA, tile: 0x4E24B4)
            case .battery:
                if alert == 2 {
                    return Palette([0xC4122F], ink: 0xFFFFFF, dim: 0xFFE3E6, accent: 0xFFFFFF, accent2: 0xFFFFFF,
                                   good: 0xFFFFFF, bad: 0xFFFFFF, warn: 0xFFFFFF, crit: 0xFFFFFF, track: 0xE2566C, tile: 0x9A0B22)
                }
                if alert == 1 {
                    return Palette([0xFFB020], ink: 0x2A1700, dim: 0x4A2B00, accent: 0x2A1700, accent2: 0x2A1700,
                                   good: 0x2A1700, bad: 0x2A1700, warn: 0x2A1700, crit: 0x2A1700, track: 0xD98C00, tile: 0xFFC55C)
                }
                return Palette([0xC6F135], ink: 0x142000, dim: 0x3B4F08, accent: 0x142000, accent2: 0x142000,
                               good: 0x142000, bad: 0x142000, warn: 0x7A3300, crit: 0xA3001C, track: 0xA3CB1C, tile: 0xB2DC28)
            case .weather:
                return Palette([0x5CC4FF], ink: 0x04263B, dim: 0x0C4160, accent: 0x04263B, accent2: 0x04263B,
                               good: 0x04263B, bad: 0x04263B, warn: 0x5A2300, crit: 0x7A0018, track: 0x34A3E4, tile: 0x85D4FF)
            case .stocks:
                return Palette([0x0A0A0A], ink: 0xFFFFFF, dim: 0xBDBDBD, accent: 0xFFFFFF, accent2: 0xFFFFFF,
                               good: 0x4CE07A, bad: 0xFF7373, warn: 0xFFC247, crit: 0xFF7373, track: 0x363636, tile: 0x2A2A2A)
            case .calendar:
                return Palette([0xFF8F1F], ink: 0x2A1200, dim: 0x4F2600, accent: 0x2A1200, accent2: 0x2A1200,
                               good: 0x2A1200, bad: 0x2A1200, warn: 0x2A1200, crit: 0x2A1200, track: 0xDB7300, tile: 0xFFAA57)
            }
        case .blueprint:
            return Palette([0x14509A, 0x0F3F7C], ink: 0xFFFFFF, dim: 0xCADFF7, accent: 0xFFFFFF, accent2: 0xCADFF7,
                           good: 0xFFFFFF, bad: 0xFFD6CC, warn: 0xFFE08A, crit: 0xFFC2B5, track: 0x6693CB, tile: 0x2562AE)
        case .departures:
            return Palette([0x17181A], ink: 0xFFD21F, dim: 0xD6D3C8, accent: 0xFFD21F, accent2: 0xF3F0E4,
                           good: 0xFFD21F, bad: 0xFFD21F, warn: 0xFF9F2E, crit: 0xFF7A66, track: 0x3E4045, tile: 0x2C2E32)
        case .glass:
            return Palette([0x4E5D6C, 0x38444F], ink: 0xFFFFFF, dim: 0xEAF0F5, accent: 0xFFFFFF, accent2: 0xFFFFFF,
                           good: 0xD5FFE6, bad: 0xFFE0DC, warn: 0xFFE9B5, crit: 0xFFD6D0, track: 0x7A8998, tile: 0x5E6D7C)
        }
    }
}

struct Theme {
    var look: Look = .daylight
    var kind: Kind = .performance
    /// True when iOS draws the widget tinted or clear. Only opacity survives there,
    /// so every solid fill becomes a see-through white.
    var accented = false
    var alert = 0
    /// Scales lettering to the phone: 1 on a standard iPhone.
    var k: CGFloat = 1

    /// Names the card in test reports.
    var tag = ""

    var p: Palette { .of(look, kind, alert: alert) }
    var ink: Color { accented ? .white : p.ink.color }
    var dim: Color { accented ? .white.opacity(0.78) : p.dim.color }
    var accent: Color { accented ? .white : p.accent.color }
    /// Plain symbols. Red means trouble in Daylight, so they stay black there.
    var mark: Color { look == .daylight ? ink : accent }
    var accent2: Color { accented ? .white.opacity(0.7) : p.accent2.color }
    var good: Color { accented ? .white : p.good.color }
    var bad: Color { accented ? .white : p.bad.color }
    var warn: Color { accented ? .white : p.warn.color }
    var crit: Color { accented ? .white : p.crit.color }
    var track: Color { accented ? .white.opacity(0.25) : p.track.color }
    var tile: Color { accented ? .white.opacity(0.16) : p.tile.color }
    var paper: Color { p.bg[0].color }
    /// The color of a gauge or bar, which changes when the battery is low.
    var fill: Color { alert == 2 ? crit : alert == 1 ? warn : accent }

    /// Looks whose performance readings suit bars better than round gauges.
    var prefersBars: Bool { look == .phosphor || look == .colorBlock || look == .departures }

    func num(_ s: CGFloat) -> Font {
        let s = s * k
        switch look {
        case .neon: return .system(size: s * 0.84, weight: .semibold).width(.expanded)
        case .daylight: return .system(size: s, weight: s > 30 ? .thin : s > 18 ? .light : .regular)
        case .phosphor: return .custom("Courier-Bold", fixedSize: s * 0.95)
        case .colorBlock: return .system(size: s, weight: .black, design: .rounded)
        case .blueprint: return .system(size: s * 0.88, weight: s > 24 ? .light : .regular, design: .monospaced)
        case .departures: return .system(size: s, weight: .semibold).width(.condensed)
        case .glass: return .system(size: s, weight: s > 30 ? .ultraLight : s > 18 ? .light : .regular)
        }
    }

    func text(_ s: CGFloat, strong: Bool = false) -> Font {
        let s = s * k
        switch look {
        case .neon: return .system(size: s * 0.88, weight: strong ? .semibold : .medium).width(.expanded)
        case .daylight: return .system(size: s, weight: strong ? .medium : .regular)
        case .phosphor: return .custom(strong ? "Courier-Bold" : "Courier", fixedSize: s * 0.98)
        case .colorBlock: return .system(size: s, weight: strong ? .heavy : .semibold, design: .rounded)
        case .blueprint: return .system(size: s * 0.88, weight: strong ? .semibold : .regular, design: .monospaced)
        case .departures: return .system(size: s * 1.04, weight: strong ? .semibold : .medium).width(.condensed)
        case .glass: return .system(size: s, weight: strong ? .medium : .regular)
        }
    }
}

private struct ThemeKey: EnvironmentKey { static let defaultValue = Theme() }
extension EnvironmentValues {
    var theme: Theme {
        get { self[ThemeKey.self] }
        set { self[ThemeKey.self] = newValue }
    }
}
