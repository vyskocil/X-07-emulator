//
//  SceneDelegate.swift
//  X-07 iOS
//
//  Created by Vladimir Vyskocil on 16/07/2017.
//

import UIKit

class SceneDelegate: UIResponder, UIWindowSceneDelegate {

    var window: UIWindow?

    func scene(_ scene: UIScene,
               willConnectTo session: UISceneSession,
               options connectionOptions: UIScene.ConnectionOptions) {
        // The Main storyboard (declared via UISceneStoryboardFile in Info.plist)
        // is instantiated automatically and its window is attached to this scene,
        // so there is nothing to set up manually here.
        guard scene is UIWindowScene else { return }
        // The app supports several scenes for the external display that shows
        // the X-720; there is a single X-07: a second window of the app (on
        // an iPad) is closed
        let others = UIApplication.shared.connectedScenes.filter {
            $0 !== scene && $0.session.role == .windowApplication
        }
        if !others.isEmpty {
            tvLog("a second X-07 window is closed")
            UIApplication.shared.requestSceneSessionDestruction(session, options: nil)
        }
    }

    func sceneDidDisconnect(_ scene: UIScene) {}

    func sceneDidBecomeActive(_ scene: UIScene) {
        tvLogScenes()
    }

    func sceneWillResignActive(_ scene: UIScene) {}

    func sceneWillEnterForeground(_ scene: UIScene) {}

    func sceneDidEnterBackground(_ scene: UIScene) {}
}
