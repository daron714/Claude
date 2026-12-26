import AppIntents
import WidgetKit

/// The look for one widget, chosen by long-pressing it and tapping Edit Widget.
enum LookChoice: String, AppEnum {
    case app, neon, daylight, phosphor, colorBlock, blueprint, departures, glass
    static let typeDisplayRepresentation: TypeDisplayRepresentation = "Look"
    static let caseDisplayRepresentations: [LookChoice: DisplayRepresentation] = [
        .app: "Same as the app", .neon: "Neon", .daylight: "Daylight", .phosphor: "Phosphor",
        .colorBlock: "Color Block", .blueprint: "Blueprint", .departures: "Departures", .glass: "Clear Glass",
    ]
    func look(for k: Kind) -> Look { Look(rawValue: rawValue) ?? Store.look(for: k) }
}

struct LookIntent: WidgetConfigurationIntent {
    static let title: LocalizedStringResource = "Choose a look"
    static let description = IntentDescription("Gives this widget its own look, or lets it follow the app.")
    @Parameter(title: "Look", default: .app) var look: LookChoice
}

extension Notification.Name { static let calendarMoved = Notification.Name("calendarMoved") }

private func changeCalendar(_ change: (inout CalendarState) -> Void) {
    var s = Store.calendarState
    change(&s)
    Store.calendarState = s
    WidgetCenter.shared.reloadTimelines(ofKind: Kind.calendar.rawValue)
    NotificationCenter.default.post(name: .calendarMoved, object: nil)
}

struct CalendarModeIntent: AppIntent {
    static let title: LocalizedStringResource = "Show day, week or month"
    static let isDiscoverable = false
    @Parameter(title: "View") var mode: String
    init() {}
    init(_ m: CalendarState.Mode) { mode = m.rawValue }
    func perform() async throws -> some IntentResult {
        changeCalendar { $0.anchor = $0.date(.now); $0.mode = .init(rawValue: mode) ?? .day; $0.touched = .now }
        return .result()
    }
}

struct CalendarStepIntent: AppIntent {
    static let title: LocalizedStringResource = "Move the calendar"
    static let isDiscoverable = false
    @Parameter(title: "Steps") var by: Int
    init() {}
    init(_ n: Int) { by = n }
    func perform() async throws -> some IntentResult { changeCalendar { $0.step(by) }; return .result() }
}

struct CalendarGoIntent: AppIntent {
    static let title: LocalizedStringResource = "Show a day"
    static let isDiscoverable = false
    @Parameter(title: "Day") var day: Date
    init() {}
    init(_ d: Date) { day = d }
    func perform() async throws -> some IntentResult { changeCalendar { $0.go(day) }; return .result() }
}
