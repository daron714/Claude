import EventKit
import SwiftUI
import UIKit

struct DetailView: View {
    @Environment(AppModel.self) private var model
    var kind: Kind
    var body: some View {
        @Bindable var model = model
        List {
            Section {
                CardPreview(look: model.look(for: kind), kind: kind, size: .large, content: model.content[kind])
                    .frame(maxWidth: .infinity).listRowInsets(.init()).listRowBackground(Color.clear)
            }
            switch kind {
            case .performance: PerformanceSections()
            case .battery: BatterySections()
            case .weather: WeatherSections()
            case .stocks: StockSections()
            case .calendar: CalendarSections()
            }
            Section {
                Picker("Look", selection: $model.ownLooks[kind.rawValue]) {
                    Text("Same as the others").tag(String?.none)
                    ForEach(Look.allCases) { Text($0.name).tag(String?.some($0.rawValue)) }
                }.accessibilityIdentifier("own-look")
            } footer: { Text("A look for your \(kind.name) widgets only. A look you choose with Edit Widget on the Home Screen comes first.") }
        }
        .navigationTitle(kind.name).navigationBarTitleDisplayMode(.inline)
        .refreshable { await model.refresh(kind) }
    }
}

private struct Row: View {
    var name: String, value: String
    var body: some View { LabeledContent(name) { Text(value).monospacedDigit() } }
}

struct PerformanceSections: View {
    @Environment(AppModel.self) private var model
    @State private var step: String?
    @State private var failed: String?
    private var reading: PerfReading? { if case .performance(let r, _)? = model.content[.performance] { r } else { nil } }

    var body: some View {
        Section("Live") {
            if let r = reading {
                Row(name: "Processor", value: r.cpu.map(pct) ?? "Not available")
                Row(name: "Memory in use, estimated", value: "\(gb(r.memUsed)) of \(gb(r.memTotal)) GB")
                Row(name: "Storage free", value: "\(gb(Double(r.free))) of \(gb(Double(r.total))) GB")
                Row(name: "Heat", value: r.heat)
            }
        }
        .task {
            while !Task.isCancelled {
                await model.refresh(.performance)
                try? await Task.sleep(for: .seconds(1))
            }
        }
        Section {
            if let s = Store.speed {
                Row(name: "Download", value: "\(speedText(s.down)) Mbps")
                Row(name: "Upload", value: "\(speedText(s.up)) Mbps")
                Row(name: "Delay", value: "\(Int(s.delay.rounded())) ms")
                Row(name: "Tested", value: s.date.formatted(date: .abbreviated, time: .shortened))
            }
            Button { Task { await test() } } label: {
                HStack { Text(step ?? "Test speed"); Spacer(); if step != nil { ProgressView() } }
            }.disabled(step != nil).accessibilityIdentifier("test-speed")
            if let failed { Text(failed).foregroundStyle(.red) }
        } header: { Text("Internet speed") } footer: { Text("A test can use up to about 60 MB of data.") }
    }
    private func test() async {
        failed = nil; step = "Starting"
        do { Store.speed = try await SpeedTest.run { step = $0 } } catch { failed = error is Problem ? error.localizedDescription : "The test failed. Check your connection and try again." }
        step = nil
        model.changed(.performance)
    }
}

struct BatterySections: View {
    @Environment(AppModel.self) private var model
    var body: some View {
        Section {
            if case .battery(let r?, _)? = model.content[.battery] {
                Row(name: "Level", value: pct(r.level)); Row(name: "State", value: r.stateText); Row(name: "Low Power Mode", value: r.lowPower ? "On" : "Off")
            } else { Text("iOS is not giving a battery reading.") }
        } header: { Text("Now") } footer: { Text("iOS gives apps the level in steps of about 5%, so it can differ a little from the status bar.") }
        .onReceive(NotificationCenter.default.publisher(for: UIDevice.batteryLevelDidChangeNotification)) { _ in model.changed(.battery) }
        .onReceive(NotificationCenter.default.publisher(for: UIDevice.batteryStateDidChangeNotification)) { _ in model.changed(.battery) }
        .onReceive(NotificationCenter.default.publisher(for: .NSProcessInfoPowerStateDidChange).receive(on: DispatchQueue.main)) { _ in model.changed(.battery) }
    }
}

struct WeatherSections: View {
    @Environment(AppModel.self) private var model
    @Environment(\.openURL) private var openURL
    @State private var search = ""
    @State private var found: [Place] = []
    @State private var message: String?
    @State private var city = Store.city
    @State private var units = Store.units
    @State private var status = Locator().status
    @FocusState private var typing: Bool

    var body: some View {
        Section("Place") {
            Button { Task { await useLocation() } } label: { choice("My location", "Rounded to about 1 km", city == nil) }.accessibilityIdentifier("use-location")
            if city == nil && (status == .denied || status == .restricted) {
                Button("Location is off. Open Settings") { openURL(URL(string: UIApplication.openSettingsURLString)!) }
            }
            if let c = city { choice(c.name, c.detail, true) }
            TextField("Search for a city", text: $search).textContentType(.addressCity).autocorrectionDisabled().submitLabel(.search)
                .focused($typing).accessibilityIdentifier("city-search")
                .task(id: search) { await find() }
            ForEach(found) { p in
                Button { pick(p) } label: { choice(p.name, p.detail, false) }
            }
            if let message { Text(message).foregroundStyle(.secondary) }
        }
        Section("Units") {
            Picker("Units", selection: $units) { ForEach(Units.allCases, id: \.self) { Text($0.name) } }
                .onChange(of: units) { _, u in Store.units = u; model.changed(.weather) }
        }
        Section { Link("Weather data by Open-Meteo.com", destination: URL(string: "https://open-meteo.com/")!) }
    }
    private func choice(_ a: String, _ b: String, _ on: Bool) -> some View {
        HStack {
            VStack(alignment: .leading) { Text(a).foregroundStyle(Color.primary); if !b.isEmpty { Text(b).font(.footnote).foregroundStyle(Color.secondary) } }
            Spacer()
            if on { Image(systemName: "checkmark").foregroundStyle(.tint) }
        }
    }
    private func useLocation() async {
        city = nil; Store.city = nil
        let l = Locator()
        await l.requestPermission()
        status = l.status
        model.changed(.weather)
    }
    private func find() async {
        message = nil
        let q = search.trimmingCharacters(in: .whitespaces)
        guard q.count > 1 else { found = []; return }
        try? await Task.sleep(for: .milliseconds(350))
        if Task.isCancelled { return }
        message = "Searching"
        do { found = try await WeatherService.search(q); message = found.isEmpty ? "No city found" : nil }
        catch { if !Task.isCancelled { found = []; message = "Search needs an internet connection" } }
    }
    private func pick(_ p: Place) { city = p; Store.city = p; search = ""; found = []; typing = false; model.changed(.weather) }
}

struct StockSections: View {
    @Environment(AppModel.self) private var model
    @State private var list = Store.tickers
    @State private var search = ""
    @State private var found: [Listing] = []
    @State private var message: String?
    @FocusState private var typing: Bool

    var body: some View {
        Section {
            ForEach(list, id: \.self) { s in
                let q = quote(s)
                HStack {
                    VStack(alignment: .leading) { Text(q?.short ?? s); Text(q?.name ?? "").font(.footnote).foregroundStyle(.secondary).lineLimit(1) }
                    Spacer()
                    if let q {
                        VStack(alignment: .trailing) { Text(q.priceText).monospacedDigit(); Text(q.changeText).font(.footnote).monospacedDigit().foregroundStyle(q.up ? .green : .red) }
                    }
                }
            }
            .onDelete { list.remove(atOffsets: $0); save() }
            .onMove { list.move(fromOffsets: $0, toOffset: $1); save() }
        } header: {
            HStack { Text("Your list"); Spacer(); EditButton().font(.footnote).textCase(nil) }
        } footer: { Text("Prices are unofficial data from Yahoo Finance. They may be delayed or stop working. Don't trade on them.") }
        Section("Add") {
            TextField("Company or symbol", text: $search).autocorrectionDisabled().textInputAutocapitalization(.never).focused($typing).accessibilityIdentifier("stock-search")
                .task(id: search) { await find() }
            ForEach(found) { f in
                Button { list.append(f.symbol); search = ""; found = []; typing = false; save() } label: {
                    HStack { VStack(alignment: .leading) { Text(f.symbol).foregroundStyle(Color.primary); Text(f.name).font(.footnote).foregroundStyle(Color.secondary) }; Spacer(); Image(systemName: "plus.circle") }
                }.disabled(list.contains(f.symbol))
            }
            if let message { Text(message).foregroundStyle(.secondary) }
        }
    }
    private func quote(_ s: String) -> Quote? { if case .stocks(let q, _)? = model.content[.stocks] { q.first { $0.symbol == s } } else { nil } }
    private func save() { Store.tickers = list; model.changed(.stocks) }
    private func find() async {
        message = nil
        let q = search.trimmingCharacters(in: .whitespaces)
        guard !q.isEmpty else { found = []; return }
        try? await Task.sleep(for: .milliseconds(350))
        if Task.isCancelled { return }
        message = "Searching"
        do { found = try await StockService.source.search(q); message = found.isEmpty ? "Nothing found" : nil }
        catch { if !Task.isCancelled { found = []; message = "Search is not available right now" } }
    }
}

struct CalendarSections: View {
    @Environment(AppModel.self) private var model
    @Environment(\.openURL) private var openURL
    @State private var all: [EKCalendar] = []
    @State private var on: Set<String> = []
    private var snap: CalendarSnapshot? { if case .calendar(let s)? = model.content[.calendar] { s } else { nil } }

    var body: some View {
        if let s = snap {
            switch s.access {
            case .notAsked:
                Section { Button("Allow calendar access") { Task { await CalendarService.requestAccess(); load(); model.changed(.calendar) } }.accessibilityIdentifier("allow-calendar") }
                    footer: { Text("Desk Widgets only reads your calendar. It never changes it.") }
            case .no:
                Section { Button("Open Settings") { openURL(URL(string: UIApplication.openSettingsURLString)!) } }
                    footer: { Text("Calendar access is off. In Settings, choose Calendars, then Full Access. iOS has no read-only choice, but this app never changes your calendar.") }
            case .yes:
                Section(s.state.title(s.now)) {
                    if s.events.isEmpty { Text("No events").foregroundStyle(.secondary) }
                    ForEach(Array(s.events.enumerated()), id: \.offset) { _, e in
                        NavigationLink(value: Route.event(e)) {
                            VStack(alignment: .leading, spacing: 2) {
                                Text(e.title)
                                Text(e.start.formatted(.dateTime.weekday(.abbreviated).month(.abbreviated).day()) + (e.allDay ? ", all day" : ", " + e.start.formatted(date: .omitted, time: .shortened))).font(.footnote).foregroundStyle(.secondary)
                            }
                        }
                    }
                }
                Section {
                    ForEach(all, id: \.calendarIdentifier) { c in
                        Toggle(isOn: Binding(get: { on.contains(c.calendarIdentifier) }, set: { v in
                            if v { on.insert(c.calendarIdentifier) } else { on.remove(c.calendarIdentifier) }
                            Store.calendars = Array(on); model.changed(.calendar)
                        })) { VStack(alignment: .leading) { Text(c.title); Text(c.source?.title ?? "").font(.footnote).foregroundStyle(.secondary) } }
                    }
                } header: { Text("Calendars shown") } footer: {
                    Text(all.contains(where: CalendarService.isGoogle) ? "Google calendars are chosen by default." : "To see Google Calendar here, open Settings, Apps, Calendar, Calendar Accounts, Add Account, Google, and turn on Calendars.")
                }
                .onAppear(perform: load)
            }
        }
    }
    private func load() { all = CalendarService.allCalendars(); on = Set(CalendarService.chosen().map(\.calendarIdentifier)) }
}

struct EventView: View {
    var e: Ev
    var body: some View {
        List {
            Section {
                Text(e.title).font(.title2.weight(.semibold))
                if e.allDay { Row(name: "All day", value: e.start.formatted(date: .complete, time: .omitted)) } else {
                    Row(name: "Starts", value: e.start.formatted(date: .abbreviated, time: .shortened)); Row(name: "Ends", value: e.end.formatted(date: .abbreviated, time: .shortened))
                }
                if !e.place.isEmpty { VStack(alignment: .leading) { Text("Where").font(.footnote).foregroundStyle(.secondary); Text(e.place).textSelection(.enabled) } }
                if !e.calendar.isEmpty { Row(name: "Calendar", value: e.calendar) }
            }
            if let j = e.join {
                Section { Link(destination: j) { Label("Join video call", systemImage: "video.fill").frame(maxWidth: .infinity) }.accessibilityIdentifier("join") } footer: { Text(j.host() ?? "") }
            }
            if !e.notes.isEmpty { Section("Notes") { Text(e.notes).textSelection(.enabled) } }
        }.navigationTitle("Event").navigationBarTitleDisplayMode(.inline)
    }
}
