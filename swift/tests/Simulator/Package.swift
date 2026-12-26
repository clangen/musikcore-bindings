// swift-tools-version: 6.2
import PackageDescription

/* consume the same local product that an iPhone app adds in Xcode. */
let package = Package(
    name: "StreamingCheck",
    platforms: [.iOS(.v17)],
    dependencies: [.package(name: "musikcore", path: "../..")],
    targets: [
        .executableTarget(
            name: "Streaming",
            dependencies: [.product(name: "musikcore", package: "musikcore")],
            path: ".")
    ]
)
