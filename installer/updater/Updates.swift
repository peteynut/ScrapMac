#if SCRAPMAC_UPDATER
import AppKit
import Combine
import Sparkle

/// Updates only the launcher bundle. The installer owns the separate game build.
@MainActor
final class Updates: NSObject, SPUUpdaterDelegate {
    // Unsigned development builds without a release feed stay completely offline.
    static let configured: Bool = {
        let info = Bundle.main.infoDictionary
        guard let feed = info?["SUFeedURL"] as? String,
              let url = URL(string: feed, encodingInvalidCharacters: false),
              url.scheme?.lowercased() == "https", url.host?.isEmpty == false,
              url.user == nil, url.password == nil,
              let key = info?["SUPublicEDKey"] as? String,
              Data(base64Encoded: key)?.count == 32 else { return false }
        return true
    }()

    // Sparkle retains its delegates weakly.
    private static var instance: Updates?
    private let model: InstallerModel
    private var controller: SPUStandardUpdaterController?
    private var observation: AnyCancellable?
    private var postponedRelaunch: (() -> Void)?
    private var deferredCheck = false

    static func start(model: InstallerModel) {
        guard configured, instance == nil else { return }
        instance = Updates(model: model)
    }

    private init(model: InstallerModel) {
        self.model = model
        super.init()
        observation = model.$operation.combineLatest(model.$status).sink { [weak self] _, _ in
            // Published values change in willSet. Let the full transition finish,
            // including a possible automatic rebuild immediately after status.
            Task { @MainActor [weak self] in self?.resumeWhenIdle() }
        }
    }

    private var idle: Bool {
        !model.busy && !model.playing && (model.status != nil || !model.failure.isEmpty)
    }

    private func resumeWhenIdle() {
        guard idle else { return }
        if let resume = postponedRelaunch {
            postponedRelaunch = nil
            resume()
        } else if let controller {
            if deferredCheck {
                deferredCheck = false
                controller.updater.resetUpdateCycleAfterShortDelay()
            }
        } else {
            controller = SPUStandardUpdaterController(startingUpdater: true, updaterDelegate: self,
                                                      userDriverDelegate: nil)
        }
    }

    static func check() {
        guard let instance else { return }
        guard instance.idle, instance.postponedRelaunch == nil else {
            let alert = NSAlert()
            alert.messageText = "ScrapMac is busy"
            alert.informativeText = instance.model.playing
                ? "Close Scrap Mechanic before checking for a launcher update."
                : "Wait for the current step to finish, then check for a launcher update."
            if let window = NSApp.mainWindow, window.attachedSheet == nil {
                alert.beginSheetModal(for: window)
            } else {
                NSSound.beep()
            }
            return
        }
        instance.resumeWhenIdle()
        guard let controller = instance.controller, controller.updater.canCheckForUpdates else { return }
        controller.checkForUpdates(nil)
    }

    private func requireIdle(_ check: SPUUpdateCheck) throws {
        guard idle && postponedRelaunch == nil else {
            if check == .updatesInBackground { deferredCheck = true }
            throw NSError(domain: "ScrapMac.LauncherUpdates", code: 1, userInfo: [
                NSLocalizedDescriptionKey: "Check again when ScrapMac has finished its current task and the game is closed."
            ])
        }
    }

    func updater(_ updater: SPUUpdater, mayPerform check: SPUUpdateCheck) throws {
        try requireIdle(check)
    }

    // A game or installation may have started while Sparkle fetched the feed.
    func updater(_ updater: SPUUpdater, shouldProceedWithUpdate item: SUAppcastItem,
                 updateCheck check: SPUUpdateCheck) throws {
        try requireIdle(check)
    }

    func updater(_ updater: SPUUpdater, shouldPostponeRelaunchForUpdate item: SUAppcastItem,
                 untilInvokingBlock installHandler: @escaping () -> Void) -> Bool {
        guard !idle else { return false }
        postponedRelaunch = installHandler
        return true
    }
}
#endif
