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
    }

    func sceneDidDisconnect(_ scene: UIScene) {}

    func sceneDidBecomeActive(_ scene: UIScene) {}

    func sceneWillResignActive(_ scene: UIScene) {}

    func sceneWillEnterForeground(_ scene: UIScene) {}

    func sceneDidEnterBackground(_ scene: UIScene) {}
}
