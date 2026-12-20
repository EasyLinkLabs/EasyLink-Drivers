import CoreMediaIO
import Foundation

let camera = try Camera.make()
CMIOExtensionProvider.startService(provider: camera.provider)
CFRunLoopRun()
