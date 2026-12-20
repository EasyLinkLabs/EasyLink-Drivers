Pod::Spec.new do |s|
  s.name = 'easylink_camera'
  s.version = '0.1.0'
  s.summary = 'Forward one authorized remote video track to EasyLink Camera.'
  s.homepage = 'https://github.com/EasyLinkLabs/EasyLink-Drivers'
  s.license = { :type => 'Apache-2.0', :file => '../LICENSE' }
  s.author = 'EasyLink contributors'
  s.source = { :path => '.' }
  s.source_files = 'Classes/**/*.{h,m,c}'
  s.public_header_files = 'Classes/EasyLinkCameraPlugin.h'
  s.platform = :osx, '11.0'
  s.requires_arc = true
  s.dependency 'FlutterMacOS'
  s.dependency 'flutter_webrtc', '1.8.0'
  s.dependency 'WebRTC-SDK', '150.7871.09'
  s.frameworks = 'CoreMediaIO', 'CoreMedia', 'CoreVideo'
  # Flutter's macOS pod helper only supplies the engine framework search path.
  s.pod_target_xcconfig = { 'OTHER_LDFLAGS' => '$(inherited) -framework FlutterMacOS' }
end
