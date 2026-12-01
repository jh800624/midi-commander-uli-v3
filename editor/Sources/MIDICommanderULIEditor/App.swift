import SwiftUI
import MIDICommanderCore

@main struct MIDICommanderULIEditorApp: App { var body: some Scene { WindowGroup { EditorView().frame(minWidth: 900, minHeight: 680) } } }

@MainActor final class EditorState: ObservableObject {
    @Published var configuration = EditorConfiguration(); @Published var profile = 0; @Published var selectedKey = 0
    @Published var endpoints = ULIEndpointFinder.destinations(); @Published var selected: ConfirmableEndpoint?
    @Published var status = "未連線：寫入已鎖定"; @Published var canSave = false; @Published var isBusy = false
    private var service: ULIEditorService?
    func refresh() { guard !isBusy else { return }; endpoints = ULIEndpointFinder.destinations() }
    func selectionChanged() { guard !isBusy else { return }; service = nil; canSave = false; status = "裝置選擇已變更：請重新連線並讀取" }
    func connect() {
        guard !isBusy, let endpoint = selected else { status = "找不到可確認的 ULI USB MIDI 裝置"; return }
        isBusy = true; canSave = false; status = "確認 HELLO 並讀取設定…"
        Task { defer { isBusy = false }; do {
            let newService = ULIEditorService(transport: try CoreMIDITransport(endpoint: endpoint)); try await newService.connectAndConfirmIdentity()
            let loaded = try await newService.readConfiguration()
            guard selected == endpoint else { status = "裝置選擇已變更：已捨棄讀取結果"; return }
            service = newService; configuration = loaded; canSave = true; status = "已確認協議 v1，已讀取設定"
        } catch { service = nil; canSave = false; status = "未連線：\(error.localizedDescription)" } }
    }
    func save() {
        guard !isBusy, let service else { return }; let snapshot = configuration
        isBusy = true; canSave = false; status = "傳送中（尚未保存）…"
        Task { defer { isBusy = false; canSave = self.service != nil }; do { try await service.save(snapshot); status = "已保存：EEPROM 完成且讀回一致" } catch { status = "未保存：\(error.localizedDescription)" } }
    }
}

struct EditorView: View {
    @StateObject private var state = EditorState(); private let keyColumns = Array(repeating: GridItem(.flexible(), spacing: 8), count: 5)
    var body: some View { VStack(spacing: 16) {
        HStack { VStack(alignment: .leading) { Text("MIDI Commander ULI").font(.title2.weight(.semibold)); Text("v3.1 設定編輯器").foregroundStyle(.secondary) }; Spacer(); Picker("USB MIDI", selection: $state.selected) { Text("選擇已確認裝置").tag(Optional<ConfirmableEndpoint>.none); ForEach(state.endpoints) { Text($0.name).tag(Optional($0)) } }.frame(width: 260).disabled(state.isBusy); Button("重新掃描") { state.refresh() }.disabled(state.isBusy); Button("連線並讀取") { state.connect() }.buttonStyle(.borderedProminent).disabled(state.isBusy) }
        HStack { Picker("設定檔", selection: $state.profile) { Text("CUS1").tag(0); Text("CUS2").tag(1) }.pickerStyle(.segmented).frame(width: 220).disabled(state.isBusy); Spacer(); Text(state.status).font(.callout).foregroundStyle(state.status.hasPrefix("已保存") ? .green : .secondary) }
        Form { Section("Expression") { Stepper("EXP 1 CC：\(state.configuration.profiles[state.profile].exp1)", value: $state.configuration.profiles[state.profile].exp1, in: 0...127).disabled(state.isBusy); Stepper("EXP 2 CC：\(state.configuration.profiles[state.profile].exp2)", value: $state.configuration.profiles[state.profile].exp2, in: 0...127).disabled(state.isBusy) }
            Section("踏鍵設定") {
                footswitchPicker
                KeyEditor(index: state.selectedKey, key: $state.configuration.profiles[state.profile].keys[state.selectedKey])
                    .disabled(state.isBusy)
            }
        }.formStyle(.grouped)
        HStack { Text("先 HELLO 確認，保存後必須 EEPROM 完成並讀回一致才成功。").font(.footnote).foregroundStyle(.secondary); Spacer(); Button(state.isBusy ? "處理中…" : "保存至裝置") { state.save() }.buttonStyle(.borderedProminent).disabled(!state.canSave || state.isBusy) }
    }.padding(20).onChange(of: state.selected) { _ in state.selectionChanged() } }

    private var footswitchPicker: some View {
        LazyVGrid(columns: keyColumns, spacing: 8) {
            ForEach(0..<10, id: \.self) { index in
                Button { state.selectedKey = index } label: {
                    Text(index == 9 ? "0" : "\(index + 1)")
                        .frame(maxWidth: .infinity)
                }
                .buttonStyle(.borderedProminent)
                .tint(index == state.selectedKey ? Color.accentColor : Color.gray.opacity(0.7))
            }
        }
        .padding(.bottom, 8)
        .disabled(state.isBusy)
    }
}

struct KeyEditor: View {
    let index: Int; @Binding var key: KeyMapping
    var body: some View { GroupBox("KEY \(index == 9 ? "0" : "\(index + 1)")") { VStack(alignment: .leading) { Text("A／短踩").font(.headline); ActionFields(action: $key.a, allowsClock: true); Divider(); Text("B／長按").font(.headline); Picker("動作", selection: $key.holdMode) { Text("關閉（Press）").tag(HoldMode.disabled); Text("CC").tag(HoldMode.cc); Text("PC").tag(HoldMode.pc) }.pickerStyle(.segmented); if key.holdMode != .disabled { Stepper("編號：\(key.holdNumber)", value: $key.holdNumber, in: 0...127); Picker("MIDI 通道", selection: $key.holdChannel) { ForEach(0..<16) { Text("\($0 + 1)").tag(UInt8($0)) } }; if key.holdMode == .cc { Toggle("Toggle", isOn: $key.holdToggle) }; Picker("按住時間", selection: $key.holdTime) { ForEach(HoldTime.allCases, id: \.self) { Text($0.label).tag($0) } }.pickerStyle(.segmented) } } }.padding(4) }
}

struct ActionFields: View { @Binding var action: Action; let allowsClock: Bool
    var body: some View { Picker("類型", selection: $action.mode) { Text("CC").tag(MessageMode.cc); Text("PC").tag(MessageMode.pc); if allowsClock { Text("Clock").tag(MessageMode.clock) } }.pickerStyle(.segmented); if action.mode != .clock { Stepper("編號：\(action.number)", value: $action.number, in: 0...127); Picker("MIDI 通道", selection: $action.channel) { ForEach(0..<16) { Text("\($0 + 1)").tag(UInt8($0)) } }; if action.mode == .cc { Toggle("Toggle", isOn: $action.toggle) } } }
}
