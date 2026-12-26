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
            app.open(URL(string: "deskwidgets://\(k)")!); sleep(3); shot("app-\(k)")
            app.swipeUp(); sleep(1); shot("app-\(k)-2")
        }
        app.open(URL(string: "deskwidgets://weather")!); sleep(1); app.swipeUp()
        let f = app.textFields["city-search"]
        if f.waitForExistence(timeout: 5) {
            f.tap(); f.typeText("Austin")
            let hit = app.staticTexts["Texas, United States"].firstMatch
            XCTAssert(hit.waitForExistence(timeout: 15)); shot("app-city"); hit.tap(); sleep(4); app.swipeDown(); shot("app-austin")
        } else { XCTFail("no city search") }
    }

    func test2Widgets() {
        XCUIDevice.shared.press(.home); sleep(2)
        XCUIDevice.shared.press(.home); sleep(2)
        home.swipeLeft(); sleep(1)
        for i in 0..<5 { add(i) }
        sleep(12); shot("home-1"); home.swipeLeft(); sleep(3); shot("home-2"); home.swipeLeft(); sleep(3); shot("home-3")
    }
    /// Adds the medium size of widget number `i` through the widget gallery.
    func add(_ i: Int) {
        home.coordinate(withNormalizedOffset: .init(dx: 0.5, dy: 0.80)).press(forDuration: 2.2); sleep(1)
        let edit = home.buttons["Edit"]
        if edit.waitForExistence(timeout: 5) { edit.tap(); sleep(1) }
        let addW = home.buttons["Add Widget"].firstMatch
        guard addW.waitForExistence(timeout: 5) else { shot("fail-add-\(i)"); return XCTFail("no Add Widget button") }
        addW.tap(); sleep(2)
        let search = home.searchFields.firstMatch
        guard search.waitForExistence(timeout: 10) else { shot("fail-search-\(i)"); return XCTFail("no gallery search") }
        search.tap(); search.typeText("Desk Widgets"); sleep(3)
        if i == 0 { shot("gallery-search") }
        let row = home.cells.matching(NSPredicate(format: "label CONTAINS 'Desk Widgets'")).firstMatch
        let alt = home.staticTexts.matching(NSPredicate(format: "label == 'Desk Widgets'")).firstMatch
        if row.exists { row.tap() } else if alt.exists { alt.tap() } else { shot("fail-row-\(i)"); try? home.debugDescription.write(toFile: "/tmp/deskshots/tree-row.txt", atomically: true, encoding: .utf8); return XCTFail("widget not in gallery") }
        sleep(2)
        for _ in 0..<(i * 3 + 1) { home.coordinate(withNormalizedOffset: .init(dx: 0.85, dy: 0.5)).press(forDuration: 0.05, thenDragTo: home.coordinate(withNormalizedOffset: .init(dx: 0.1, dy: 0.5))); usleep(500_000) }
        sleep(1); shot("gallery-\(i)")
        let ok = home.buttons.matching(NSPredicate(format: "label CONTAINS 'Add Widget'")).allElementsBoundByIndex.last { $0.isHittable }
        guard let ok else { shot("fail-ok-\(i)"); return XCTFail("no add button") }
        ok.tap(); sleep(2)
        if home.buttons["Done"].exists { home.buttons["Done"].tap() } else { XCUIDevice.shared.press(.home) }
        sleep(1)
    }
}
