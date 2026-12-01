import Foundation

public enum MessageMode: UInt8, CaseIterable, Codable { case cc = 0, pc = 1, clock = 2 }
public enum HoldMode: UInt8, CaseIterable, Codable { case disabled = 0, cc = 1, pc = 2 }
public enum HoldTime: UInt8, CaseIterable, Codable { case ms500 = 0, ms1000 = 1, ms2000 = 2
    public var label: String { ["500 ms", "1 秒", "2 秒"][Int(rawValue)] }
}
public struct Action: Equatable, Codable {
    public var mode: MessageMode; public var number: UInt8; public var toggle: Bool; public var channel: UInt8
    public init(mode: MessageMode = .cc, number: UInt8 = 0, toggle: Bool = false, channel: UInt8 = 0) { self.mode = mode; self.number = number; self.toggle = toggle; self.channel = channel }
}
public struct KeyMapping: Equatable, Codable {
    public var a: Action; public var holdMode: HoldMode; public var holdNumber: UInt8; public var holdToggle: Bool; public var holdChannel: UInt8; public var holdTime: HoldTime
    public init(a: Action = .init(), holdMode: HoldMode = .disabled, holdNumber: UInt8 = 0, holdToggle: Bool = false, holdChannel: UInt8 = 0, holdTime: HoldTime = .ms2000) { self.a = a; self.holdMode = holdMode; self.holdNumber = holdNumber; self.holdToggle = holdToggle; self.holdChannel = holdChannel; self.holdTime = holdTime }
}
public struct Profile: Equatable, Codable {
    public var exp1: UInt8; public var exp2: UInt8; public var keys: [KeyMapping]
    public init(exp1: UInt8 = 0, exp2: UInt8 = 0, keys: [KeyMapping] = Array(repeating: KeyMapping(), count: 10)) { self.exp1 = exp1; self.exp2 = exp2; self.keys = keys }
}
public struct EditorConfiguration: Equatable, Codable {
    public var profiles: [Profile]
    public init(profiles: [Profile] = [Profile(), Profile()]) { self.profiles = profiles }
    public static let byteCount = 184
    public static let chunkCount = 12
    public func encoded() throws -> [UInt8] {
        guard profiles.count == 2, profiles.allSatisfy({ $0.keys.count == 10 }) else { throw ULIProtocolError.malformed }
        var result: [UInt8] = []
        for p in profiles {
            result += [p.exp1, p.exp2]
            for k in p.keys { result += [k.a.mode.rawValue, k.a.number, k.a.toggle ? 1 : 0, k.a.channel, k.holdMode.rawValue, k.holdNumber, k.holdToggle ? 1 : 0, k.holdChannel, k.holdTime.rawValue] }
        }
        guard result.count == Self.byteCount, result.allSatisfy({ $0 < 128 }) else { throw ULIProtocolError.malformed }; return result
    }
    public init(raw: [UInt8]) throws {
        guard raw.count == Self.byteCount, raw.allSatisfy({ $0 < 128 }) else { throw ULIProtocolError.malformed }
        var i = 0; var output: [Profile] = []
        func next() -> UInt8 { defer { i += 1 }; return raw[i] }
        for _ in 0..<2 {
            let e1 = next(), e2 = next(); var keys: [KeyMapping] = []
            for _ in 0..<10 {
                let fields = Array(raw[i..<(i + 9)]); i += 9
                guard let mode = MessageMode(rawValue: fields[0]), let hold = HoldMode(rawValue: fields[4]),
                      fields[2] <= 1, fields[3] < 16, fields[6] <= 1, fields[7] < 16,
                      let holdTime = HoldTime(rawValue: fields[8]) else { throw ULIProtocolError.malformed }
                keys.append(KeyMapping(a: Action(mode: mode, number: fields[1], toggle: fields[2] == 1, channel: fields[3]), holdMode: hold, holdNumber: fields[5], holdToggle: fields[6] == 1, holdChannel: fields[7], holdTime: holdTime))
            }; output.append(Profile(exp1: e1, exp2: e2, keys: keys))
        }; self.profiles = output
    }
}
