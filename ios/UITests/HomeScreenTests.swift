import UIKit
import XCTest

/// Drives the real Simulator: the app's screens, then real widgets on the real Home Screen.
@MainActor final class HomeScreenTests: XCTestCase {
    let app = XCUIApplication(), home = XCUIApplication(bundleIdentifier: "com.apple.springboard")
    override func setUp() { continueAfterFailure = true; try? FileManager.default.createDirectory(atPath: "/tmp/deskshots", withIntermediateDirectories: true) }
    func shot(_ n: String) { try? UIImage(data: XCUIScreen.main.screenshot().pngRepresentation)?.jpegData(compressionQuality: 0.7)?.write(to: URL(fileURLWithPath: "/tmp/deskshots/ui-\(n).jpg")) }

    func test1App() {
        app.launch()
        XCTAssert(app.buttons["open-performance"].waitForExistence(timeout: 20)); sleep(5); shot("app-home")
        app.buttons["look-daylight"].tap(); sleep(1); shot("app-daylight")
        for k in ["performance", "battery", "weather", "stocks", "calendar"] {
            openCard(k); sleep(2); shot("app-\(k)")
            XCTAssert(app.navigationBars[k.capitalized].waitForExistence(timeout: 8), "\(k) did not open")
            app.swipeUp(); sleep(1); shot("app-\(k)-2")
        }
        openCard("performance")
        let test = app.buttons["Test speed"].firstMatch
        for _ in 0..<3 where !test.isHittable { app.swipeUp() }
        test.tap(); sleep(25); shot("app-speed")
        XCTAssert(app.descendants(matching: .any).matching(NSPredicate(format: "label CONTAINS 'Mbps'")).firstMatch.exists, "no speed result")
        openCard("stocks")
        let add = app.textFields["stock-search"]
        for _ in 0..<4 where !add.isHittable { app.swipeUp() }
        add.tap(); add.typeText("NVDA")
        let nv = app.buttons.matching(NSPredicate(format: "label BEGINSWITH 'NVDA'")).firstMatch
        XCTAssert(nv.waitForExistence(timeout: 20), "stock search found nothing"); shot("app-stock-search")
        if nv.exists { nv.tap(); sleep(5); app.swipeDown(); sleep(1); shot("app-stock-added") }
        openCard("weather"); app.swipeUp()
        let f = app.textFields["city-search"]
        if f.waitForExistence(timeout: 5) {
            f.tap(); f.typeText("Austin")
            let hit = app.staticTexts["Texas, United States"].firstMatch
            XCTAssert(hit.waitForExistence(timeout: 40)); shot("app-city"); if hit.exists { hit.tap() }; sleep(4); app.swipeDown(); shot("app-austin")
        } else { XCTFail("no city search") }
    }

    /// Puts the medium size of all five widgets on the Home Screen.
    func test2Widgets() {
        XCUIDevice.shared.press(.home); sleep(2)
        for i in 0..<5 { add(i) }
        sleep(10)
        for i in 0..<4 { shot("home-\(i)"); home.swipeLeft(); sleep(2) }
    }
    /// Taps real widgets, with the app closed and with it open, and checks which screen opens.
    func test3TapsOpenTheRightScreen() {
        findCalendar(); app.terminate(); sleep(2)
        for (text, title) in [("May be delayed", "Stocks"), ("Feels", "Weather"), ("Design review", "Event")] {
            findCalendar()
            let t = home.staticTexts.matching(NSPredicate(format: "label BEGINSWITH %@", text)).allElementsBoundByIndex.first { $0.isHittable }
            guard let t else { shot("fail-tap-\(title)"); XCTFail("\(text) not on screen"); continue }
            t.tap()
            XCTAssert(app.navigationBars[title].waitForExistence(timeout: 20), "\(title) did not open"); sleep(2); shot("tap-\(text)")
            if text == "Design review" { XCTAssert(app.descendants(matching: .any)["join"].firstMatch.exists, "no Join button") }
        }
    }
    /// Taps the calendar widget's own buttons, then gives one widget its own look.
    func test4ButtonsAndOwnLook() {
        app.launch(); _ = app.buttons["look-daylight"].waitForExistence(timeout: 20); app.buttons["look-daylight"].tap(); sleep(3)
        findCalendar()
        let week = home.buttons["Week"].firstMatch
        guard week.waitForExistence(timeout: 5) else { shot("fail-week"); return XCTFail("calendar buttons not found") }
        week.tap(); sleep(9); shot("cal-week")
        home.buttons["Forward"].firstMatch.tap(); sleep(9); shot("cal-week-next")
        home.buttons["Month"].firstMatch.tap(); sleep(9); shot("cal-month")
        home.buttons["Day"].firstMatch.tap(); sleep(9); home.buttons["Today"].firstMatch.tap(); sleep(9); shot("cal-today")
        week.press(forDuration: 1.6); sleep(2); shot("cal-menu")
        let edit = home.buttons["Edit Widget"].firstMatch
        guard edit.waitForExistence(timeout: 5) else { return XCTFail("no Edit Widget") }
        edit.tap()
        _ = home.descendants(matching: .any).matching(NSPredicate(format: "label CONTAINS 'Same as the app'")).firstMatch.waitForExistence(timeout: 60); shot("edit-1")
        let row = home.buttons.matching(NSPredicate(format: "label CONTAINS 'Same as the app'")).firstMatch
        let cell = home.staticTexts["Same as the app"].firstMatch
        if row.exists { row.tap() } else if cell.exists { cell.tap() } else { try? home.debugDescription.write(toFile: "/tmp/deskshots/tree-edit.txt", atomically: true, encoding: .utf8); return XCTFail("no look setting") }
        sleep(2); shot("edit-2")
        let look = home.buttons.matching(NSPredicate(format: "label CONTAINS 'Phosphor'")).firstMatch
        if look.waitForExistence(timeout: 5) { look.tap() } else { home.staticTexts["Phosphor"].firstMatch.tap() }
        sleep(3); shot("edit-3")
        home.coordinate(withNormalizedOffset: .init(dx: 0.5, dy: 0.95)).tap(); sleep(4); findCalendar()
        var waited = 0
        while brightness(0.85, 0.25) > 0.3 && waited < 120 { sleep(5); waited += 5 }
        shot("own-look"); print("LOOK changed after \(waited) s")
        XCTAssertLessThan(brightness(0.85, 0.25), 0.3, "calendar did not turn to Phosphor")
    }
    /// The other way to give one kind of widget its own look: in the app.
    func test6OwnLookFromTheApp() {
        openCard("stocks")
        let p = app.descendants(matching: .any)["own-look"].firstMatch
        for _ in 0..<6 where !(p.exists && p.isHittable) { app.swipeUp() }
        p.tap(); sleep(2)
        app.buttons.matching(NSPredicate(format: "label CONTAINS 'Blueprint'")).firstMatch.tap(); sleep(3); shot("app-own-look")
        XCUIDevice.shared.press(.home); sleep(3); findCalendar(); sleep(20); shot("own-look-app")
        XCUIDevice.shared.press(.home)
    }
    /// Switches the Home Screen to Clear, then to Tinted.
    func test7ClearAndTinted() {
        findCalendar()
        for style in ProcessInfo.processInfo.isOperatingSystemAtLeast(.init(majorVersion: 26, minorVersion: 0, patchVersion: 0)) ? ["Clear", "Tinted"] : ["Tinted"] {
            home.coordinate(withNormalizedOffset: .init(dx: 0.5, dy: 0.80)).press(forDuration: 2.2); sleep(1)
            home.buttons["Edit"].firstMatch.tap(); sleep(1)
            let c = home.buttons["Customize"].firstMatch
            guard c.waitForExistence(timeout: 5) else { shot("fail-customize"); return XCTFail("no Customize") }
            c.tap(); sleep(2)
            let b = home.buttons.matching(NSPredicate(format: "label CONTAINS %@", style)).firstMatch
            if b.waitForExistence(timeout: 5) { b.tap() } else { shot("fail-\(style)"); try? home.debugDescription.write(toFile: "/tmp/deskshots/tree-style.txt", atomically: true, encoding: .utf8) }
            sleep(2)
            home.coordinate(withNormalizedOffset: .init(dx: 0.5, dy: 0.2)).tap(); sleep(1)
            XCUIDevice.shared.press(.home); sleep(3); XCUIDevice.shared.press(.home); sleep(6); home.swipeLeft(); sleep(6); shot("style-\(style)")
            if !home.buttons["Week"].firstMatch.isHittable { try? home.debugDescription.write(toFile: "/tmp/deskshots/tree-style-\(style).txt", atomically: true, encoding: .utf8) }
            home.swipeLeft(); sleep(4); shot("style-\(style)-2"); findCalendar()
        }
    }

    /// Opens a card from the app's main screen.
    func openCard(_ k: String) {
        app.terminate(); app.launch()
        let b = app.buttons["open-\(k)"].firstMatch
        XCTAssert(b.waitForExistence(timeout: 20))
        for _ in 0..<4 where !b.isHittable { app.swipeUp() }
        sleep(1); b.tap()
    }
    /// How light one spot of the screen is, from 0 to 1.
    func brightness(_ x: Double, _ y: Double) -> Double {
        guard let i = XCUIScreen.main.screenshot().image.cgImage, let c = i.cropping(to: CGRect(x: Double(i.width) * x, y: Double(i.height) * y, width: 6, height: 6)) else { return 1 }
        var p = [UInt8](repeating: 0, count: 4)
        let ctx = CGContext(data: &p, width: 1, height: 1, bitsPerComponent: 8, bytesPerRow: 4, space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)
        ctx?.draw(c, in: CGRect(x: 0, y: 0, width: 1, height: 1))
        return (Double(p[0]) + Double(p[1]) + Double(p[2])) / 765
    }
    func allow() { let a = home.buttons["Allow"].firstMatch; if a.waitForExistence(timeout: 2) { a.tap(); sleep(1) } }
    func findCalendar() {
        XCUIDevice.shared.press(.home); sleep(2); XCUIDevice.shared.press(.home); sleep(2)
        for _ in 0..<2 {
            for _ in 0..<4 { if home.buttons["Week"].firstMatch.isHittable { return }; home.swipeLeft(); sleep(3) }
            XCUIDevice.shared.press(.home); sleep(4)
        }
    }
    /// Adds the medium size of widget number `i` through the widget gallery.
    func add(_ i: Int) {
        allow()
        home.coordinate(withNormalizedOffset: .init(dx: 0.5, dy: 0.80)).press(forDuration: 2.2); sleep(1)
        let edit = home.buttons["Edit"].firstMatch
        if edit.waitForExistence(timeout: 5) { edit.tap(); sleep(1) }
        let addW = home.buttons["Add Widget"].firstMatch
        guard addW.waitForExistence(timeout: 5) else { shot("fail-add-\(i)"); return XCTFail("no Add Widget button") }
        addW.tap(); sleep(2)
        let search = home.searchFields.matching(NSPredicate(format: "identifier != %@", "dewey-search-field")).firstMatch
        guard search.waitForExistence(timeout: 10) else { shot("fail-search-\(i)"); return XCTFail("no gallery search") }
        search.tap(); search.typeText("Desk Widgets"); sleep(3)
        let row = home.cells.matching(NSPredicate(format: "label CONTAINS 'Desk Widgets'")).firstMatch
        let alt = home.staticTexts.matching(NSPredicate(format: "label == 'Desk Widgets'")).firstMatch
        if row.exists { row.tap() } else if alt.exists { alt.tap() } else { shot("fail-row-\(i)"); return XCTFail("widget not in gallery") }
        sleep(2)
        for _ in 0..<(i * 3 + 1) {
            home.coordinate(withNormalizedOffset: .init(dx: 0.8, dy: 0.6)).press(forDuration: 0.02, thenDragTo: home.coordinate(withNormalizedOffset: .init(dx: 0.15, dy: 0.6)), withVelocity: .fast, thenHoldForDuration: 0)
            usleep(700_000)
        }
        sleep(1); shot("gallery-\(i)")
        let ok = home.buttons.matching(NSPredicate(format: "label CONTAINS 'Add Widget'")).allElementsBoundByIndex.last { $0.isHittable }
        guard let ok else { shot("fail-ok-\(i)"); return XCTFail("no add button") }
        ok.tap(); sleep(2)
        allow()
        if home.buttons["Done"].firstMatch.exists { home.buttons["Done"].firstMatch.tap() } else { XCUIDevice.shared.press(.home) }
        sleep(1); allow()
    }
}
