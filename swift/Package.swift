// swift-tools-version: 6.2
import PackageDescription

let package = Package(
    name: "musikcore",
    platforms: [.macOS(.v14), .iOS(.v17)],
    products: [
        .library(name: "Musikcore", targets: ["Musikcore"]),
        .executable(name: "musikcore-swift", targets: ["Example"]),
    ],
    targets: [
        .systemLibrary(name: "CMusikcore", path: "bindings/CMusikcore"),
        .target(name: "Musikcore", dependencies: ["CMusikcore"], path: "bindings/Musikcore"),
        .executableTarget(name: "Example", dependencies: ["Musikcore"], path: "example"),
        .testTarget(name: "MusikcoreTests", dependencies: ["Musikcore"], path: "tests/MusikcoreTests"),
    ]
)
