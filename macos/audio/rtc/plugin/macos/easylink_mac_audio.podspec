Pod::Spec.new do |s|
  s.name = 'easylink_mac_audio'
  s.version = '0.1.0'
  s.summary = 'Forward one approved remote WebRTC audio track to EasyLink Microphone.'
  s.homepage = 'https://github.com/EasyLinkLabs/EasyLink-Drivers'
  s.license = { :type => 'Apache-2.0', :file => '../LICENSE' }
  s.author = 'EasyLink contributors'
  s.source = { :path => '.' }
  s.source_files = 'Classes/**/*.{h,hpp,mm,cpp}'
  s.public_header_files = 'Classes/EasyLinkMacAudioPlugin.h'
  s.osx.deployment_target = '11.0'
  s.requires_arc = true
  s.frameworks = 'AVFoundation', 'CoreAudio', 'CoreFoundation', 'Security', 'AppKit'
  s.dependency 'FlutterMacOS'
  s.dependency 'flutter_webrtc', '1.8.0'
  s.dependency 'WebRTC-SDK', '150.7871.09'
  s.pod_target_xcconfig = {
    'CLANG_CXX_LANGUAGE_STANDARD' => 'c++17',
    'DEFINES_MODULE' => 'YES',
    # Flutter's podhelper provides the search path. Link explicitly for ObjC++.
    'OTHER_LDFLAGS' => '$(inherited) -framework FlutterMacOS'
  }
end
