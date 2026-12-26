import Foundation
import UIKit

struct PerfReading: Codable, Equatable {
    var date: Date, free: Int64, total: Int64, memUsed: Double, memTotal: Double
    /// nil if iOS gave no processor reading.
    var cpu: Double?
    var heat: String
    var usedShare: Double { total > 0 ? 1 - Double(free) / Double(total) : 0 }
    var memShare: Double { memTotal > 0 ? memUsed / memTotal : 0 }
}
struct SpeedResult: Codable, Equatable { var date: Date, down: Double, up: Double, delay: Double }
struct BatteryReading: Codable, Equatable {
    enum State: String, Codable { case charging, full, unplugged, unknown }
    var date: Date, level: Double, state: State, lowPower: Bool
    var alert: Int { state == .charging || state == .full ? 0 : level <= 0.105 ? 2 : level <= 0.205 ? 1 : 0 }
    var stateText: String {
        switch state { case .charging: "Charging"; case .full: "Fully charged"; case .unplugged: "Not charging"; case .unknown: "Charging unknown" }
    }
}

enum Device {
    /// Reads the phone now. The processor share is the average over `window` seconds.
    static func performance(window: Double = 0.4) async -> PerfReading {
        let a = cpuTicks()
        try? await Task.sleep(for: .seconds(window))
        let b = cpuTicks()
        var cpu: Double?
        if let a, let b {
            let busy = Double(b.busy &- a.busy), all = Double(b.all &- a.all)
            if all > 0 { cpu = min(1, max(0, busy / all)) }
        }
        let v = try? URL(fileURLWithPath: NSHomeDirectory()).resourceValues(forKeys: [.volumeAvailableCapacityForImportantUsageKey, .volumeTotalCapacityKey, .volumeAvailableCapacityKey])
        let important = v?.volumeAvailableCapacityForImportantUsage ?? 0
        let free = important > 0 ? important : Int64(v?.volumeAvailableCapacity ?? 0)
        let heat: String
        switch ProcessInfo.processInfo.thermalState {
        case .nominal: heat = "Normal"
        case .fair: heat = "Warm"
        case .serious: heat = "Hot"
        case .critical: heat = "Very hot"
        @unknown default: heat = "Unknown"
        }
        return PerfReading(date: .now, free: free, total: Int64(v?.volumeTotalCapacity ?? 0), memUsed: memoryUsed(),
                           memTotal: Double(ProcessInfo.processInfo.physicalMemory), cpu: cpu, heat: heat)
    }

    private static func cpuTicks() -> (busy: UInt64, all: UInt64)? {
        var info = host_cpu_load_info()
        var n = mach_msg_type_number_t(MemoryLayout<host_cpu_load_info>.stride / MemoryLayout<integer_t>.stride)
        let host = mach_host_self()
        defer { mach_port_deallocate(mach_task_self_, host) }
        let r = withUnsafeMutablePointer(to: &info) {
            $0.withMemoryRebound(to: integer_t.self, capacity: Int(n)) { host_statistics(host, HOST_CPU_LOAD_INFO, $0, &n) }
        }
        guard r == KERN_SUCCESS else { return nil }
        let t = info.cpu_ticks
        let busy = UInt64(t.0) + UInt64(t.1) + UInt64(t.3)
        return (busy, busy + UInt64(t.2))
    }

    /// Memory in use: active, wired and compressed pages. iOS has no official "used" figure, so this is an estimate.
    private static func memoryUsed() -> Double {
        var s = vm_statistics64()
        var n = mach_msg_type_number_t(MemoryLayout<vm_statistics64>.stride / MemoryLayout<integer_t>.stride)
        let host = mach_host_self()
        defer { mach_port_deallocate(mach_task_self_, host) }
        let r = withUnsafeMutablePointer(to: &s) {
            $0.withMemoryRebound(to: integer_t.self, capacity: Int(n)) { host_statistics64(host, HOST_VM_INFO64, $0, &n) }
        }
        guard r == KERN_SUCCESS else { return 0 }
        var page: vm_size_t = 0
        host_page_size(host, &page)
        return Double(UInt64(s.active_count) + UInt64(s.wire_count) + UInt64(s.compressor_page_count)) * Double(page)
    }

    /// nil when iOS gives no level, as in the Simulator.
    @MainActor static func battery() -> BatteryReading? {
        let d = UIDevice.current
        d.isBatteryMonitoringEnabled = true
        guard d.batteryLevel >= 0 else { return nil }
        let state: BatteryReading.State
        switch d.batteryState {
        case .charging: state = .charging
        case .full: state = .full
        case .unplugged: state = .unplugged
        default: state = .unknown
        }
        return BatteryReading(date: .now, level: Double(d.batteryLevel), state: state, lowPower: ProcessInfo.processInfo.isLowPowerModeEnabled)
    }
}

/// Measures the internet connection with Cloudflare's public speed test servers.
enum SpeedTest {
    static let base = "https://speed.cloudflare.com"
    static func run(progress: @escaping @MainActor (String) -> Void) async throws -> SpeedResult {
        let c = URLSessionConfiguration.ephemeral
        c.timeoutIntervalForRequest = 15
        c.requestCachePolicy = .reloadIgnoringLocalAndRemoteCacheData
        let s = URLSession(configuration: c)
        defer { s.invalidateAndCancel() }
        await progress("Measuring delay")
        var delays: [Double] = []
        for _ in 0..<6 { delays.append(try await time(s, URLRequest(url: URL(string: base + "/__down?bytes=0")!), upload: nil)) }
        delays.removeFirst() // the first one also opens the connection
        await progress("Measuring download")
        let down = try await rate(sizes: [1_000_000, 5_000_000, 10_000_000, 25_000_000]) { n in
            try await time(s, URLRequest(url: URL(string: base + "/__down?bytes=\(n)")!), upload: nil)
        }
        await progress("Measuring upload")
        let up = try await rate(sizes: [500_000, 2_000_000, 5_000_000, 10_000_000]) { n in
            var r = URLRequest(url: URL(string: base + "/__up")!)
            r.httpMethod = "POST"
            return try await time(s, r, upload: Data(count: n))
        }
        return SpeedResult(date: .now, down: down, up: up, delay: delays.sorted()[delays.count / 2] * 1000)
    }
    /// Uses bigger and bigger pieces until one takes over a second, and returns megabits per second.
    private static func rate(sizes: [Int], _ go: (Int) async throws -> Double) async throws -> Double {
        var best = 0.0
        for n in sizes {
            let sec = try await go(n)
            best = max(best, Double(n) * 8 / 1_000_000 / max(sec, 0.001))
            if sec > 1 { break }
        }
        return best
    }
    private static func time(_ s: URLSession, _ r: URLRequest, upload: Data?) async throws -> Double {
        let t = ContinuousClock.now
        let resp: URLResponse
        if let upload { resp = try await s.upload(for: r, from: upload).1 } else { resp = try await s.data(for: r).1 }
        guard (resp as? HTTPURLResponse)?.statusCode == 200 else { throw Problem("The speed test server is busy. Try again in a minute.") }
        let d = ContinuousClock.now - t
        return Double(d.components.seconds) + Double(d.components.attoseconds) / 1e18
    }
}
