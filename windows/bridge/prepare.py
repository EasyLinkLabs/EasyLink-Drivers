"""Prepare a local, pinned Windows-only flutter_webrtc fork. Never edit the pub cache."""
import argparse
import hashlib
import io
import os
import subprocess
from pathlib import Path
import shutil
import tarfile
import urllib.request

HERE = Path(__file__).resolve().parent
ARCHIVE = "https://pub.dev/api/archives/flutter_webrtc-1.8.0.tar.gz"
SHA256 = "3f5df50b5dffdd6c307068c5a3bb53700711a97ec1e2be3e4d941d640269d87f"

CLIENT_REV = "87f4a930b41a4f222918d02fcd00a4e59ba60b03"
CLIENT_ARCHIVE = f"https://codeload.github.com/EasyLinkLabs/EasyLink/tar.gz/{CLIENT_REV}"
CLIENT_SHA256 = "bb0eb143a5f19c340fb7fcffbfad6d1ee2e7f58fb5568208403e9df610e8b09b"


CORE_REV = "aeaa30842f97706dac5579115399207baf0f0a26"
CORE_ARCHIVE = f"https://codeload.github.com/EasyLinkLabs/EasyLink-Core/tar.gz/{CORE_REV}"
CORE_SHA256 = "84f5068eb8901c7af22c8789885e6349c06f9fae85384214f04737067cb2e047"


def replace(file, before, after):
    text = file.read_text(encoding="utf-8")
    if text.count(before) != 1:
        raise ValueError(f"Expected exactly one match in {file.name}")
    file.write_text(text.replace(before, after), encoding="utf-8")

def extract(root, url, sha256):
    if root.exists():
        raise FileExistsError("Choose a fresh output directory")
    with urllib.request.urlopen(url, timeout=90) as response:
        data = response.read()
    if hashlib.sha256(data).hexdigest() != sha256:
        raise ValueError("Unexpected source archive")
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz") as tar:
        tar.extractall(root, filter="data")

def prepare(root, camera_only=False, desktop=False):
    extract(root, ARCHIVE, SHA256)
    dest = root / "windows" / "easylink"
    dest.mkdir()
    sources = [HERE / name for name in (
        "RemoteOutput.h", "RemoteOutput.cpp", "PipeWriter.h", "PipeWriter.cpp", "MediaBlocks.h",
    )] + [HERE.parent / "camera" / name for name in ("CameraPipe.h", "CameraUser.h")]
    if not camera_only:
        sources += [HERE.parent / "audio" / name for name in (
            "AudioFeed.h", "AudioFeed.cpp", "EndpointPolicy.h", "RenderQueue.h",
        )]
    if desktop:
        sources.append(HERE / "AudioProbe.h")
    if not camera_only and not desktop:
        shutil.copyfile(HERE / "easylink_output.dart", root / "lib" / "easylink_output.dart")
    for path in sources:
        shutil.copyfile(path, dest / path.name)
    shutil.copyfile(HERE.parents[1] / "LICENSE", dest / "LICENSE")
    cpp = root / "common" / "cpp"
    header = cpp / "include" / "flutter_webrtc.h"
    impl = cpp / "src" / "flutter_webrtc.cc"
    replace(header, '#include "flutter_common.h"',
            '#include "flutter_common.h"\n#include "easylink/RemoteOutput.h"')
    replace(header, "  void initLoggerCallback(",
            "  easylink::RemoteOutput outputs_;\n  void initLoggerCallback(")
    anchor = '  if (method_call.method_name().compare("createPeerConnection") == 0) {'
    if desktop:
        replace(header, '#include "easylink/RemoteOutput.h"',
                '#include "easylink/RemoteOutput.h"\n#include "easylink/AudioProbe.h"')
        replace(header, "  easylink::RemoteOutput outputs_;",
                "  easylink::AudioProbe audio_probe_;\n  easylink::RemoteOutput outputs_;")
        before_init = "  // Everything below needs the factory. If the Dart side never called"
        replace(impl, before_init, """  if (method_call.method_name() == "easylinkIsolatedAudio") {
    result->Success(EncodableValue(true));
    return;
  }
  if (method_call.method_name() == "easylinkAudioLevel" && method_call.arguments() &&
      TypeIs<EncodableMap>(*method_call.arguments())) {
    const auto args = GetValue<EncodableMap>(*method_call.arguments());
    result->Success(EncodableValue(outputs_.ReadLevel(findString(args, "connection"),
        findString(args, "track"))));
    return;
  }
  if (method_call.method_name() == "easylinkAudioStatus") {
    if (method_call.arguments() && TypeIs<EncodableMap>(*method_call.arguments()) &&
        findBoolean(GetValue<EncodableMap>(*method_call.arguments()), "last")) {
      result->Success(EncodableValue(outputs_.AudioStatus(true)));
    } else {
      audio_probe_.Query(task_runner_, std::move(result));
    }
    return;
  }
""" + before_init)
        replace(impl, anchor, """  if (method_call.method_name() == "easylinkMonitorAudio" && method_call.arguments() &&
      TypeIs<EncodableMap>(*method_call.arguments())) {
    const auto args = GetValue<EncodableMap>(*method_call.arguments());
    const auto id = findString(args, "connection");
    const bool ok = outputs_.Monitor(PeerConnectionForId(id), id,
        findString(args, "track"), findBoolean(args, "enabled"));
    result->Success(EncodableValue(ok));
    return;
  }
""" + anchor)
        # A generic volume setter cannot authorize remote playout.
        replace(impl, "    audioTrack->SetVolume(volume.value());", """    if (volume.value() != 0.0) {
      result->Error("setVolume", "Use the EasyLink remote audio monitor");
      return;
    }
    audioTrack->SetVolume(0.0);""")
    replace(impl, anchor, """  // EasyLink: the only entry point that can authorize remote output.
  if (method_call.method_name() == "easylinkOutput" && method_call.arguments() &&
      TypeIs<EncodableMap>(*method_call.arguments())) {
    const auto args = GetValue<EncodableMap>(*method_call.arguments());
    const auto id = findString(args, "connection");
    std::optional<bool> muted;
    const auto flag = args.find(EncodableValue("muted"));
    if (flag != args.end() && TypeIs<bool>(flag->second))
      muted = GetValue<bool>(flag->second);
    const bool ok = outputs_.Command(PeerConnectionForId(id), id,
        findString(args, "track"), findString(args, "kind"),
        findString(args, "action"), findBoolean(args, "confirmed"), findBoolean(args, "mirror"), muted);
    result->Success(EncodableValue(ok));
    return;
  }
""" + anchor)
    for op in ("Close", "Dispose"):
        line = f"    RTCPeerConnection{op}(pc, peerConnectionId, std::move(result));"
        replace(impl, line, "    outputs_.Disconnect(peerConnectionId);\n" + line)
    disable = "      track->set_enabled(GetValue<bool>(enable));"
    replace(impl, disable,
            "      if (!GetValue<bool>(enable)) outputs_.Disable(track_id);\n" + disable)
    if desktop:
        observer = cpp / "src" / "flutter_peerconnection.cc"
        replace(observer, '#include "flutter_peerconnection.h"',
                '#include "flutter_peerconnection.h"\n#include "easylink/RemoteOutput.h"')
        # Cover both Unified Plan and legacy streams before publishing events.
        for method in ("OnAddTrack", "OnTrack"):
            source = observer.read_text(encoding="utf-8")
            start = source.index("void FlutterPeerConnectionObserver::" + method + "(")
            end = source.index("    remote_tracks_[", start)
            block = source[start:end]
            replace(observer, block, block + "    easylink::RemoteOutput::Silence(track.get());\n")
        marker = "  for (scoped_refptr<RTCAudioTrack> track : audio_tracks.std_vector()) {"
        replace(observer, marker, marker + "\n    easylink::RemoteOutput::Silence(track.get());")
    elif not camera_only:
        # The lab Dart client uses SetVolume. The camera-only client keeps
        # upstream mute behavior and never enables a separate audio sink.
        observer = cpp / "src" / "flutter_peerconnection.cc"
        store = "    remote_tracks_[track->id().std_string()] = track;\n  }\n  EncodableMap params;"
        replace(observer, store, """    if (track->kind().std_string() == "audio")
      static_cast<RTCAudioTrack*>(track.get())->SetVolume(0.0);
""" + store)
    # Unified Plan can emit OnTrack without OnAddStream. In that case the
    # Windows preview renderer needs to look up the track on this exact PC.
    renderer = cpp / "src" / "flutter_video_renderer.cc"
    replace(renderer, """    } else {
      renderer->SetVideoTrack(nullptr);
    }""", """    } else {
      // EasyLink: use the remote receiver, not a local track with a matching ID.
      scoped_refptr<RTCVideoTrack> video;
      auto* pc = base_->PeerConnectionForId(owner_tag);
      if (pc && !track_id.empty()) {
        for (const auto& rx : pc->receivers().std_vector()) {
          auto track = rx->track();
          if (track && track->kind().std_string() == "video" &&
              track->id().std_string() == track_id) {
            video = static_cast<RTCVideoTrack*>(track.get());
            break;
          }
        }
      }
      renderer->SetVideoTrack(video);
    }""")
    cmake = root / "windows" / "CMakeLists.txt"
    extra = ['  "easylink/RemoteOutput.cpp"', '  "easylink/PipeWriter.cpp"']
    libs = ["  advapi32.lib"]
    if not camera_only:
        extra.append('  "easylink/AudioFeed.cpp"')
        libs.extend(["  propsys.lib", "  cfgmgr32.lib", "  setupapi.lib"])
        flags = "target_compile_definitions(${PLUGIN_NAME} PRIVATE FLUTTER_PLUGIN_IMPL)"
        audio_mode = "EASYLINK_DESKTOP_AUDIO" if desktop else "EASYLINK_LAB_AUDIO"
        replace(cmake, flags, flags + "\ntarget_compile_definitions(${PLUGIN_NAME} PRIVATE " + audio_mode + ")")
    anchor = '  "application_loopback_capturer.cc"'
    replace(cmake, anchor, "\n".join(extra + [anchor]))
    replace(cmake, "  avrt.lib", "\n".join(libs + ["  avrt.lib"]))
    # Also pin the binary download if no preinstalled SDK was provided.
    sdk = root / "third_party" / "CMakeLists.txt"
    replace(sdk, "      STATUS download_status",
            "      TLS_VERIFY ON\n      EXPECTED_HASH SHA256=07bbc368878aa79b4e1dc30f94f6184f34ce6d9b7bec48452b0850221be98120\n      STATUS download_status")


def prepare_client(root):
    extract(root, CLIENT_ARCHIVE, CLIENT_SHA256)
    prepare(root / "plugin")
    (root / f"EasyLink-{CLIENT_REV}").rename(root / "EasyLink")
    app = root / "EasyLink" / "app"
    # Do not let a parent Git checkout affect patch paths.
    env = dict(os.environ, GIT_CEILING_DIRECTORIES=str(app.parent))
    patch = (HERE / "client.patch").read_text(encoding="utf-8").encode("utf-8")
    subprocess.run(["git", "apply", "--whitespace=error", "-"], input=patch,
                   cwd=app, env=env, check=True)
    if "EasyLinkOutput(" not in (app / "lib/media.dart").read_text(encoding="utf-8"):
        raise ValueError("Failed to apply EasyLink integration")
    shutil.copyfile(HERE / "output_test.dart", app / "test/output_test.dart")
    print("Prepared isolated Windows and Android lab app:", app)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--camera-only", action="store_true",
                      help="Generate a standalone flutter_webrtc plugin without lab audio or UI")
    mode.add_argument("--desktop", action="store_true",
                      help="Generate the standalone camera and isolated audio plugin")
    mode.add_argument("--client", action="store_true",
                        help="Include the paired EasyLink Android and Windows experiment")
    parser.add_argument("--core", action="store_true",
                        help="Stage pinned EasyLink-Core sources for native builds")
    args = parser.parse_args()
    if args.core and not args.client:
        parser.error("--core needs --client")
    if args.client:
        prepare_client(args.destination.resolve())
    else:
        prepare(args.destination.resolve(), camera_only=args.camera_only, desktop=args.desktop)
    if args.core:
        root = args.destination.resolve()
        extract(root / "core-source", CORE_ARCHIVE, CORE_SHA256)
        (root / "core-source" / f"EasyLink-Core-{CORE_REV}").rename(root / "EasyLink-Core")
        (root / "core-source").rmdir()
        print("Prepare LocalSend and build EasyLink-Core before compiling the Windows app.")
