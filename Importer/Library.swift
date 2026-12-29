import Foundation

struct Library {
    static let fm = FileManager.default
    static let modes = ["YR":"尤里的复仇","GH":"共和国之辉","ZB49":"争霸 4.9","YF":"超级要塞 2.0","MO":"心灵终结","RA2":"红警 2","DDLYGH":"尤里版新共辉","TECH27":"科技时代 2.7","TECH40":"科技时代 4.0","TR":"第三帝国","ZDYT":"防守模式"]
    static func stamp(_ url: URL) -> UInt32? {
        guard let f = try? FileHandle(forReadingFrom: url) else { return nil }
        defer { try? f.close() }
        guard let h = try? f.read(upToCount: 64), h.count == 64, h.prefix(2) == Data([77,90]) else { return nil }
        func little(_ bytes: Data) -> UInt32 { bytes.reversed().reduce(0) { ($0 << 8) | UInt32($1) } }
        do {
            try f.seek(toOffset: UInt64(little(h.suffix(4))))
            guard let p = try f.read(upToCount: 12), p.count == 12, p.prefix(4) == Data([80,69,0,0]) else { return nil }
            return little(p.suffix(4))
        } catch { return nil }
    }
    static func scan(_ root: URL, yuri: Bool) throws -> [String] {
        let files = try fm.contentsOfDirectory(at: root, includingPropertiesForKeys: nil)
        var items = [String:URL]()
        for file in files {
            let v = try file.resourceValues(forKeys: [.isRegularFileKey,.isSymbolicLinkKey,.fileSizeKey])
            if v.isRegularFile == true && v.isSymbolicLink != true && (v.fileSize ?? 0) > 0 {
                items[file.lastPathComponent.lowercased()] = file
            }
        }
        let exe = yuri ? "gamemd.exe" : "game.exe"
        let required = yuri ? [exe,"ra2.mix","ra2md.mix"] : [exe,"ra2.mix"]
        var rows = required.map { name -> String in
            guard let url = items[name] else { return "缺失或为空  ·  " + name }
            if name == exe && stamp(url) != (yuri ? 0x3BDF544E : 0x3B1EBBED) {
                return "版本不匹配  ·  " + name
            }
            return "已识别  ·  " + name
        }
        for id in modes.keys.sorted() {
            let key = id == "YF" ? "yf_base.mix" : "mode_\(id.lowercased()).mix"
            if items[key] != nil { rows.append("发现文件  ·  " + modes[id]!) }
        }
        return rows
    }
    // Copy only normal files. Keep the previous library intact on failure.
    static func install(_ source: URL, into docs: URL, yuri: Bool) throws {
        let target = docs.appendingPathComponent("GameFiles")
        let stage = docs.appendingPathComponent(".import-" + UUID().uuidString)
        let src = source.resolvingSymlinksInPath().standardizedFileURL.path
        let dst = docs.resolvingSymlinksInPath().standardizedFileURL.path
        guard src != dst, !dst.hasPrefix(src + "/"), !src.hasPrefix(dst + "/") else { throw CocoaError(.fileWriteInvalidFileName) }
        let rows = try scan(source, yuri: yuri)
        guard rows.first?.hasPrefix("已识别") == true else {
            throw NSError(domain:"Import", code:1, userInfo:[NSLocalizedDescriptionKey:rows[0] + "。请选择包含对应程序的游戏根目录。"])
        }
        defer { try? fm.removeItem(at: stage) }
        func copy(_ from: URL, _ to: URL, depth: Int) throws {
            guard depth < 32 else { throw CocoaError(.fileReadCorruptFile) }
            try fm.createDirectory(at: to, withIntermediateDirectories: false)
            for file in try fm.contentsOfDirectory(at: from, includingPropertiesForKeys:nil, options:.skipsHiddenFiles) {
                let flags = try file.resourceValues(forKeys:[.isSymbolicLinkKey,.isDirectoryKey,.isRegularFileKey])
                if flags.isSymbolicLink == true { continue }
                let out = to.appendingPathComponent(file.lastPathComponent)
                if flags.isDirectory == true { try copy(file,out,depth:depth+1) }
                else if flags.isRegularFile == true { try fm.copyItem(at:file,to:out) }
            }
        }
        try copy(source,stage,depth:0)
        if fm.fileExists(atPath:target.path) {
            _ = try fm.replaceItemAt(target,withItemAt:stage)
        } else { try fm.moveItem(at:stage,to:target) }
    }
}
