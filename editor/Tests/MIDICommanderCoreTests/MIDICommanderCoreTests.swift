import XCTest
import CoreMIDI
@testable import MIDICommanderCore

final class MIDICommanderCoreTests: XCTestCase {
    func testExactRequestAndResponseContract() throws {
        let request = ULIProtocol.request(.read, sequence: 9, body: [3])
        XCTAssertEqual(request, [0xf0, 0x7d, 0x55, 0x4c, 0x49, 1, 2, 9, 3, 0xf7])
        let parsed = try ULIProtocol.parseResponse([0xf0, 0x7d, 0x55, 0x4c, 0x49, 1, 0x42, 9, 0, 3, 1, 2, 0xf7])
        XCTAssertEqual(try ULIProtocol.validate(parsed, command: .read, sequence: 9), [3, 1, 2])
    }
    func testStatusAndBadSequenceAreNotAccepted() throws {
        let rejected = try ULIProtocol.parseResponse([0xf0,0x7d,0x55,0x4c,0x49,1,0x46,2,4,0xf7])
        XCTAssertThrowsError(try ULIProtocol.validate(rejected, command: .status, sequence: 2))
        let wrong = try ULIProtocol.parseResponse([0xf0,0x7d,0x55,0x4c,0x49,1,0x46,3,0,0,0,0xf7])
        XCTAssertThrowsError(try ULIProtocol.validate(wrong, command: .status, sequence: 2))
    }
    func testConfigurationIs184SevenBitBytesAndRoundTrips() throws {
        var config = EditorConfiguration(); config.profiles[0].exp1 = 127
        config.profiles[1].keys[9] = KeyMapping(a: Action(mode: .clock, number: 0, toggle: false, channel: 15), holdMode: .pc, holdNumber: 127, holdToggle: false, holdChannel: 0, holdTime: .ms500)
        let encoded = try config.encoded()
        XCTAssertEqual(encoded.count, 184); XCTAssertTrue(encoded.allSatisfy { $0 < 128 }); XCTAssertEqual(try EditorConfiguration(raw: encoded), config)
    }
    func testInvalidChannelIsRejectedOnDecode() {
        var raw = try! EditorConfiguration().encoded(); raw[5] = 16
        XCTAssertThrowsError(try EditorConfiguration(raw: raw))
    }
    func testWritesAreBlockedBeforeHello() async {
        let transport = NoWriteTransport(); let service = ULIEditorService(transport: transport)
        do { try await service.save(EditorConfiguration()); XCTFail("expected identity gate") } catch { XCTAssertEqual(error as? ULIProtocolError, .identityNotConfirmed) }
        let calls = await transport.callCount()
        XCTAssertEqual(calls, 0)
    }
    func testSysExStreamParserHandlesSplitCoalescedAndOtherMIDI() {
        var parser = SysExStreamParser()
        XCTAssertEqual(parser.append([0x90, 60, 100, 0xf0, 0x7d, 0x55]), [])
        XCTAssertEqual(parser.append([0xf8, 0x4c, 0x49, 1, 0x41, 3]), [])
        let frames = parser.append([0, 0xf7, 0xf0, 0x7d, 0x55, 0x4c, 0x49, 1, 0x41, 4, 0, 0xf7, 0x80, 60, 0])
        XCTAssertEqual(frames, [
            [0xf0, 0x7d, 0x55, 0x4c, 0x49, 1, 0x41, 3, 0, 0xf7],
            [0xf0, 0x7d, 0x55, 0x4c, 0x49, 1, 0x41, 4, 0, 0xf7]
        ])
    }
    func testCoreMIDIPacketListReadsRealMultiPacketStorage() {
        let cap = 1024
        let storage = UnsafeMutableRawPointer.allocate(byteCount: cap, alignment: MemoryLayout<MIDIPacketList>.alignment)
        defer { storage.deallocate() }
        let list = storage.assumingMemoryBound(to: MIDIPacketList.self)
        var packet = MIDIPacketListInit(list)
        let messages: [[UInt8]] = [[0xf0, 0x7d, 0x55], [0x4c, 0x49, 1, 0x41, 3, 0, 0xf7]]
        for (index, bytes) in messages.enumerated() {
            packet = bytes.withUnsafeBufferPointer { MIDIPacketListAdd(list, cap, packet, UInt64(index + 1), $0.count, $0.baseAddress!) }
        }
        XCTAssertEqual(list.pointee.numPackets, 2)
        var seen: [[UInt8]] = []
        CoreMIDITransport.forEachPacket(in: UnsafePointer(list)) { seen.append($0) }
        XCTAssertEqual(seen, messages)
    }
    func testMalformedAndOversizedFramesDoNotPoisonNextReply() {
        var parser = SysExStreamParser()
        XCTAssertEqual(parser.append([0xf0] + Array(repeating: 0x01, count: 40) + [0xf7]), [])
        XCTAssertEqual(parser.append([0xf0, 0x7d, 0x90, 60, 0xf7]), [])
        let valid: [UInt8] = [0xf0, 0x7d, 0x55, 0x4c, 0x49, 1, 0x41, 3, 0, 0xf7]
        XCTAssertEqual(parser.append(valid), [valid])
    }
}

actor NoWriteTransport: ULITransport { var calls = 0; func callCount() -> Int { calls }; func transact(_ request: [UInt8], timeout: Duration) async throws -> [UInt8] { calls += 1; throw ULIProtocolError.timeout } }
