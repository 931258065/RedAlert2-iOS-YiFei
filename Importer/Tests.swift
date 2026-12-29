import Foundation
@main struct Checks {
    static func main() throws {
        let fm = FileManager.default
        let tmp = fm.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        defer { try? fm.removeItem(at:tmp) }
        let docs = tmp.appendingPathComponent("Documents")
        let source = tmp.appendingPathComponent("input")
        let dest = docs.appendingPathComponent("GameFiles")
        for dir in [docs,source] { try fm.createDirectory(at:dir,withIntermediateDirectories:true) }
        var fake = Data(count:76)
        fake[0]=77; fake[1]=90; fake[60]=64; fake[64]=80; fake[65]=69
        fake.replaceSubrange(72..<76,with:[0x4e,0x54,0xdf,0x3b])
        let exe = source.appendingPathComponent("gamemd.exe")
        try fake.write(to:exe)
        try fm.createSymbolicLink(at:source.appendingPathComponent("link"),withDestinationURL:docs)
        try Library.install(source,into:docs,yuri:true)
        let first = try Library.scan(dest,yuri:true)
        precondition(first.filter{$0.hasPrefix("缺失")}.count==2)
        precondition(!fm.fileExists(atPath:dest.appendingPathComponent("link").path))
        for name in ["RA2.MIX","ra2md.mix","mode_GH.mix"] { try Data([1]).write(to:source.appendingPathComponent(name)) }
        try Library.install(source,into:docs,yuri:true)
        let complete = try Library.scan(dest,yuri:true)
        precondition(complete.count==4 && complete.last!.contains("共和国之辉"))
        try Data([0]).write(to:exe)
        for invalid in [source,docs,dest] {
            do { try Library.install(invalid,into:docs,yuri:true); fatalError("invalid source accepted") }
            catch {}
        }
        let after = try Library.scan(dest,yuri:true)
        precondition(after==complete)
        print("Import, replacement, missing files, MOD detection, links and failure preservation passed")
        if CommandLine.arguments.count>1 {
            let actual = try Library.scan(URL(fileURLWithPath:CommandLine.arguments[1]),yuri:true)
            print(actual.joined(separator:" / "))
        }
    }
}
