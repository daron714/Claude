import EventKit
import Foundation

struct Ev: Identifiable, Equatable, Hashable {
    var id: String, title: String, start: Date, end: Date, allDay: Bool
    var place = "", notes = "", calendar = ""
    var join: URL?
    var url: URL {
        var c = URLComponents(string: "deskwidgets://calendar")!
        c.queryItems = [.init(name: "event", value: id), .init(name: "start", value: String(start.timeIntervalSince1970))]
        return c.url!
    }
}

/// What the calendar widget is showing: Day, Week or Month, and which one.
struct CalendarState: Codable, Equatable {
    enum Mode: String, Codable, CaseIterable { case day, week, month; var name: String { rawValue.capitalized } }
    var mode: Mode = .day
    var anchor: Date? = nil
    var touched: Date = .distantPast

    /// The date on show. Two hours after the last tap the widget goes back to today by itself.
    func date(_ now: Date) -> Date { now.timeIntervalSince(touched) < 7200 ? anchor ?? now : now }

    mutating func step(_ by: Int, now: Date = .now) {
        let c = Calendar.current
        let unit: Calendar.Component = mode == .day ? .day : mode == .week ? .weekOfYear : .month
        anchor = by == 0 ? nil : c.date(byAdding: unit, value: by, to: date(now))
        if let a = anchor, c.isDate(a, inSameDayAs: now) { anchor = nil }
        touched = now
    }
    mutating func go(_ d: Date, now: Date = .now) { mode = .day; anchor = Calendar.current.isDate(d, inSameDayAs: now) ? nil : d; touched = now }

    func span(_ now: Date) -> DateInterval {
        let c = Calendar.current
        let unit: Calendar.Component = mode == .day ? .day : mode == .week ? .weekOfYear : .month
        return c.dateInterval(of: unit, for: date(now)) ?? DateInterval(start: now, duration: 86400)
    }
    func title(_ now: Date) -> String {
        let s = span(now), d = date(now)
        switch mode {
        case .day: return Calendar.current.isDate(d, inSameDayAs: now) ? "Today, " + d.formatted(.dateTime.month(.abbreviated).day()) : d.formatted(.dateTime.weekday(.abbreviated).month(.abbreviated).day())
        case .week: return s.start.formatted(.dateTime.month(.abbreviated).day()) + " – " + s.end.addingTimeInterval(-3600).formatted(.dateTime.month(.abbreviated).day())
        case .month: return d.formatted(.dateTime.month(.wide).year())
        }
    }
}

struct CalendarSnapshot: Equatable {
    enum Access: Equatable { case yes, no, notAsked }
    var access: Access = .yes
    var now: Date
    var state = CalendarState()
    /// Events of the day, week or month on show, in order.
    var events: [Ev] = []
    /// The next event that has not started yet, whichever day is on show.
    var next: Ev?

    func events(on d: Date) -> [Ev] {
        let i = Calendar.current.dateInterval(of: .day, for: d)!
        return events.filter { $0.start < i.end && ($0.end > i.start || $0.start >= i.start) }
    }
    /// ("34", "min"), ("3h 12", "min") or ("4", "days").
    var countdown: (value: String, unit: String)? {
        guard let next else { return nil }
        let m = max(0, Int((next.start.timeIntervalSince(now) / 60).rounded(.up)))
        if m < 60 { return ("\(m)", "min") }
        if m < 1440 { return ("\(m / 60):" + String(format: "%02d", m % 60), "hours") }
        let d = Calendar.current.dateComponents([.day], from: Calendar.current.startOfDay(for: now), to: Calendar.current.startOfDay(for: next.start)).day ?? 1
        return ("\(max(1, d))", d <= 1 ? "day" : "days")
    }
}

/// Reads the iPhone's calendar. Read only: this app has no code that adds, changes or removes an event.
enum CalendarService {
    nonisolated(unsafe) static let store = EKEventStore()

    static var access: CalendarSnapshot.Access {
        switch EKEventStore.authorizationStatus(for: .event) {
        case .fullAccess: .yes
        case .notDetermined: .notAsked
        default: .no
        }
    }
    static func requestAccess() async { _ = try? await store.requestFullAccessToEvents() }

    static func isGoogle(_ c: EKCalendar) -> Bool {
        let s = (c.source?.title ?? "").lowercased()
        return s.contains("gmail") || s.contains("google")
    }
    static func allCalendars() -> [EKCalendar] { access == .yes ? store.calendars(for: .event).sorted { ($0.source?.title ?? "", $0.title) < ($1.source?.title ?? "", $1.title) } : [] }
    static func chosen() -> [EKCalendar] {
        let all = allCalendars()
        if let ids = Store.calendars { return all.filter { ids.contains($0.calendarIdentifier) } }
        let google = all.filter(isGoogle)
        return google.isEmpty ? all : google
    }

    static func events(_ i: DateInterval) -> [Ev] {
        let cals = chosen()
        guard access == .yes, !cals.isEmpty else { return [] }
        return store.events(matching: store.predicateForEvents(withStart: i.start, end: i.end, calendars: cals))
            .filter { $0.status != .canceled }
            .map(make).sorted { ($0.allDay ? 0 : 1, $0.start, $0.title) < ($1.allDay ? 0 : 1, $1.start, $1.title) }
            .sorted { Calendar.current.startOfDay(for: $0.start) < Calendar.current.startOfDay(for: $1.start) }
    }
    private static func make(_ e: EKEvent) -> Ev {
        let title = e.title?.trimmingCharacters(in: .whitespacesAndNewlines) ?? ""
        return Ev(id: e.eventIdentifier ?? UUID().uuidString, title: title.isEmpty ? "(No title)" : title, start: e.startDate, end: e.endDate, allDay: e.isAllDay,
                  place: e.location ?? "", notes: e.notes ?? "", calendar: e.calendar?.title ?? "",
                  join: joinLink([e.url?.absoluteString, e.location, e.notes]))
    }
    static func find(id: String, start: Date) -> Ev? {
        events(DateInterval(start: start.addingTimeInterval(-60), duration: 86400)).first { $0.id == id && abs($0.start.timeIntervalSince(start)) < 60 }
    }

    /// The first video call link in the event's link, place or notes.
    static func joinLink(_ texts: [String?]) -> URL? {
        let hosts = ["meet.google.com", "zoom.us", "teams.microsoft.com", "teams.live.com", "webex.com", "whereby.com", "meet.jit.si", "facetime.apple.com", "chime.aws", "gotomeeting.com"]
        guard let det = try? NSDataDetector(types: NSTextCheckingResult.CheckingType.link.rawValue) else { return nil }
        for t in texts.compactMap({ $0 }) {
            for m in det.matches(in: t, range: NSRange(t.startIndex..., in: t)) {
                guard let u = m.url, u.scheme == "https" || u.scheme == "http", let h = u.host?.lowercased() else { continue }
                if hosts.contains(where: { h == $0 || h.hasSuffix("." + $0) }) { return u }
            }
        }
        return nil
    }

    static func snapshot(now: Date = .now) -> CalendarSnapshot {
        let state = Store.calendarState
        var s = CalendarSnapshot(access: access, now: now, state: state)
        guard s.access == .yes else { return s }
        s.events = events(state.span(now))
        s.next = events(DateInterval(start: now, duration: 86400 * 14)).filter { !$0.allDay && $0.start > now }.min { $0.start < $1.start }
        return s
    }
}
