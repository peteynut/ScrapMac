import AppKit
import SwiftUI

@MainActor
private final class Lifecycle: NSObject, NSApplicationDelegate {
    let model = InstallerModel()
#if SCRAPMAC_UPDATER
    func applicationDidFinishLaunching(_ notification: Notification) {
        Updates.start(model: model)
    }
#endif
    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }
    func applicationWillTerminate(_ notification: Notification) {
        // The game can outlive the launcher. Only stop an incomplete install.
        model.cancelInstall()
    }
}

private struct ScrapMacWindow: App {
    @NSApplicationDelegateAdaptor(Lifecycle.self) var lifecycle
    var body: some Scene {
        Window("ScrapMac", id:"main") {
            InstallerView(model:lifecycle.model)
        }
        .windowStyle(.hiddenTitleBar)
        .windowResizability(.contentSize)
        .defaultPosition(.center)
        .commands {
            CommandGroup(replacing:.newItem) {}
#if SCRAPMAC_UPDATER
            CommandGroup(after:.appInfo) {
                Button("Check for Launcher Updates…") { Updates.check() }
                    .disabled(!Updates.configured)
            }
#endif
        }
    }
}

// The preview path is intentionally isolated from the driver, Steam and user
// preferences. It works with a plain test executable as well as the app.
@main
enum ScrapMac {
    @MainActor static func main() {
        let args = CommandLine.arguments
        guard args.dropFirst().first == "--preview" else {
            ScrapMacWindow.main()
            return
        }
        guard args.count == 4 else { exit(64) }
        _ = NSApplication.shared
        let model = InstallerModel(fixture:true)
        var s=LaunchStatus()
        s.tools=true
        s.gamePath="~/Obelisk/Games/Steam/Scrap Mechanic"
        s.downloadAvailable=true
        s.cloudReady=true
        s.worlds=3
        s.steam=true
        s.steamInstalled=true
        s.freeGB=146
        s.version="1.1.0.917"
        s.build="27478613"
        s.updateText="No newer Steam build detected."
        s.timing="Display 96.6 fps · 8.64 ms median · 19.57 ms p95"
        model.source = .detected
        switch args[2] {
        case "setup": break
        case "repair": s.error="Verification failed"
        case "detected-steam": model.source = .steam
        case "download": s.gamePath=""; model.source = .steam
        case "folder": s.gamePath=""; model.source = .folder
        case "tools": s.tools=false
        case "waiting-tools": s.tools=false; model.requestedTools=true
        case "ready": s.ready=true
        case "update":
            s.ready=true; s.update=true
            s.updateText="A newer Steam build is available. Your current installation stays unchanged."
        case "rebuild", "rebuild-approval", "rebuild-paused", "rebuild-progress", "rebuild-tools":
            s.ready=true; s.rebuild=true; s.rebuildLocal=true
            s.rebuildText="An updated launcher can rebuild the game from your verified local files."
            model.reviewingUpdate=["rebuild-approval","rebuild-tools"].contains(args[2])
            model.updatePaused=args[2]=="rebuild-paused"
            s.tools=args[2] != "rebuild-tools"
            if args[2]=="rebuild-progress" {
                model.operation = .install; model.fraction=0.47; model.updatingGame=true
                model.stage="Translating"; model.detail="Translating the verified game files."
            }
        case "game-update","game-approval","game-low-space":
            s.ready=true; s.rebuild=true
            s.rebuildText="This launcher supports a newer version of Scrap Mechanic. You can keep playing the installed game."
            model.reviewingUpdate=args[2] != "game-update"
            if args[2]=="game-low-space" { s.freeGB=9 }
        case "cloud":
            s.ready=true; model.cloud=true; model.limit=90
        case "running":
            s.ready=true; s.running=true
        case "steam":
            s.ready=true; s.steam=false
        case "missing-steam":
            s.ready=true; s.steam=false; s.steamInstalled=false; s.cloudReady=false
            s.updateText="No usable local build information. Open Steam to refresh its cache."
        case "progress":
            model.operation = .install; model.fraction=0.63
            model.stage="Compiling"; model.detail="Building the Apple silicon executable. This can take several minutes."
        case "error":
            model.failure="The selected folder doesn’t contain a complete installation of Scrap Mechanic. Choose the game folder with Release and Data."
        case "qr":
            model.operation = .install
            model.source = .steam
            // Nonfunctional pattern for layout tests. Never encode a sign-in link.
            let n=37
            model.qr=(0..<n).map { y in
                String((0..<n).map { x -> Character in
                    for (a,b) in [(3,3),(n-4,3),(3,n-4)] {
                        let d=max(abs(x-a),abs(y-b))
                        if d<=4 { return d==3 || d<2 ? "1" : "0" }
                    }
                    return (x*31+y*79+x*y*13) % 97 < 43 ? "1" : "0"
                })
            }
        default: exit(64)
        }
        model.status=s
        let renderer=ImageRenderer(content:InstallerView(model:model).environment(\.colorScheme,.dark))
        renderer.scale=2
        renderer.proposedSize=ProposedViewSize(InstallerView.size)
        guard let image=renderer.cgImage,
              let png=NSBitmapImageRep(cgImage:image).representation(using:.png,properties:[:]) else { exit(70) }
        do { try png.write(to:URL(fileURLWithPath:args[3]),options:.atomic) }
        catch { exit(73) }
    }
}
