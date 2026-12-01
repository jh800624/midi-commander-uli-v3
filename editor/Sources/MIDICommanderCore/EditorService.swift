import Foundation

public protocol ULITransport: Sendable { func transact(_ request: [UInt8], timeout: Duration) async throws -> [UInt8] }

public actor ULIEditorService {
    private let transport: any ULITransport
    private var sequence: UInt8 = 0
    private var transactionInProgress = false
    public private(set) var identityConfirmed = false
    public init(transport: any ULITransport) { self.transport = transport }
    private func request(_ command: ULICommand, _ body: [UInt8] = [], timeout: Duration = .seconds(1)) async throws -> [UInt8] {
        sequence = (sequence + 1) & 0x7f; let seq = sequence
        let response = try await transport.transact(ULIProtocol.request(command, sequence: seq, body: body), timeout: timeout)
        return try ULIProtocol.validate(try ULIProtocol.parseResponse(response), command: command, sequence: seq)
    }
    private func requireEmpty(_ command: ULICommand, _ body: [UInt8] = []) async throws {
        guard try await request(command, body).isEmpty else { throw ULIProtocolError.malformed }
    }
    private func beginTransaction() throws {
        guard !transactionInProgress else { throw ULIProtocolError.transactionInProgress }
        transactionInProgress = true
    }
    private func endTransaction() { transactionInProgress = false }
    public func connectAndConfirmIdentity() async throws {
        try beginTransaction(); defer { endTransaction() }
        let body = try await request(.hello)
        guard body == [3, 1, 0, 12] else { throw ULIProtocolError.unexpectedResponse }
        identityConfirmed = true
    }
    public func readConfiguration() async throws -> EditorConfiguration {
        try beginTransaction(); defer { endTransaction() }
        return try await readConfigurationUnchecked()
    }
    private func readConfigurationUnchecked() async throws -> EditorConfiguration {
        guard identityConfirmed else { throw ULIProtocolError.identityNotConfirmed }
        var bytes: [UInt8] = []
        for index in 0..<EditorConfiguration.chunkCount {
            let body = try await request(.read, [UInt8(index)])
            guard body.first == UInt8(index), body.count == (index == 11 ? 9 : 17) else { throw ULIProtocolError.malformed }
            bytes += body.dropFirst()
        }
        return try EditorConfiguration(raw: bytes)
    }
    public func save(_ configuration: EditorConfiguration) async throws {
        try beginTransaction(); defer { endTransaction() }
        guard identityConfirmed else { throw ULIProtocolError.identityNotConfirmed }
        let raw = try configuration.encoded()
        try await requireEmpty(.begin)
        do {
            for index in 0..<EditorConfiguration.chunkCount {
                let start = index * 16, end = min(start + 16, raw.count)
                try await requireEmpty(.write, [UInt8(index)] + Array(raw[start..<end]))
            }
            try await requireEmpty(.commit) // RAM accepted only; EEPROM is verified below.
        } catch { _ = try? await requireEmpty(.abort); throw error }
        var saved = false
        for _ in 0..<12 {
            let body = try await request(.status, timeout: .seconds(1))
            guard body.count == 2, let state = SaveState(rawValue: body[0]) else { throw ULIProtocolError.malformed }
            if state == .saved { saved = true; break }
            if state == .offline || state == .error { throw ULIProtocolError.deviceStatus(body[1]) }
            try await Task.sleep(for: .milliseconds(250))
        }
        guard saved else { throw ULIProtocolError.timeout }
        guard try await readConfigurationUnchecked() == configuration else { throw ULIProtocolError.verificationFailed }
    }
}
