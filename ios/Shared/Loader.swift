import Foundation

/// Gets what one widget shows. Used by the widgets and by the app.
enum Loader {
    static func load(_ kind: Kind) async -> CardContent {
        switch kind {
        case .performance:
            let r = await Device.performance()
            // If iOS withholds a value here, the last saved reading is shown with its own time.
            if r.total > 0 && r.cpu != nil { Store.perf = r }
            return .performance(Store.perf ?? r, Store.speed)
        case .battery:
            if let r = await Device.battery() { Store.save(battery: r) }
            return .battery(Store.battery, Store.batteryLog)
        case .weather:
            do {
                let place = try await WeatherService.currentPlace()
                do {
                    let w = try await WeatherService.fetch(place, fahrenheit: Store.units.isF)
                    Store.weather = w
                    return .weather(w, nil)
                } catch {
                    // Only fall back to a saved forecast for the same place and units.
                    if let w = Store.weather, w.place == place.name, w.fahrenheit == Store.units.isF { return .weather(w, "Offline") }
                    return .weather(nil, "Weather not available")
                }
            } catch { return .weather(nil, error.localizedDescription) }
        case .stocks:
            let s = Store.tickers
            if s.isEmpty { return .stocks([], nil) }
            do {
                let q = try await StockService.fetch(s)
                Store.quotes = q
                return .stocks(q, nil)
            } catch {
                let old = Store.quotes.filter { s.contains($0.symbol) }
                return .stocks(old, "Prices not available")
            }
        case .calendar:
            return .calendar(CalendarService.snapshot())
        }
    }
}
