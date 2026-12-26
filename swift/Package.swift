// swift-tools-version: 6.2
import Foundation
import PackageDescription

/* a macOS-only checkout can build without the iOS SDK. */
let root = URL(fileURLWithPath: #filePath).deletingLastPathComponent()
let artifacts = root.appendingPathComponent("Artifacts")
let frameworks =
    (try? FileManager.default.contentsOfDirectory(at: artifacts, includingPropertiesForKeys: nil))?
    .filter { $0.pathExtension == "xcframework" }
    .map { $0.deletingPathExtension().lastPathComponent }
    .sorted() ?? []

let package = Package(
    name: "musikcore",
    platforms: [.macOS(.v14), .iOS(.v17)],
    products: [
        .library(name: "musikcore", targets: ["musikcore"])
    ],
    targets: [
        .target(
            name: "musikcore_c",
            dependencies: frameworks.map { .target(name: $0, condition: .when(platforms: [.iOS])) },
            path: "bindings/musikcore_c",
            publicHeadersPath: ".",
            linkerSettings: [
                .linkedLibrary("musikcore", .when(platforms: [.macOS])),
                /* SwiftPM links every embedded binary. keep unreferenced plugins out of the
                app's load commands so musikcore can discover and load them at runtime. */
                .unsafeFlags(["-Xlinker", "-dead_strip_dylibs"], .when(platforms: [.iOS])),
            ]),
        .target(name: "musikcore", dependencies: ["musikcore_c"], path: "bindings/musikcore"),
    ]
)
for name in frameworks {
    package.targets.append(.binaryTarget(name: name, path: "Artifacts/\(name).xcframework"))
}

/* the example and test fixtures belong to the source checkout. */
if FileManager.default.fileExists(atPath: root.appendingPathComponent("example").path) {
    package.products.append(.executable(name: "musikcore-swift", targets: ["Example"]))
    package.targets.append(.executableTarget(name: "Example", dependencies: ["musikcore"], path: "example"))
    package.targets.append(
        .testTarget(
            name: "musikcoreTests", dependencies: ["musikcore", "musikcore_c"], path: "tests/musikcoreTests"))
}
