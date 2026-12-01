import Foundation
import CoreMIDI

public struct ConfirmableEndpoint: Identifiable, Hashable, Sendable { public let id: Int; public let name: String }

/// Only exposes endpoints whose CoreMIDI properties identify the supported USB device.
public enum ULIEndpointFinder {
    private static let legacyNames: Set<String> = ["MIDI Commander ULI", "ULI MIDI Commander"]
    private static let observedProduct = "MIDI Commander Custom"
    private static let observedMaker = "MIDI Commander"

    private static func stringProperty(_ object: MIDIObjectRef, _ property: CFString) -> String? {
        var value: Unmanaged<CFString>?
        guard MIDIObjectGetStringProperty(object, property, &value) == noErr else { return nil }
        return value?.takeRetainedValue() as String?
    }

    private static func objects(for endpoint: MIDIEndpointRef) -> [MIDIObjectRef] {
        var result: [MIDIObjectRef] = [MIDIObjectRef(endpoint)]
        var entity = MIDIEntityRef()
        guard MIDIEndpointGetEntity(endpoint, &entity) == noErr else { return result }
        result.append(MIDIObjectRef(entity))
        var device = MIDIDeviceRef()
        if MIDIEntityGetDevice(entity, &device) == noErr { result.append(MIDIObjectRef(device)) }
        return result
    }

    private static func hasObservedDescriptor(_ endpoint: MIDIEndpointRef) -> Bool {
        let objects = objects(for: endpoint)
        if objects.compactMap({ stringProperty($0, kMIDIPropertyName) }).contains(where: {
            $0 == observedProduct || legacyNames.contains($0)
        }) { return true }
        return objects.compactMap({ stringProperty($0, kMIDIPropertyModel) }).contains(observedProduct)
            && objects.compactMap({ stringProperty($0, kMIDIPropertyManufacturer) }).contains(observedMaker)
    }

    public static func destinations() -> [ConfirmableEndpoint] {
        (0..<MIDIGetNumberOfDestinations()).compactMap { index in
            let endpoint = MIDIGetDestination(index)
            guard endpoint != 0, hasObservedDescriptor(endpoint) else { return nil }
            return ConfirmableEndpoint(id: Int(endpoint), name: stringProperty(endpoint, kMIDIPropertyName) ?? observedProduct)
        }
    }

    /// A physical connection is usable only when exactly one source has the same entity and device.
    static func matchingSource(for destination: MIDIEndpointRef) -> MIDIEndpointRef? {
        var destinationEntity = MIDIEntityRef(), destinationDevice = MIDIDeviceRef()
        guard MIDIEndpointGetEntity(destination, &destinationEntity) == noErr,
              MIDIEntityGetDevice(destinationEntity, &destinationDevice) == noErr,
              hasObservedDescriptor(destination) else { return nil }
        let sources = (0..<MIDIGetNumberOfSources()).compactMap { index -> MIDIEndpointRef? in
            let source = MIDIGetSource(index)
            var entity = MIDIEntityRef(), device = MIDIDeviceRef()
            guard source != 0, MIDIEndpointGetEntity(source, &entity) == noErr,
                  MIDIEntityGetDevice(entity, &device) == noErr, entity == destinationEntity,
                  device == destinationDevice, hasObservedDescriptor(source) else { return nil }
            return source
        }
        return sources.count == 1 ? sources[0] : nil
    }
}

/// Bounded SysEx parser: ignores channel/realtime MIDI and emits complete frames only.
struct SysExStreamParser {
    private var frame: [UInt8] = []
    private var collecting = false

    mutating func append(_ bytes: [UInt8]) -> [[UInt8]] {
        var completed: [[UInt8]] = []
        for byte in bytes {
            if byte >= 0xf8 { continue }
            if byte == 0xf0 { frame = [byte]; collecting = true; continue }
            guard collecting else { continue }
            if frame.count >= 27 || (byte >= 0x80 && byte != 0xf7) {
                frame.removeAll(keepingCapacity: true); collecting = false; continue
            }
            frame.append(byte)
            if byte == 0xf7 { completed.append(frame); frame = []; collecting = false }
        }
        return completed
    }
}

public final class CoreMIDITransport: NSObject, ULITransport, @unchecked Sendable {
    private struct Pending {
        let token: UInt64; let command: ULICommand; let sequence: UInt8
        let continuation: CheckedContinuation<[UInt8], Error>
    }
    private var client = MIDIClientRef(), input = MIDIPortRef(), output = MIDIPortRef(), destination = MIDIEndpointRef(), source = MIDIEndpointRef()
    private let lock = NSLock()
    private let streamLock = NSLock()
    private var pending: Pending?
    private var nextToken: UInt64 = 0
    private var parser = SysExStreamParser()

    public init(endpoint: ConfirmableEndpoint) throws {
        super.init(); destination = MIDIEndpointRef(endpoint.id)
        guard ULIEndpointFinder.destinations().contains(endpoint), let source = ULIEndpointFinder.matchingSource(for: destination) else { throw ULIProtocolError.identityNotConfirmed }
        self.source = source
        guard MIDIClientCreateWithBlock("ULI Editor" as CFString, &client, { _ in }) == noErr,
              MIDIOutputPortCreate(client, "ULI Out" as CFString, &output) == noErr,
              MIDIInputPortCreateWithBlock(client, "ULI In" as CFString, &input, { [weak self] list, _ in self?.receive(list) }) == noErr,
              MIDIPortConnectSource(input, source, nil) == noErr else { throw ULIProtocolError.identityNotConfirmed }
    }
    deinit { if input != 0 && source != 0 { MIDIPortDisconnectSource(input, source) }; if client != 0 { MIDIClientDispose(client) } }

    public func transact(_ request: [UInt8], timeout: Duration) async throws -> [UInt8] {
        guard request.count >= 8, let command = ULICommand(rawValue: request[6]), request[7] < 128 else { throw ULIProtocolError.malformed }
        let sequence = request[7]
        return try await withCheckedThrowingContinuation { continuation in
            lock.lock()
            guard pending == nil else { lock.unlock(); continuation.resume(throwing: ULIProtocolError.timeout); return }
            nextToken &+= 1
            let token = nextToken
            pending = Pending(token: token, command: command, sequence: sequence, continuation: continuation)
            lock.unlock()
            // Do not hold the receive-state lock across MIDISend.
            guard send(request) else { finish(token: token, result: .failure(ULIProtocolError.timeout)); return }
            Task { [weak self] in try? await Task.sleep(for: timeout); self?.finish(token: token, result: .failure(ULIProtocolError.timeout)) }
        }
    }

    private func send(_ bytes: [UInt8]) -> Bool {
        guard (9...27).contains(bytes.count) else { return false }
        let size = 1024; let storage = UnsafeMutableRawPointer.allocate(byteCount: size, alignment: MemoryLayout<MIDIPacketList>.alignment); defer { storage.deallocate() }
        let list = storage.assumingMemoryBound(to: MIDIPacketList.self); let packet = MIDIPacketListInit(list)
        _ = bytes.withUnsafeBufferPointer { MIDIPacketListAdd(list, size, packet, 0, $0.count, $0.baseAddress!) }
        return MIDISend(output, destination, list) == noErr
    }

    private func receive(_ list: UnsafePointer<MIDIPacketList>) {
        streamLock.lock(); defer { streamLock.unlock() }
        Self.forEachPacket(in: list) { bytes in
            for frame in parser.append(bytes) { receive(frame) }
        }
    }

    static func forEachPacket(in list: UnsafePointer<MIDIPacketList>, _ visit: ([UInt8]) -> Void) {
        guard let firstOffset = MemoryLayout<MIDIPacketList>.offset(of: \.packet),
              let dataOffset = MemoryLayout<MIDIPacket>.offset(of: \.data) else { return }
        var packet = UnsafeRawPointer(list).advanced(by: firstOffset).assumingMemoryBound(to: MIDIPacket.self)
        for _ in 0..<list.pointee.numPackets {
            let length = Int(packet.pointee.length)
            let data = UnsafeRawPointer(packet).advanced(by: dataOffset).assumingMemoryBound(to: UInt8.self)
            visit(Array(UnsafeBufferPointer(start: data, count: length)))
            packet = UnsafePointer(MIDIPacketNext(packet))
        }
    }

    private func receive(_ frame: [UInt8]) {
        guard let response = try? ULIProtocol.parseResponse(frame) else { return }
        lock.lock()
        guard let active = pending, active.command == response.command, active.sequence == response.sequence else { lock.unlock(); return }
        pending = nil; lock.unlock()
        active.continuation.resume(returning: frame)
    }

    private func finish(token: UInt64, result: Result<[UInt8], Error>) {
        lock.lock()
        guard let active = pending, active.token == token else { lock.unlock(); return }
        pending = nil; lock.unlock()
        active.continuation.resume(with: result)
    }
}
