import EventKit
import SwiftUI
import WidgetKit

@main
struct DeskWidgetsApp: App {
    @State private var model = AppModel()
    @Environment(\.scenePhase) private var phase
    var body: some Scene {
        WindowGroup {
            HomeView().environment(model)
                .onAppear { model.screenIsUp() }
                .onOpenURL { model.open($0) }
                .onReceive(NotificationCenter.default.publisher(for: .calendarMoved)) { _ in Task { await model.refresh(.calendar) } }
                .onReceive(NotificationCenter.default.publisher(for: .EKEventStoreChanged)) { _ in Task { await model.refresh(.calendar) } }
        }
        .onChange(of: phase) { _, p in
            if p == .active { Task { await model.refreshAll() } }
            // Leaving the app hands its fresh readings to the widgets.
            if p == .background { WidgetCenter.shared.reloadAllTimelines() }
        }
    }
}

enum Route: Hashable { case kind(Kind), event(Ev), help }

@MainActor @Observable final class AppModel {
    var look = Store.look { didSet { Store.look = look; WidgetCenter.shared.reloadAllTimelines() } }
    var ownLooks = Store.ownLooks { didSet { Store.ownLooks = ownLooks; WidgetCenter.shared.reloadAllTimelines() } }
    func look(for k: Kind) -> Look { ownLooks[k.rawValue].flatMap(Look.init) ?? look }
    var content: [Kind: CardContent] = [:]
    var path: [Route] = []
    /// A tapped widget can arrive before the first screen is up; keep it until then.
    @ObservationIgnored private var waiting: [Route]?
    @ObservationIgnored private var ready = false
    func screenIsUp() {
        guard !ready else { return }
        Task { try? await Task.sleep(for: .milliseconds(150)); ready = true; if let w = waiting { waiting = nil; path = w } }
    }

    func refreshAll() async {
        await withTaskGroup(of: Void.self) { g in for k in Kind.allCases { g.addTask { await self.refresh(k) } } }
    }
    func refresh(_ k: Kind) async { content[k] = await Loader.load(k) }
    /// After a setting changes: update the app and the widget.
    func changed(_ k: Kind) {
        Task { await refresh(k); WidgetCenter.shared.reloadTimelines(ofKind: k.rawValue) }
    }
    func open(_ u: URL) {
        guard u.scheme == "deskwidgets", let k = Kind(rawValue: u.host() ?? "") else { return }
        var to: [Route] = [.kind(k)]
        let q = URLComponents(url: u, resolvingAgainstBaseURL: false)?.queryItems
        if let id = q?.first(where: { $0.name == "event" })?.value, let s = q?.first(where: { $0.name == "start" })?.value.flatMap(Double.init),
           let e = CalendarService.find(id: id, start: Date(timeIntervalSince1970: s)) { to.append(.event(e)) }
        if ready { path = to } else { waiting = to }
    }
}
