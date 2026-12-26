import XCTest

@MainActor
final class AppTests: XCTestCase {
    private func launch(remote: Bool) throws -> XCUIApplication {
        continueAfterFailure = false
        let env = ProcessInfo.processInfo.environment
        guard let port = env["MUSIKCORE_TEST_PORT"], let audio = env["MUSIKCORE_TEST_AUDIO_PORT"],
            let password = env["MUSIKCORE_TEST_PASSWORD"]
        else { throw XCTSkip("Launch via swift/script/simulator.js with the isolated server.") }

        let app = XCUIApplication()
        app.launchEnvironment = [
            "MUSIKCORE_HOST": "127.0.0.1", "MUSIKCORE_PORT": port, "MUSIKCORE_AUDIO_PORT": audio,
            "MUSIKCORE_PASSWORD": password, "MUSIKCORE_REMOTE": remote ? "1" : "0",
        ]
        app.launch()
        XCTAssertTrue(app.buttons["artwork"].waitForExistence(timeout: 10))
        return app
    }

    func testStreamAndDisconnect() throws {
        let app = try launch(remote: false)
        app.buttons["Tracks"].tap()
        let first = app.buttons.matching(NSPredicate(format: "label BEGINSWITH 'First'")).firstMatch
        XCTAssertTrue(first.waitForExistence(timeout: 10))
        first.tap()
        let pause = app.buttons["Pause"]
        XCTAssertTrue(pause.waitForExistence(timeout: 5))
        pause.tap()
        XCTAssertTrue(app.buttons["Play"].waitForExistence(timeout: 3))
        app.buttons["nowPlaying"].tap()
        XCTAssertTrue(app.navigationBars["Queue"].waitForExistence(timeout: 3))
        let second = app.buttons.matching(NSPredicate(format: "label CONTAINS 'Second'")).firstMatch
        XCTAssertTrue(second.waitForExistence(timeout: 4))
        app.buttons["Close"].tap()
        XCTAssertTrue(app.navigationBars["Queue"].waitForNonExistence(timeout: 3))
        XCTAssertTrue(app.navigationBars["Library"].waitForExistence(timeout: 3))
        XCTAssertTrue(first.exists)
        disconnect(app)
        /* start with no saved login or environment overrides. */
        app.launchEnvironment = [:]
        app.launch()
        let port = app.textFields["Library port"]
        XCTAssertTrue(port.waitForExistence(timeout: 8))
        XCTAssertTrue(app.textFields["Audio port"].exists)
        XCTAssertEqual(app.switches["Use TLS"].firstMatch.value as? String, "0")
        port.tap()
        port.typeText("65536")
        XCTAssertTrue(
            app.staticTexts["Enter a port between 1 and 65535 or leave it blank."].waitForExistence(
                timeout: 3))
    }

    func testSearchAndRemoteControl() throws {
        let app = try launch(remote: true)
        app.buttons["Tracks"].tap()
        let first = app.buttons.matching(NSPredicate(format: "label BEGINSWITH 'First'")).firstMatch
        XCTAssertTrue(first.waitForExistence(timeout: 10))
        let search = app.searchFields.firstMatch
        XCTAssertTrue(search.waitForExistence(timeout: 3))
        search.tap()
        search.typeText("Second\n")
        XCTAssertTrue(app.keyboards.firstMatch.waitForNonExistence(timeout: 4))
        XCTAssertTrue(first.waitForNonExistence(timeout: 4))
        let second = app.buttons.matching(NSPredicate(format: "label BEGINSWITH 'Second'")).firstMatch
        XCTAssertTrue(second.waitForExistence(timeout: 5))
        second.tap()
        let pause = app.buttons["Pause"]
        XCTAssertTrue(pause.waitForExistence(timeout: 5))
        pause.tap()
        XCTAssertTrue(app.buttons["Play"].waitForExistence(timeout: 3))
        /* end the search to restore the navigation bar. */
        app.buttons["Close"].tap()
        disconnect(app)

        /* reconnecting should find the same paused track on the server. */
        app.launch()
        XCTAssertTrue(app.staticTexts["Second"].waitForExistence(timeout: 10))
        XCTAssertTrue(app.buttons["Play"].waitForExistence(timeout: 3))
        disconnect(app)
    }

    func testHomeAndBrowse() throws {
        let app = try launch(remote: false)
        app.buttons["Play"].tap()
        XCTAssertTrue(app.buttons["Pause"].waitForExistence(timeout: 6))
        let phone = app.segmentedControls.buttons["Phone"]
        let server = app.segmentedControls.buttons["Server"]
        server.tap()
        XCTAssertTrue(server.isSelected)
        phone.tap()
        XCTAssertTrue(phone.isSelected)
        XCTAssertTrue(app.buttons["Play"].waitForExistence(timeout: 5))
        app.buttons["artwork"].tap()
        XCTAssertTrue(app.navigationBars["Queue"].waitForExistence(timeout: 3))
        let queued = app.buttons.matching(NSPredicate(format: "label CONTAINS 'First'")).firstMatch
        XCTAssertTrue(queued.waitForExistence(timeout: 4))
        app.buttons["Close"].tap()
        XCTAssertTrue(app.navigationBars["Queue"].waitForNonExistence(timeout: 4))

        app.buttons["Artists"].tap()
        let artist = app.buttons["Artist"]
        XCTAssertTrue(artist.waitForExistence(timeout: 5))
        artist.tap()
        XCTAssertTrue(app.navigationBars["Artist"].waitForExistence(timeout: 4))
        let album = app.buttons["Album"]
        XCTAssertTrue(album.waitForExistence(timeout: 5))
        album.tap()
        XCTAssertTrue(app.navigationBars["Album"].waitForExistence(timeout: 4))
        XCTAssertTrue(queued.waitForExistence(timeout: 4))
        disconnect(app)
    }

    private func disconnect(_ app: XCUIApplication) {
        XCTAssertTrue(app.buttons["Settings"].waitForExistence(timeout: 3))
        app.buttons["Settings"].tap()
        let disconnect = app.buttons["Disconnect"]
        XCTAssertTrue(disconnect.waitForExistence(timeout: 3))
        disconnect.tap()
        XCTAssertTrue(app.buttons["Connect"].waitForExistence(timeout: 5))
    }
}
