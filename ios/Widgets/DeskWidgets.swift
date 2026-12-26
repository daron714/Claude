import os
import SwiftUI
import WidgetKit

@main
struct DeskWidgetsBundle: WidgetBundle {
    var body: some Widget {
        PerformanceWidget()
        BatteryWidget()
        WeatherWidget()
        StocksWidget()
        CalendarWidget()
    }
}

struct Entry: TimelineEntry {
    var date: Date
    var kind: Kind
    var look: Look
    var content: CardContent
}

struct Provider: AppIntentTimelineProvider {
    var kind: Kind

    func placeholder(in context: Context) -> Entry { Entry(date: .now, kind: kind, look: Store.look(for: kind), content: Sample.content(kind)) }

    func snapshot(for c: LookIntent, in context: Context) async -> Entry {
        Entry(date: .now, kind: kind, look: c.look.look(for: kind), content: context.isPreview ? Sample.content(kind) : await Loader.load(kind))
    }

    func timeline(for c: LookIntent, in context: Context) async -> Timeline<Entry> {
        #if DEBUG
        Logger().notice("DWLOOK \(kind.rawValue, privacy: .public) got \(c.look.rawValue, privacy: .public)")
        #endif
        let content = await Loader.load(kind), look = c.look.look(for: kind), now = Date.now
        func entry(_ d: Date, _ x: CardContent) -> Entry { Entry(date: d, kind: kind, look: look, content: x) }
        switch content {
        case .calendar(let s) where s.access == .yes:
            // One entry a minute keeps the countdown right without asking iOS for more refreshes.
            let minute = Calendar.current.dateInterval(of: .minute, for: now)!.start
            let events = CalendarService.events(DateInterval(start: now, duration: 86400 * 14)).filter { !$0.allDay }
            let entries = (0..<60).map { i -> Entry in
                let d = i == 0 ? now : minute.addingTimeInterval(Double(i) * 60)
                var x = s
                x.now = d
                x.next = events.filter { $0.start > d }.min { $0.start < $1.start }
                return entry(d, .calendar(x))
            }
            return Timeline(entries: entries, policy: .atEnd)
        case .weather(let w?, let p):
            // The next hours move along even if iOS delays the next refresh.
            let hour = Calendar.current.dateInterval(of: .hour, for: now)!.start
            let entries = [entry(now, content)] + (1..<5).map { entry(hour.addingTimeInterval(Double($0) * 3600), .weather(w, p)) }
            return Timeline(entries: entries, policy: .after(now.addingTimeInterval(p == nil ? 1800 : 900)))
        case .weather, .stocks(_, .some(_)): return Timeline(entries: [entry(now, content)], policy: .after(now.addingTimeInterval(900)))
        default: return Timeline(entries: [entry(now, content)], policy: .after(now.addingTimeInterval(1200)))
        }
    }
}

struct WidgetView: View {
    @Environment(\.widgetFamily) private var family
    @Environment(\.widgetRenderingMode) private var mode
    var entry: Entry
    var body: some View {
        WidgetCard(look: entry.look, kind: entry.kind, size: family == .systemSmall ? .small : family == .systemLarge ? .large : .medium,
                   content: entry.content, now: entry.date, accented: mode != .fullColor)
            .widgetURL(entry.kind.url)
            .containerBackground(for: .widget) { CardBackground(t: Theme(look: entry.look, kind: entry.kind, alert: entry.content.alert)) }
    }
}

private func make(_ kind: Kind, _ about: String) -> some WidgetConfiguration {
    AppIntentConfiguration(kind: kind.rawValue, intent: LookIntent.self, provider: Provider(kind: kind)) { WidgetView(entry: $0) }
        .configurationDisplayName(kind.name)
        .description(about)
        .supportedFamilies([.systemSmall, .systemMedium, .systemLarge])
        .contentMarginsDisabled()
}

struct PerformanceWidget: Widget { var body: some WidgetConfiguration { make(.performance, "Storage, memory, processor, heat and your last speed test.") } }
struct BatteryWidget: Widget { var body: some WidgetConfiguration { make(.battery, "Battery level, charging and Low Power Mode.") } }
struct WeatherWidget: Widget { var body: some WidgetConfiguration { make(.weather, "The weather now, the next hours and 7 days.") } }
struct StocksWidget: Widget { var body: some WidgetConfiguration { make(.stocks, "Prices for your list. They may be delayed.") } }
struct CalendarWidget: Widget { var body: some WidgetConfiguration { make(.calendar, "Your events by day, week or month, with a countdown.") } }
