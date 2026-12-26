import Foundation

struct Quote: Codable, Equatable, Identifiable {
    var symbol: String, name: String, price: Double, previous: Double, day: [Double], date: Date
    var id: String { symbol }
    var change: Double { previous > 0 ? (price - previous) / previous * 100 : 0 }
    var up: Bool { change >= 0 }
    var priceText: String { price.formatted(.number.grouping(.automatic).precision(.fractionLength(price >= 1000 ? 0 : 2))) }
    var changeText: String { (up ? "+" : "−") + abs(change).formatted(.number.precision(.fractionLength(2))) + "%" }
    /// Short enough for a widget row.
    var short: String { ["^GSPC": "S&P 500", "^IXIC": "Nasdaq", "^DJI": "Dow Jones"][symbol] ?? symbol }
}

struct Listing: Identifiable, Equatable { var symbol: String, name: String; var id: String { symbol } }

/// Where prices come from. To replace Yahoo Finance, write another type with these two
/// functions and change the one line `StockService.source`. Nothing else has to change.
protocol QuoteSource: Sendable {
    func quote(_ symbol: String) async throws -> Quote
    func search(_ text: String) async throws -> [Listing]
}

enum StockService {
    static let source: any QuoteSource = YahooSource()

    /// Quotes in the person's order. One that fails keeps its last saved price; if all fail, it throws.
    static func fetch(_ symbols: [String]) async throws -> [Quote] {
        let old = Dictionary(Store.quotes.map { ($0.symbol, $0) }, uniquingKeysWith: { a, _ in a })
        let new = await withTaskGroup(of: Quote?.self) { g in
            for s in symbols { g.addTask { try? await source.quote(s) } }
            var out: [String: Quote] = [:]
            for await q in g { if let q { out[q.symbol] = q } }
            return out
        }
        if new.isEmpty && !symbols.isEmpty { throw Problem("Prices not available") }
        return symbols.compactMap { new[$0] ?? old[$0] }
    }
}

/// Yahoo Finance's unofficial data. It has no agreement behind it and could stop at any time.
struct YahooSource: QuoteSource {
    private struct Chart: Decodable {
        struct Body: Decodable { var result: [Result]? }
        struct Result: Decodable { var meta: Meta; var indicators: Indicators }
        struct Meta: Decodable { var symbol: String; var regularMarketPrice: Double?; var chartPreviousClose, previousClose: Double?; var shortName, longName: String?; var regularMarketTime: Double? }
        struct Indicators: Decodable { var quote: [Closes] }
        struct Closes: Decodable { var close: [Double?]? }
        var chart: Body
    }
    private struct Found: Decodable { struct Q: Decodable { var symbol: String?; var shortname, longname: String? }; var quotes: [Q] }

    func quote(_ symbol: String) async throws -> Quote {
        let s = symbol.addingPercentEncoding(withAllowedCharacters: .alphanumerics) ?? symbol
        return try Self.decode(await Net.data(URL(string: "https://query1.finance.yahoo.com/v8/finance/chart/\(s)?range=1d&interval=5m")!), symbol: symbol)
    }
    static func decode(_ data: Data, symbol: String) throws -> Quote {
        guard let r = try JSONDecoder().decode(Chart.self, from: data).chart.result?.first, let price = r.meta.regularMarketPrice else { throw Problem("No price for \(symbol)") }
        let day = r.indicators.quote.first?.close?.compactMap { $0 } ?? []
        return Quote(symbol: symbol, name: r.meta.shortName ?? r.meta.longName ?? symbol, price: price,
                     previous: r.meta.previousClose ?? r.meta.chartPreviousClose ?? price, day: day,
                     date: r.meta.regularMarketTime.map { Date(timeIntervalSince1970: $0) } ?? .now)
    }
    func search(_ text: String) async throws -> [Listing] {
        var c = URLComponents(string: "https://query1.finance.yahoo.com/v1/finance/search")!
        c.queryItems = [.init(name: "q", value: text), .init(name: "quotesCount", value: "10"), .init(name: "newsCount", value: "0")]
        return try JSONDecoder().decode(Found.self, from: await Net.data(c.url!)).quotes.compactMap { q in
            q.symbol.map { Listing(symbol: $0, name: q.shortname ?? q.longname ?? $0) }
        }
    }
}
