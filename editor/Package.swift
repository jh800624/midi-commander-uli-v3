// swift-tools-version: 5.10
import PackageDescription

let package = Package(
    name: "MIDICommanderULIEditor",
    platforms: [.macOS(.v13)],
    products: [
        .library(name: "MIDICommanderCore", targets: ["MIDICommanderCore"]),
        .executable(name: "MIDICommanderULIEditor", targets: ["MIDICommanderULIEditor"])
    ],
    targets: [
        .target(name: "MIDICommanderCore"),
        .executableTarget(name: "MIDICommanderULIEditor", dependencies: ["MIDICommanderCore"]),
        .testTarget(name: "MIDICommanderCoreTests", dependencies: ["MIDICommanderCore"])
    ]
)
