import Foundation

public enum ULIProtocolError: Error, Equatable, LocalizedError {
    case malformed, unexpectedResponse, deviceStatus(UInt8), timeout, identityNotConfirmed, verificationFailed, transactionInProgress
    public var errorDescription: String? {
        switch self {
        case .malformed: return "裝置回覆格式錯誤"
        case .unexpectedResponse: return "裝置回覆不符合請求"
        case .deviceStatus(let code): return "裝置拒絕請求（狀態 \(code)）"
        case .timeout: return "等候裝置回覆逾時"
        case .identityNotConfirmed: return "裝置身分尚未確認；已封鎖寫入"
        case .verificationFailed: return "EEPROM 保存後讀回資料不一致"
        case .transactionInProgress: return "已有裝置交易進行中"
        }
    }
}

public enum ULICommand: UInt8 { case hello = 1, read = 2, begin = 3, write = 4, commit = 5, status = 6, abort = 7 }
public enum SaveState: UInt8, Equatable { case offline = 0, ready, pending, saved, error }

public struct ULIResponse: Equatable {
    public let command: ULICommand; public let sequence: UInt8; public let status: UInt8; public let body: [UInt8]
}

public enum ULIProtocol {
    public static let header: [UInt8] = [0xf0, 0x7d, 0x55, 0x4c, 0x49, 1]
    public static func request(_ command: ULICommand, sequence: UInt8, body: [UInt8] = []) -> [UInt8] {
        precondition(body.allSatisfy { $0 < 0x80 })
        return header + [command.rawValue, sequence] + body + [0xf7]
    }
    public static func parseResponse(_ bytes: [UInt8]) throws -> ULIResponse {
        guard bytes.count >= 10, Array(bytes.prefix(6)) == header, bytes.last == 0xf7,
              let command = ULICommand(rawValue: bytes[6] & 0x3f), bytes[6] == command.rawValue | 0x40 else { throw ULIProtocolError.malformed }
        return ULIResponse(command: command, sequence: bytes[7], status: bytes[8], body: Array(bytes.dropFirst(9).dropLast()))
    }
    public static func validate(_ response: ULIResponse, command: ULICommand, sequence: UInt8) throws -> [UInt8] {
        guard response.command == command, response.sequence == sequence else { throw ULIProtocolError.unexpectedResponse }
        guard response.status == 0 else { throw ULIProtocolError.deviceStatus(response.status) }
        return response.body
    }
}
