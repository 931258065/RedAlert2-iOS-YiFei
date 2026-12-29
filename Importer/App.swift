import SwiftUI
import UniformTypeIdentifiers

@main struct ResourceApp: App {
    var body: some Scene { WindowGroup { Dashboard() } }
}

struct Dashboard: View {
    @State private var yuri = true
    @State private var picking = false
    @State private var pending: URL?
    @State private var confirm = false
    @State private var busy = false
    @State private var rows = [String]()
    @State private var message = ""
    let docs = FileManager.default.urls(for:.documentDirectory,in:.userDomainMask)[0]
    var folder: URL { docs.appendingPathComponent("GameFiles") }
    func refresh() {
        do { rows = try Library.scan(folder,yuri:yuri) }
        catch { rows = []; message = "请导入游戏目录，或用「文件」将目录放入本应用并命名为 GameFiles。" }
    }
    func start(_ url: URL) {
        busy = true
        message = "正在复制，请保持应用在前台…"
        let dest = docs, mode = yuri
        Task {
            do {
                try await Task.detached(priority:.userInitiated) {
                    let access = url.startAccessingSecurityScopedResource()
                    defer { if access { url.stopAccessingSecurityScopedResource() } }
                    try Library.install(url,into:dest,yuri:mode)
                }.value
                message = "已导入 GameFiles。请查看下方检查结果。"
                refresh()
            } catch { message = error.localizedDescription }
            busy = false
        }
    }
    var body: some View {
        NavigationStack {
            Form {
                Section {
                    Label("YiFei   /   资源助手  1.0", systemImage:"square.stack.3d.up.fill").font(.headline).foregroundStyle(.teal)
                    Text("本工具仅整理和检查本地文件，不包含游戏引擎，不能开局。")
                    Picker("目录类型",selection:$yuri) {
                        Text("尤里的复仇 1.001").tag(true)
                        Text("红警 2  1.006").tag(false)
                    }.pickerStyle(.segmented).onChange(of:yuri) { _ in message = ""; refresh() }
                }
                Section("本地导入") {
                    Text("选择已解压的专用游戏文件夹。会复制全部非隐藏普通文件及子目录，请先移除个人文件并留足空间。")
                    Button { picking = true } label: { Label("选择文件夹",systemImage:"folder.badge.plus") }
                    if busy { ProgressView() }
                    if !message.isEmpty { Text(message).foregroundStyle(.secondary) }
                }
                Section {
                    ForEach(rows,id:\.self) { row in
                        let bad = row.hasPrefix("缺失") || row.hasPrefix("版本")
                        Label(row,systemImage:bad ? "exclamationmark.triangle" : "doc.text").foregroundStyle(bad ? Color.orange : Color.primary)
                    }
                    Button("重新检查") { message = ""; refresh() }
                } header: { Text("核心文件与版本线索") } footer: {
                    Text("只核对程序时间戳和关键文件是否非空。发现 MOD 文件不代表资源齐全。文件保存在「文件」→ 本机 → YiFei 资源助手 → GameFiles。")
                }
            }.disabled(busy).navigationTitle("游戏资源库")
        }.tint(.teal).onAppear { refresh() }
        .fileImporter(isPresented:$picking,allowedContentTypes:[.folder]) { result in
            switch result {
            case .success(let url):
                if FileManager.default.fileExists(atPath:folder.path) { pending = url; confirm = true }
                else { start(url) }
            case .failure(let e): message = e.localizedDescription
            }
        }.alert("替换现有 GameFiles？",isPresented:$confirm) {
            Button("替换",role:.destructive) { if let url = pending { start(url) } }
            Button("取消",role:.cancel) {}
        } message: { Text("旧目录及其中的存档将被替换。请先备份。") }
    }
}
