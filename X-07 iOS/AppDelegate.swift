//
//  AppDelegate.swift
//  X-07 iOS
//
//  Created by Vladimir Vyskocil on 16/07/2017.
//

import UIKit

@main
class AppDelegate: UIResponder, UIApplicationDelegate {

    func application(_ application: UIApplication,
                     didFinishLaunchingWithOptions launchOptions: [UIApplication.LaunchOptionsKey: Any]? = nil) -> Bool {
        tvLog("app launched")
        // The screens iOS sees: an external display shows the X-720 when its
        // scene connects, otherwise iOS mirrors the iPhone on it. The names
        // of the notifications avoid the APIs of UIScreen deprecated in iOS 16.
        for (name, event) in [("UIScreenDidConnectNotification", "connected"),
                              ("UIScreenDidDisconnectNotification", "disconnected")] {
            NotificationCenter.default.addObserver(forName: Notification.Name(name),
                                                   object: nil, queue: .main) { notification in
                let screen = (notification.object as? UIScreen).map(tvDescription) ?? "unknown"
                tvLog("screen \(event): \(screen)")
            }
        }
        return true
    }

    // MARK: - UISceneSession Lifecycle

    func application(_ application: UIApplication,
                     configurationForConnecting connectingSceneSession: UISceneSession,
                     options: UIScene.ConnectionOptions) -> UISceneConfiguration {
        // A TV or a monitor: it shows the screen of the X-720
        if connectingSceneSession.role == .windowExternalDisplayNonInteractive {
            tvLog("iOS asks for the scene of an external display")
            let configuration = UISceneConfiguration(name: "TV",
                                                     sessionRole: connectingSceneSession.role)
            configuration.delegateClass = X720SceneDelegate.self
            return configuration
        }
        return UISceneConfiguration(name: "Default Configuration",
                                    sessionRole: connectingSceneSession.role)
    }

    func application(_ application: UIApplication,
                     didDiscardSceneSessions sceneSessions: Set<UISceneSession>) {
        // Called when the user discards a scene session.
    }
}
