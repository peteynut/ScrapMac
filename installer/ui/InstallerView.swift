import AppKit
import SwiftUI

private struct PrimaryStyle: ButtonStyle {
    @Environment(\.isEnabled) private var enabled
    func makeBody(configuration: Configuration) -> some View {
        let shape = RoundedRectangle(cornerRadius: 11,style:.continuous)
        configuration.label
            .font(.system(size:15,weight:.bold))
            .foregroundStyle(Ink.dark)
            .frame(maxWidth:.infinity,minHeight:49)
            .background(LinearGradient(colors:[Color(red:1,green:0.815,blue:0.365), Ink.amber],
                                       startPoint:.top,endPoint:.bottom),in:shape)
            .overlay(shape.strokeBorder(.white.opacity(0.24)))
            .contentShape(shape)
            .opacity(enabled ? configuration.isPressed ? 0.77 : 1 : 0.42)
    }
}

private struct SubtleStyle: ButtonStyle {
    @Environment(\.isEnabled) private var enabled
    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(.system(size:13,weight:.semibold))
            .foregroundStyle(Ink.mint)
            .padding(.vertical,6)
            .contentShape(Rectangle())
            .opacity(enabled ? configuration.isPressed ? 0.56 : 1 : 0.5)
    }
}

private struct SourceRow: View {
    let title: String, detail: String, symbol: String
    let selected: Bool
    let select: () -> Void
    @MainActor final class Hover: ObservableObject { @Published var active = false }
    @StateObject private var hover = Hover()
    private var over: Bool { hover.active }
    @Environment(\.isEnabled) private var enabled
    var body: some View {
        let shape = RoundedRectangle(cornerRadius:12,style:.continuous)
        Button(action: select) {
            HStack(spacing:14) {
                Image(systemName:symbol).font(.system(size:21,weight:.medium)).frame(width:27)
                    .foregroundStyle(selected ? Ink.mint : Ink.soft)
                VStack(alignment:.leading,spacing:4) {
                    Text(title).font(.system(size:14,weight:.semibold))
                    Text(detail).font(.system(size:12.5)).lineLimit(1).truncationMode(.middle)
                        .foregroundStyle(Ink.soft)
                }
                Spacer(minLength:6)
                Circle().strokeBorder(selected ? Ink.mint : Ink.soft.opacity(0.66),lineWidth:1.4)
                    .frame(width:17,height:17)
                    .overlay { if selected { Circle().fill(Ink.mint).frame(width:9,height:9) } }
            }
            .padding(.horizontal,17).frame(height:64)
            .background(selected ? Ink.mint.opacity(0.087) : Color.white.opacity(over ? 0.065 : 0.032), in:shape)
            .overlay(shape.strokeBorder(selected ? Ink.mint.opacity(0.88) : over ? Ink.soft.opacity(0.6) : Ink.line,
                                        lineWidth:selected ? 1.4 : 1))
            .contentShape(shape)
        }
        .buttonStyle(.plain)
        .onHover { hover.active = $0 }
        .opacity(enabled ? 1 : 0.50)
        .accessibilityAddTraits(selected ? [.isSelected] : [])
        .accessibilityLabel(title + ". " + detail)
    }
}

private struct CloudSwitch: ToggleStyle {
    @Environment(\.isEnabled) private var enabled
    func makeBody(configuration: Configuration) -> some View {
        Button { configuration.isOn.toggle() } label: {
            Capsule().fill(configuration.isOn ? Ink.mint : .white.opacity(0.18))
                .frame(width:43,height:25)
                .overlay(alignment:configuration.isOn ? .trailing : .leading) {
                    Circle().fill(configuration.isOn ? Ink.base : Ink.pale)
                        .frame(width:19,height:19).padding(3)
                }
                .animation(.easeInOut(duration:0.14),value:configuration.isOn)
        }
        .buttonStyle(.plain).opacity(enabled ? 1 : 0.58)
        .accessibilityLabel("Steam Cloud")
        .accessibilityValue(configuration.isOn ? "On":"Off")
    }
}

struct InstallerView: View {
    @ObservedObject var model: InstallerModel
    @Environment(\.scenePhase) private var phase
    static let size = CGSize(width:806,height:548)

    private func title(_ eyebrow:String, _ heading:String, color:Color = Ink.mint) -> some View {
        VStack(alignment:.leading,spacing:8) {
            HStack(spacing:7) {
                Circle().fill(color).frame(width:7,height:7)
                Text(eyebrow.uppercased()).tracking(1.35)
                    .font(.system(size:11.5,weight:.bold,design:.monospaced))
            }.foregroundStyle(color)
            Text(heading).font(.system(size:30,weight:.bold)).tracking(-0.8)
                .minimumScaleFactor(0.82).lineLimit(1)
        }
    }

    private func bodyText(_ text:String, size:CGFloat = 14) -> some View {
        Text(text).font(.system(size:size)).foregroundStyle(Ink.soft).lineSpacing(3)
            .fixedSize(horizontal:false,vertical:true)
    }

    private func primary(_ label:String, _ symbol:String, _ action:@escaping () -> Void) -> some View {
        Button(action: action) { HStack(spacing:9) { Image(systemName:symbol); Text(label) } }
            .buttonStyle(PrimaryStyle())
            .keyboardShortcut(.defaultAction)
    }

    private var refresh: some View {
        Button(action:model.refresh) {
            Label(model.operation == .status ? "Checking…" : "Check again",systemImage:"arrow.clockwise")
        }.buttonStyle(SubtleStyle()).keyboardShortcut("r",modifiers:.command).disabled(model.busy)
    }

    private func installNote(_ status:LaunchStatus) -> String {
        if !model.enoughSpace {
            return "Free up space on this Mac, or choose an existing installation on the same drive."
        }
        switch model.source {
        case .steam:
            return "Approve the third-party tool DepotDownloader with a QR code in Steam Mobile. ScrapMac never asks for your password."
        case .detected:
            return "ScrapMac uses a separate copy. Your existing installation and saved worlds stay in place."
        case .folder:
            return "Choose the game folder containing Release and Data. ScrapMac leaves the original folder untouched."
        }
    }

    private func setup(_ s:LaunchStatus) -> some View {
        VStack(alignment:.leading,spacing:0) {
            let repair = !s.error.isEmpty
            title(repair ? "Verification failed" : "First launch",repair ? "Repair ScrapMac" : "Set up ScrapMac",
                  color:repair ? Ink.amber : Ink.mint)
            bodyText(repair ? "ScrapMac couldn’t verify the installed game. Choose a copy to rebuild it. Your saves stay separate."
                            : "Choose a copy of Scrap Mechanic to build on this Mac. You’ll need Steam for Mac to play.")
                .padding(.top,10)
            VStack(spacing:8) {
                if model.detected {
                    SourceRow(title:s.gamePath.localizedCaseInsensitiveContains("obelisk") ? "Use Obelisk installation" : "Use detected installation",
                              detail:s.gamePath, symbol:"shippingbox", selected:model.source == .detected) {
                        model.source = .detected
                    }.help(s.gamePath)
                }
                SourceRow(title:"Download from Steam",
                          detail:s.downloadAvailable ? "Requires ownership and Steam Mobile" : "Download unavailable in this build",
                          symbol:"arrow.down.to.line.compact", selected:model.source == .steam) { model.source = .steam }
                    .disabled(!s.downloadAvailable)
                SourceRow(title:"Choose existing folder",
                          detail:model.chosen?.path ?? "Browse for the Windows game files", symbol:"folder",
                          selected:model.source == .folder) { model.chooseFolder() }
                    .help(model.chosen?.path ?? "Locate your game files in Finder")
            }.padding(.top,20).disabled(model.busy)
            bodyText(installNote(s),size:12.5).padding(.top,12)
            Spacer(minLength:10)
            HStack {
                Label(String(format:"%.0f GB available  ·  %.0f GB estimated",s.freeGB,model.installSpace),
                      systemImage:"internaldrive")
                    .foregroundStyle(model.enoughSpace ? Ink.soft : Ink.amber)
                    .font(.system(size:12,weight:.medium))
                Spacer()
                refresh
            }.padding(.bottom,9)
            let browse = model.source == .folder && model.chosen == nil
            primary(browse ? "Choose folder…" : model.source == .steam ? "Continue with Steam" : repair ? "Rebuild ScrapMac" : "Install ScrapMac",
                    browse ? "folder" : "arrow.right", model.install)
                .disabled(model.busy || !model.enoughSpace)
        }
    }

    private var tools: some View {
        VStack(alignment:.leading,spacing:0) {
            title("First launch", "Install Apple’s build tools")
            bodyText("ScrapMac needs Apple’s free Command Line Tools to build the game for this Mac.").padding(.top,12)
            Spacer()
            VStack(alignment:.leading,spacing:20) {
                step(1,"Open Apple’s installer","Use the button below to request the tools from macOS.")
                step(2,"Approve the download","Select Install in the system window and wait for it to finish.")
                step(3,"Return to ScrapMac","Check again to continue with your game files.")
            }
            Spacer()
            if model.requestedTools {
                HStack {
                    bodyText("Waiting for the installation to finish.",size:13)
                    Spacer()
                    Button("Reopen installer",action:model.installTools).buttonStyle(SubtleStyle()).disabled(model.busy)
                }.padding(.bottom,10)
                primary("Check again","arrow.clockwise", model.refresh).disabled(model.busy)
            } else {
                refresh.padding(.bottom,10)
                primary("Install Command Line Tools","hammer",model.installTools).disabled(model.busy)
            }
        }
    }

    private func step(_ n:Int,_ name:String,_ detail:String) -> some View {
        HStack(alignment:.top,spacing:13) {
            Text(String(n)).font(.system(size:14,weight:.bold,design:.monospaced)).foregroundStyle(Ink.mint)
                .frame(width:29,height:29).background(Ink.mint.opacity(0.1),in:Circle())
            VStack(alignment:.leading,spacing:5) {
                Text(name).font(.system(size:15,weight:.semibold))
                bodyText(detail,size:13)
            }
        }
    }

    private func updateReview(_ s:LaunchStatus) -> some View {
        let local = s.rebuildLocal
        let enough = s.freeGB >= model.updateSpace
        let unavailable = !local && !s.downloadAvailable
        return VStack(alignment:.leading,spacing:0) {
            title(model.updatePaused ? "Update paused" : "Game update",
                  local ? "Rebuild Scrap Mechanic" : "Update Scrap Mechanic")
            if !s.rebuildText.isEmpty {
                bodyText(s.rebuildText,size:13).lineLimit(3).help(s.rebuildText).padding(.top,10)
            }
            Spacer(minLength:12)
            VStack(alignment:.leading,spacing:18) {
                if local {
                    step(1,"Use the verified game files","ScrapMac can rebuild your copy on this Mac without another Steam download.")
                } else {
                    step(1,"Download from Steam","Approve DepotDownloader, a third-party tool, by scanning a QR code in Steam Mobile. No password is needed.")
                }
                step(2,"Build a separate copy","ScrapMac switches to the new build after verification. Your saved worlds stay in place.")
            }
            Spacer(minLength:10)
            Group {
                if s.running { Text("Close Scrap Mechanic before updating.") }
                else if !s.tools {
                    Text(model.requestedTools ? "Finish Apple’s installation, then check again."
                                             : "Apple’s Command Line Tools are required for this build.")
                } else if unavailable { Text("The Steam download tool is unavailable in this launcher.") }
                else if !enough { Text(String(format:"Free at least %.0f GB to continue.",model.updateSpace)) }
                else {
                    Text(String(format:"%.0f GB available  ·  %.0f GB estimated",s.freeGB,model.updateSpace))
                }
            }
            .font(.system(size:13,weight:.medium)).foregroundStyle(model.canUpdate ? Ink.soft : Ink.amber)
            Separator().padding(.top,14).padding(.bottom,6)
            HStack {
                Button(s.ready ? "Back to launcher" : "Choose another source") { model.reviewingUpdate = false }
                    .buttonStyle(SubtleStyle()).disabled(model.busy)
                Spacer()
                refresh
            }.padding(.bottom,8)
            if !s.tools && !s.running {
                primary(model.requestedTools ? "Reopen Apple’s installer" : "Install Command Line Tools",
                        "hammer",model.installTools).disabled(model.busy)
            } else {
                primary(local ? "Rebuild game" : "Continue with Steam",
                        local ? "hammer" : "arrow.right",model.updateGame).disabled(!model.canUpdate)
            }
        }
    }

    private var installing: some View {
        VStack(alignment:.leading,spacing:0) {
            if model.cancelled {
                title(model.updatingGame ? "Game update" : "Installation",
                      model.updatingGame ? "Stopping update" : "Stopping setup")
                bodyText("Waiting for the installer to close.").padding(.top,15)
                Spacer()
            } else if !model.qr.isEmpty {
                title("Steam approval","Scan with Steam Mobile")
                bodyText("Open Steam Guard in the Steam mobile app. Scan this code and approve the sign-in for DepotDownloader.").padding(.top,12)
                Spacer()
                QRStamp(rows:model.qr).frame(maxWidth:.infinity)
                Spacer()
                bodyText("Approve only the sign-in you just requested. Keep this code private.",size:13)
                    .frame(maxWidth:.infinity,alignment:.leading)
            } else {
                title(model.updatingGame ? "Game update" : "Installation",
                      model.updatingGame ? (model.status?.rebuildLocal == true ? "Rebuilding the game" : "Updating the game")
                                         : "Building ScrapMac")
                Spacer()
                HStack {
                    Text(model.stage).font(.system(size:17,weight:.semibold)).lineLimit(1)
                    Spacer()
                    if model.fraction >= 0 {
                        Text(String(format:"%.0f%%",model.fraction*100))
                            .font(.system(size:17,weight:.semibold,design:.monospaced)).foregroundStyle(Ink.mint)
                    }
                }
                if model.fraction < 0 {
                    ProgressView().progressViewStyle(.linear).tint(Ink.mint).padding(.vertical,15)
                } else {
                    GeometryReader { box in
                        Capsule().fill(Ink.line)
                            .overlay(alignment:.leading) {
                                Capsule().fill(Ink.mint).frame(width:box.size.width*model.fraction)
                            }
                    }.frame(height:7).padding(.vertical,15)
                }
                bodyText(model.detail.isEmpty ? "This can take several minutes. Leave ScrapMac open." : model.detail)
                    .lineLimit(5)
                Spacer()
                bodyText(model.updatingGame ? "Your current build stays in place until the new copy is ready."
                                            : "When setup finishes you can launch the game here.",size:13)
            }
            Separator().padding(.vertical,15)
            Button(model.updatingGame ? "Cancel update" : "Cancel installation", action:model.cancelInstall)
                .buttonStyle(SubtleStyle()).disabled(model.cancelled)
        }
    }

    private var errorView: some View {
        VStack(alignment:.leading,spacing:0) {
            title("Needs attention","Couldn’t finish this step",color:Ink.amber)
            ViewThatFits(in:.vertical) {
                bodyText(model.failure).frame(maxWidth:.infinity,alignment:.leading)
                ScrollView {
                    bodyText(model.failure)
                        .frame(maxWidth:.infinity,alignment:.leading).textSelection(.enabled)
                }
            }.padding(.top,22)
            Spacer(minLength:12)
            if model.status != nil {
                Button("Back to " + (model.status?.ready == true ? "launcher" : "setup")) {
                    model.failure = ""
                    model.refresh()
                }.buttonStyle(SubtleStyle()).padding(.bottom,12)
            }
            primary("Try again","arrow.clockwise",model.retry)
        }
    }

    private var limits: some View {
        HStack(spacing:4) {
            ForEach(InstallerModel.limits,id:\.self) { value in
                let selected = value == model.limit
                Button { model.limit = value } label: {
                    Text(value == 0 ? "Uncapped" : String(value))
                        .font(.system(size:13,weight:.semibold)).monospacedDigit()
                        .frame(maxWidth:.infinity,minHeight:34)
                        .foregroundStyle(selected ? Ink.mint : Ink.soft)
                        .background(selected ? Ink.mint.opacity(0.15) : Color.clear,in:RoundedRectangle(cornerRadius:7))
                        .contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityLabel(value == 0 ? "Uncapped" : String(value) + " frames per second")
                .accessibilityAddTraits(selected ? [.isSelected] : [])
            }
        }
        .padding(4).background(.black.opacity(0.25),in:RoundedRectangle(cornerRadius:10))
        .overlay(RoundedRectangle(cornerRadius:10).strokeBorder(Ink.line))
        .disabled(model.playing || model.busy)
    }

    private func cloudInfo(_ s:LaunchStatus) -> String {
        if model.cloud && !s.cloudReady { return "Cloud saves are unavailable. Turn this off to play with local saves." }
        if model.cloud { return "ScrapMac backs up Cloud worlds before play. Steam can sync changes to other devices." }
        let local = s.worlds == 1 ? "1 local world" : "\(s.worlds) local worlds"
        return local + (s.cloudReady ? ". Cloud worlds stay separate and are backed up before play."
                                      : ". Cloud saves are unavailable. Open Steam and check again.")
    }

    private func updateSummary(_ s:LaunchStatus) -> some View {
        let available = s.rebuild || s.update
        let label = model.updatePaused ? "Update paused" : s.rebuild && s.rebuildLocal ? "Rebuild available" :
                    available ? "Game update available" : "Game updates"
        let detail = model.updatePaused ? "Your current build is unchanged. Restart the update when you’re ready."
                   : s.rebuild ? (s.rebuildText.isEmpty ? "This launcher can build a newer copy of the game." : s.rebuildText)
                               : s.update ? "A newer Steam build is available. Keep playing this version until a compatible launcher update arrives." : s.updateText
        return HStack {
            VStack(alignment:.leading,spacing:5) {
                Label(label,systemImage:available ? "arrow.up.circle.fill" : "arrow.triangle.2.circlepath")
                    .font(.system(size:14,weight:.semibold)).foregroundStyle(available ? Ink.amber : Ink.pale)
                if !detail.isEmpty { bodyText(detail,size:12.5).lineLimit(3).help(detail) }
            }
            Spacer(minLength:10)
            refresh
        }
    }

    private func ready(_ s:LaunchStatus) -> some View {
        VStack(alignment:.leading,spacing:0) {
            let missing = (!s.steam || !s.steamInstalled) && !model.playing
            title(model.playing ? "Game running" : missing ? "Steam required" :
                  model.cloud && !s.cloudReady ? "Check saves" : "Ready to play",
                  "Scrap Mechanic",color:missing || (model.cloud && !s.cloudReady) ? Ink.amber : Ink.mint)
            if missing {
                bodyText("Sign in to Steam for Mac with the account that owns the game.",size:13).padding(.top,8)
            } else {
                let version = [s.version.isEmpty ? "" : "Version " + s.version,
                               s.build.isEmpty ? "" : "Build " + s.build].filter { !$0.isEmpty }.joined(separator:"  ·  ")
                bodyText(version.isEmpty ? "Local installation" : version,size:13).padding(.top,8)
            }
            Spacer(minLength:12)
            HStack {
                Label("Frame limit",systemImage:"speedometer").font(.system(size:15,weight:.semibold))
                Spacer()
                Text("FPS").font(.system(size:11,weight:.bold,design:.monospaced)).foregroundStyle(Ink.soft)
            }
            limits.padding(.top,10)
            if !s.timing.isEmpty && s.timing.contains("fps") {
                Text(s.timing.components(separatedBy:"\n").first ?? "")
                    .font(.system(size:12)).foregroundStyle(Ink.soft).lineLimit(1).padding(.top,8).help(s.timing)
            }
            Separator().padding(.vertical,17)
            HStack(alignment:.center,spacing:18) {
                VStack(alignment:.leading,spacing:6) {
                    Label("Steam Cloud",systemImage:"icloud").font(.system(size:15,weight:.semibold))
                    bodyText(cloudInfo(s),size:12.5).lineLimit(3)
                }
                Spacer(minLength:0)
                Toggle("Steam Cloud", isOn:$model.cloud).toggleStyle(CloudSwitch())
                    .disabled(model.playing || model.busy || (!model.cloud && !s.cloudReady))
                    .help(s.cloudText)
            }
            Separator().padding(.vertical,17)
            updateSummary(s)
            Spacer(minLength:14)
            HStack(spacing:12) {
                if s.rebuild {
                    Button { model.reviewingUpdate = true } label: {
                        Label(s.rebuildLocal ? "Rebuild" : "Update game",systemImage:s.rebuildLocal ? "hammer" : "arrow.down.circle")
                            .font(.system(size:14,weight:.semibold)).foregroundStyle(Ink.mint)
                            .frame(width:155,height:49)
                            .background(Ink.mint.opacity(0.10),in:RoundedRectangle(cornerRadius:11))
                            .overlay(RoundedRectangle(cornerRadius:11).strokeBorder(Ink.mint.opacity(0.52)))
                            .contentShape(Rectangle())
                    }
                    .buttonStyle(.plain).disabled(model.busy || model.playing)
                }
                if missing {
                    primary(s.steamInstalled ? "Open Steam" : "Get Steam for Mac",
                            "arrow.up.forward.app",model.openSteam).disabled(model.busy)
                } else {
                    primary(model.playing ? "Game running" : "Play Scrap Mechanic",
                            model.playing ? "gamecontroller.fill" : "play.fill",model.play)
                        .disabled(model.busy || model.playing || (model.cloud && !s.cloudReady))
                }
            }
        }
    }

    @ViewBuilder private var page: some View {
        if !model.failure.isEmpty { errorView }
        else if model.operation == .install { installing }
        else if let status = model.status {
            if model.reviewingUpdate && status.rebuild { updateReview(status) }
            else if status.ready { ready(status) }
            else if !status.tools { tools }
            else { setup(status) }
        } else {
            VStack(spacing:16) {
                ProgressView().controlSize(.regular)
                bodyText("Checking this Mac…")
            }.frame(maxWidth:.infinity,maxHeight:.infinity)
        }
    }

    var body: some View {
        HStack(spacing:0) {
            HardwarePanel()
            page.frame(maxWidth:.infinity,maxHeight:.infinity,alignment:.topLeading)
                .padding(.horizontal,37).padding(.top,42).padding(.bottom,31)
        }
        .frame(width:Self.size.width,height:Self.size.height)
        .background(Ink.panel.ignoresSafeArea())
        .foregroundStyle(Ink.pale)
        .preferredColorScheme(.dark)
        .onAppear { if model.status == nil && model.failure.isEmpty { model.refresh() } }
        .onChange(of:phase) { _, value in
            if value == .active && !model.busy && model.failure.isEmpty,
                let s = model.status, model.requestedTools || (s.ready && (!s.steam || !s.steamInstalled || s.running)) {
                model.refresh()
            }
        }
    }
}

private struct Separator: View {
    var body: some View { Rectangle().fill(Ink.line).frame(height:1) }
}
