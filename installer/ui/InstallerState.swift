import AppKit
import Darwin
import Foundation
import SwiftUI

struct LaunchStatus: Sendable {
    var ready = false, running = false, steam = false, steamInstalled = false
    var gamePath = "", downloadAvailable = false, cloudReady = false, cloudText = ""
    var worlds = 0, update = false, updateText = "", version = "", build = "", timing = ""
    var rebuild = false, rebuildLocal = false, rebuildText = ""
    var tools = false, freeGB = 0.0, requiredGB = 28.0, error = ""

    init(_ item: [String: Any] = [:]) {
        func flag(_ name: String) -> Bool { item[name] as? Bool ?? false }
        func text(_ name: String) -> String { item[name] as? String ?? "" }
        ready = flag("ready")
        running = flag("running")
        steam = flag("steam")
        steamInstalled = flag("steamInstalled")
        gamePath = text("gamePath")
        downloadAvailable = flag("downloadAvailable")
        cloudReady = flag("cloudReady")
        cloudText = text("cloudText")
        worlds = item["worlds"] as? Int ?? 0
        update = flag("update")
        updateText = text("updateText")
        rebuild = flag("rebuild")
        rebuildLocal = flag("rebuildLocal")
        rebuildText = text("rebuildText")
        version = text("version")
        build = text("build")
        timing = text("timing")
        tools = flag("tools")
        freeGB = (item["freeGB"] as? NSNumber)?.doubleValue ?? 0
        requiredGB = (item["requiredGB"] as? NSNumber)?.doubleValue ?? 28
        error = text("error")
    }
}

enum InstallationSource { case detected, steam, folder }
enum Operation { case status, install, play, tools }

private enum DriverEvent: Sendable {
    case status(LaunchStatus)
    case progress(String, String, Double)
    case qr([String])
    case error(String)
    case done
    case exit(Int32)

    static func decode(_ data: Data) -> Self? {
        guard let record = try? JSONSerialization.jsonObject(with: data) as? [String: Any],
              let kind = record["event"] as? String else { return nil }
        let message = record["message"] as? String ?? ""
        switch kind {
        case "status": return .status(LaunchStatus(record))
        case "progress":
            let fraction = (record["fraction"] as? NSNumber)?.doubleValue ?? -1
            return .progress(record["stage"] as? String ?? "", message, fraction)
        case "qr":
            guard let rows = record["rows"] as? [String], (17...201).contains(rows.count),
                  rows.allSatisfy({ $0.utf8.count == rows.count && $0.utf8.allSatisfy { $0 == 48 || $0 == 49 } })
            else { return .error("The Steam QR code was incomplete. Try the download again.") }
            return .qr(rows)
        case "error": return .error(message.isEmpty ? "ScrapMac couldn’t complete this step." : message)
        case "done": return .done
        default: return nil
        }
    }

    // Drain stdout on a worker. Decode only complete JSON messages. Raw
    // driver output, stderr and the temporary QR image never go into logs.
    static func events(_ process: Process, _ output: Pipe) -> AsyncStream<DriverEvent> {
        AsyncStream { continuation in
            DispatchQueue.global(qos: .userInitiated).async {
                let handle = output.fileHandleForReading
                defer { try? handle.close(); continuation.finish() }
                var pending = Data()
                while true {
                    let bytes = handle.availableData
                    if bytes.isEmpty { break }
                    pending.append(bytes)
                    while let end = pending.firstIndex(of: 10) {
                        if let event = decode(pending.prefix(upTo: end)) { continuation.yield(event) }
                        pending.removeSubrange(...end)
                    }
                    if pending.count > 1_048_576 { pending.removeAll(keepingCapacity: false) }
                }
                if let event = decode(pending) { continuation.yield(event) }
                process.waitUntilExit()
                continuation.yield(.exit(process.terminationStatus))
            }
        }
    }
}

@MainActor
final class InstallerModel: ObservableObject {
    static let limits = [0, 60, 90, 120, 144]
    @Published var status: LaunchStatus?
    @Published var operation: Operation?
    @Published var source = InstallationSource.steam
    @Published var chosen: URL?
    @Published var stage = ""
    @Published var detail = ""
    @Published var fraction = -1.0
    @Published var qr = [String]()
    @Published var failure = ""
    @Published var cancelled = false
    @Published var requestedTools = false
    @Published var reviewingUpdate = false
    @Published var updatingGame = false
    @Published var updatePaused = false
    @Published var limit = 0 {
        didSet { if !fixture { UserDefaults.standard.set(limit, forKey: "frameLimit") } }
    }
    @Published var cloud = false {
        didSet { if !fixture { UserDefaults.standard.set(cloud, forKey: "steamCloud") } }
    }
    private var process: Process?
    private var retryOperation: Operation = .status
    private var checkedForAutomaticRebuild = false
    private let fixture: Bool
    var playing: Bool { operation == .play || status?.running == true }
    var busy: Bool { operation != nil }
    var detected: Bool { !(status?.gamePath ?? "").isEmpty }
    var installSpace: Double {
        guard let status else { return 28 }
        let sourceURL: URL?
        switch source {
        case .steam: sourceURL = nil
        case .detected: sourceURL = URL(fileURLWithPath: status.gamePath)
        case .folder: sourceURL = chosen
        }
        guard let sourceURL,
              let volume = try? sourceURL.resourceValues(forKeys: [.volumeIdentifierKey]).volumeIdentifier,
              let home = try? FileManager.default.homeDirectoryForCurrentUser
                .resourceValues(forKeys: [.volumeIdentifierKey]).volumeIdentifier else { return status.requiredGB }
        return volume.isEqual(home) ? 6 : status.requiredGB
    }
    var enoughSpace: Bool {
        if source == .folder && chosen == nil { return true }
        return (status?.freeGB ?? 0) >= installSpace
    }
    var updateSpace: Double { status?.rebuildLocal == true ? 6 : status?.requiredGB ?? 28 }
    var canUpdate: Bool {
        guard let status else { return false }
        return status.rebuild && !playing && !busy && status.tools && status.freeGB >= updateSpace
            && (status.rebuildLocal || status.downloadAvailable)
    }

    init(fixture: Bool = false) {
        self.fixture = fixture
        if !fixture {
            let saved = UserDefaults.standard.integer(forKey: "frameLimit")
            limit = Self.limits.contains(saved) ? saved : 0
            cloud = UserDefaults.standard.bool(forKey: "steamCloud")
        }
    }

    private static func sanitizedEnvironment() -> [String: String] {
        let home = getpwuid(getuid()).map { String(cString: $0.pointee.pw_dir) }
                   ?? FileManager.default.homeDirectoryForCurrentUser.path
        let user = NSUserName()
        return ["HOME": home, "USER": user, "LOGNAME": user, "PATH": "/usr/bin:/bin:/usr/sbin:/sbin",
                "TMPDIR": NSTemporaryDirectory(), "LANG": "en_US.UTF-8", "LC_CTYPE": "UTF-8"]
    }

    func refresh() { start(.status) }

    // A new launcher recipe can trigger one rebuild from verified local data.
    // The separate Steam cache notification is advisory and never starts work.
    private func applyStatus(_ report: LaunchStatus) {
        if status == nil || (source == .detected && report.gamePath.isEmpty)
            || (source == .steam && !report.downloadAvailable) {
            source = !report.gamePath.isEmpty ? .detected : (report.downloadAvailable ? .steam : .folder)
        }
        if report.tools { requestedTools = false }
        status = report
        if !report.rebuild {
            reviewingUpdate = false
            updatePaused = false
        }
        guard !checkedForAutomaticRebuild else { return }
        checkedForAutomaticRebuild = true
        reviewingUpdate = report.rebuild && !report.ready
        if report.rebuildLocal && canUpdate && report.error.isEmpty && !cancelled && !updatePaused {
            updateGame()
        }
    }

    func updateGame() {
        guard let status, canUpdate else { return }
        updatingGame = true
        reviewingUpdate = false
        updatePaused = false
        if status.rebuildLocal {
            start(.install, ["--rebuild"])
        } else {
            source = .steam
            start(.install, ["--steam"])
        }
    }

    func install() {
        guard status?.tools == true, !busy, enoughSpace else { return }
        updatingGame = false
        switch source {
        case .detected:
            guard let path = status?.gamePath, !path.isEmpty else { return }
            start(.install, ["--folder", path])
        case .steam:
            guard status?.downloadAvailable == true else { return }
            start(.install, ["--steam"])
        case .folder:
            if let chosen { start(.install, ["--folder", chosen.path]) }
            else { chooseFolder() }
        }
    }

    func chooseFolder() {
        guard !fixture, !busy else { return }
        let panel = NSOpenPanel()
        panel.canChooseDirectories = true
        panel.canChooseFiles = false
        panel.allowsMultipleSelection = false
        panel.resolvesAliases = true
        panel.prompt = "Use this folder"
        panel.message = "Select the Scrap Mechanic game folder that contains Release and Data."
        panel.directoryURL = chosen
        guard panel.runModal() == .OK, let folder = panel.url else { return }
        chosen = folder
        source = .folder
    }

    func play() {
        guard let status, !playing, !busy, status.ready, status.steam, status.steamInstalled,
              !cloud || status.cloudReady else { return }
        var flags = ["--limit", String(limit)]
        if cloud { flags.append("--cloud") }
        if let screen = NSScreen.main ?? NSScreen.screens.first {
            let size = screen.convertRectToBacking(screen.frame).size
            let w = Int(size.width.rounded()), h = Int(size.height.rounded())
            if w > 0 && h > 0 { flags += ["--display", String(w) + "x" + String(h)] }
        }
        start(.play, flags)
    }

    func retry() {
        switch retryOperation {
        case .status: refresh()
        case .tools: installTools()
        case .install:
            if updatingGame { updateGame() } else { install() }
        case .play: play()
        }
    }

    func openSteam() {
        guard !fixture else { return }
        let workspace = NSWorkspace.shared
        if let app = workspace.urlForApplication(withBundleIdentifier: "com.valvesoftware.steam") {
            workspace.openApplication(at: app, configuration: .init()) { _, error in
                if error != nil {
                    Task { @MainActor in
                        self.retryOperation = .status
                        self.failure = "Open Steam for Mac and sign in, then check again."
                    }
                }
            }
        } else if let page = URL(string: "https://store.steampowered.com/about/") {
            workspace.open(page)
        }
    }

    func installTools() {
        guard !fixture, !busy else { return }
        operation = .tools
        retryOperation = .tools
        failure = ""
        let tool = Process()
        tool.executableURL = URL(fileURLWithPath: "/usr/bin/xcode-select")
        tool.arguments = ["--install"]
        tool.environment = Self.sanitizedEnvironment()
        tool.standardInput = FileHandle.nullDevice
        tool.standardOutput = FileHandle.nullDevice
        tool.standardError = FileHandle.nullDevice
        tool.terminationHandler = { p in
            let success = p.terminationStatus == 0
            Task { @MainActor in
                self.operation = nil
                if success {
                    self.requestedTools = true
                    self.refresh()
                } else {
                    self.requestedTools = false
                    self.failure = "Couldn’t request Apple’s Command Line Tools. Check Software Update in System Settings, then return to setup and check again."
                }
            }
        }
        do { try tool.run() }
        catch {
            operation = nil
            failure = "Couldn’t open Apple’s installer. Check Software Update in System Settings, then try again."
        }
    }

    func cancelInstall() {
        guard operation == .install, !cancelled else { return }
        cancelled = true
        qr = []
        if process?.isRunning == true { process?.terminate() }
    }

    private func start(_ action: Operation, _ options: [String] = []) {
        guard !fixture, !busy else { return }
        failure = ""
        retryOperation = action
        guard let assets = Bundle.main.resourceURL else {
            failure = "ScrapMac’s installation files are missing. Open a fresh copy of the app."
            return
        }
        let python = assets.appendingPathComponent("python/bin/python3")
        let driver = assets.appendingPathComponent("project/installer/driver.py")
        let child = Process()
        let pipe = Pipe()
        child.executableURL = python
        child.currentDirectoryURL = URL(fileURLWithPath: "/", isDirectory: true)
        child.environment = Self.sanitizedEnvironment()
        let command = action == .install ? "install" : (action == .play ? "play" : "status")
        child.arguments = ["-I", "-B", driver.path, command] + options
        child.standardInput = FileHandle.nullDevice
        child.standardOutput = pipe
        child.standardError = FileHandle.nullDevice
        operation = action
        cancelled = false
        stage = "Preparing"
        detail = ""
        qr = []
        fraction = -1
        do { try child.run() }
        catch {
            failure = "ScrapMac couldn’t start its bundled installer. Open a fresh copy of the app and try again."
            operation = nil
            return
        }
        process = child
        Task {
            var errorMessage = "", receivedStatus: LaunchStatus?, finished = false
            for await event in DriverEvent.events(child, pipe) {
                switch event {
                case .status(let report): receivedStatus = report
                case let .progress(next, message, value):
                    if !next.isEmpty { stage = next }
                    detail = message
                    fraction = value.isFinite && value >= 0 ? min(value, 1) : -1
                    if next.lowercased() != "authorizing" { qr = [] }
                case .qr(let matrix):
                    if !cancelled && action == .install && source == .steam { qr = matrix }
                case .error(let message):
                    qr = []
                    errorMessage = message
                case .done: finished = true
                case .exit(let result):
                    process = nil
                    operation = nil
                    qr = []
                    if cancelled {
                        if updatingGame {
                            updatePaused = true
                            reviewingUpdate = status?.ready != true
                        }
                        cancelled = false
                        refresh()
                        return
                    }
                    guard result == 0, errorMessage.isEmpty else {
                        failure = errorMessage.isEmpty ? "ScrapMac stopped before this step finished. Try again." : errorMessage
                        return
                    }
                    if action == .status {
                        guard let report = receivedStatus else {
                            failure = "Couldn’t check the local installation. Please try again."
                            return
                        }
                        applyStatus(report)
                    } else if action == .install && !finished {
                        failure = "Installation ended before the build was verified. Check the game files and retry."
                    } else { refresh() }
                }
            }
        }
    }
}
