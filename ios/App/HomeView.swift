import SwiftUI

/// A widget face drawn inside the app at its Home Screen proportions.
struct CardPreview: View {
    var look: Look, kind: Kind, size: CardSize, content: CardContent?
    var body: some View {
        let shape = RoundedRectangle(cornerRadius: 24, style: .continuous)
        ZStack {
            CardBackground(t: Theme(look: look, kind: kind, alert: content?.alert ?? 0))
            if let content { WidgetCard(look: look, kind: kind, size: size, content: content) } else { ProgressView().tint(Theme(look: look, kind: kind).ink) }
        }
        .aspectRatio(size == .small ? 1 : size == .medium ? 338 / 158 : 338 / 354, contentMode: .fit)
        .containerShape(shape).clipShape(shape)
        .overlay(shape.strokeBorder(.primary.opacity(0.08)))
        .frame(maxWidth: 420)
    }
}

struct HomeView: View {
    @Environment(AppModel.self) private var model
    var body: some View {
        @Bindable var model = model
        NavigationStack(path: $model.path) {
            ScrollView {
                VStack(spacing: 18) {
                    ScrollView(.horizontal, showsIndicators: false) {
                        HStack(spacing: 12) {
                            ForEach(Look.allCases) { l in
                                Button { model.look = l } label: {
                                    VStack(spacing: 6) {
                                        CardPreview(look: l, kind: .battery, size: .small, content: Sample.content(.battery))
                                            .frame(width: 158, height: 158).scaleEffect(0.6).frame(width: 95, height: 95)
                                            .overlay(RoundedRectangle(cornerRadius: 18, style: .continuous).stroke(model.look == l ? Color.accentColor : .clear, lineWidth: 3).padding(-3))
                                        Text(l.name).font(.footnote.weight(model.look == l ? .semibold : .regular)).foregroundStyle(.primary)
                                    }
                                }
                                .buttonStyle(.plain)
                                .accessibilityLabel("\(l.name) look").accessibilityAddTraits(model.look == l ? .isSelected : [])
                                .accessibilityIdentifier("look-\(l.rawValue)")
                            }
                        }.padding(.horizontal, 20).padding(.vertical, 4)
                    }
                    ForEach(Kind.allCases) { k in
                        NavigationLink(value: Route.kind(k)) {
                            CardPreview(look: model.look(for: k), kind: k, size: .medium, content: model.content[k]).allowsHitTesting(false)
                                // The preview's own buttons stay asleep; this layer takes the tap.
                                .overlay(Color.clear.contentShape(Rectangle()))
                        }
                        .buttonStyle(.plain).accessibilityLabel(k.name).accessibilityIdentifier("open-\(k.rawValue)")
                        .padding(.horizontal, 20)
                    }
                    if !Store.isShared {
                        Label("Shared storage is missing, so widgets can't see your settings. Check the App Group step in the setup guide.", systemImage: "exclamationmark.triangle")
                            .font(.footnote).foregroundStyle(.secondary).padding(.horizontal, 20)
                    }
                }.padding(.bottom, 30)
            }
            .background(Color(.systemGroupedBackground))
            .navigationTitle("Desk Widgets")
            .toolbar { NavigationLink(value: Route.help) { Label("How to add widgets", systemImage: "questionmark.circle") } }
            .refreshable { await model.refreshAll() }
            .navigationDestination(for: Route.self) { r in
                switch r {
                case .kind(let k): DetailView(kind: k)
                case .event(let e): EventView(e: e)
                case .help: HelpView()
                }
            }
        }
    }
}

struct HelpView: View {
    var body: some View {
        List {
            Section("Add a widget") {
                Text("1. Touch and hold an empty part of your Home Screen.")
                Text("2. Tap Edit at the top, then Add Widget.")
                Text("3. Search for Desk Widgets.")
                Text("4. Swipe to the widget and size you want, then tap Add Widget.")
            }
            Section("Give one widget its own look") {
                Text("Touch and hold the widget, tap Edit Widget, then choose a look.")
            }
            Section("See your wallpaper through a widget") {
                Text("On iOS 26 or later, touch and hold the Home Screen, tap Edit, then Customize, and choose Clear. iOS then makes every widget and icon real glass. The Clear Glass look is made for this.")
            }
            Section("Why a widget can be a little behind") {
                Text("iOS decides when widgets refresh, often every 15 to 60 minutes. Each one shows when it was updated. For live numbers, open the app.")
            }
            Section("Privacy") {
                Text("There are no accounts, ads or tracking. Your data stays on this iPhone. The app only contacts Open-Meteo for weather and city search, Yahoo Finance for the stocks you list or search for, and Cloudflare when you run a speed test. Your location is rounded to about 1 km before it is sent to Open-Meteo.")
                Link("Weather data by Open-Meteo.com", destination: URL(string: "https://open-meteo.com/")!)
            }
        }.navigationTitle("Help").navigationBarTitleDisplayMode(.inline)
    }
}
