"""Prepare the MIT-licensed COM sample in the build tree, never in the source tree."""
import hashlib
import io
from pathlib import Path
import re
import sys
import tarfile
import urllib.request

CAMERA = "626f8b19c5f367602f2e89c6b314573d3776c9df"
WIL = "8bab4b25e77415ee737d2f3cd547c989c73bd920"
CAMERA_HASH = "d4c4217684d76e6e5934114a4d9ade0d0e6249fef70462d5cc451e3613674eec"
WIL_HASH = "7424257f15ad7ef0bbe85d386e00902be1d09355b6f81812db58cd11ef35e958"
SAMPLE = "Samples/VirtualCamera/VirtualCameraMediaSource/"
HERE = Path(__file__).resolve().parent


def fetch(output, repo, commit, digest):
    archive = output / f"{repo}-{commit}.tar.gz"
    if archive.exists():
        data = archive.read_bytes()
    else:
        url = f"https://codeload.github.com/microsoft/{repo}/tar.gz/{commit}"
        with urllib.request.urlopen(url, timeout=90) as response:
            data = response.read()
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f"{repo}: archive integrity check failed")
    if not archive.exists():
        archive.write_bytes(data)
    return tarfile.open(fileobj=io.BytesIO(data), mode="r:gz")


def replace_between(text, start, end, replacement=""):
    a = text.index(start)
    b = text.index(end, a + len(start))
    return text[:a] + replacement + text[b:]


def adapt(name, text):
    if name == "pch.h":
        text = replace_between(text, '#include "EventHandler.h"', '#include "SimpleFrameGenerator.h"',
                               '#include "CameraId.h"\n')
        text = replace_between(text, '#include "HWMediaSource.h"', '#include "VirtualCameraMediaSource.h"')
        text = replace_between(text, '#include "winrt', '#pragma comment(lib, "mfuuid")')
        text = replace_between(text, 'inline void DebugPrint', 'namespace wilEx',
                               '#define DEBUG_MSG(...) ((void)0)\n\n')
    elif name == "VirtualCameraMediaSourceActivate.h":
        clsid = re.search(r'\{([A-F0-9-]{36})\}', (HERE / "CameraId.h").read_text()).group(1)
        text = text.replace('7B89B92E-FE71-42D0-8A41-E137D06EA184', clsid)
        text = replace_between(text, '        winrt::com_ptr<winrt::WindowsSample::implementation::HW', '    };')
    elif name == "VirtualCameraMediaSourceActivate.cpp":
        # No path from an activation request to a physical webcam.
        text = replace_between(text, '        bool bIsWrappingCamera', '    // IMFAttributes', """
        try {
            m_spSimpleMediaSrc = winrt::make_self<SimpleMediaSource>();
            RETURN_IF_FAILED(m_spSimpleMediaSrc->Initialize(this));
            return m_spSimpleMediaSrc->QueryInterface(riid, ppv);
        } catch (...) { return winrt::to_hresult(); }
    }

    IFACEMETHODIMP VirtualCameraMediaSourceActivate::ShutdownObject()
    {
        if (m_spSimpleMediaSrc) m_spSimpleMediaSrc->Shutdown();
        return DetachObject();
    }

    IFACEMETHODIMP VirtualCameraMediaSourceActivate::DetachObject()
    {
        m_spSimpleMediaSrc = nullptr;
        return S_OK;
    }

""")
        text = text.replace('        RETURN_IF_FAILED(m_spActivateAttributes->SetUINT32(MF_VIRTUALCAMERA_PROVIDE_ASSOCIATED_CAMERA_SOURCES, 1));', '')
    elif name == "SimpleMediaSource.cpp":
        text = text.replace('RETURN_IF_FAILED(pActivateAttributes->CopyAllItems(m_spAttributes.get()));',
                            '''RETURN_IF_FAILED(pActivateAttributes->CopyAllItems(m_spAttributes.get()));
            // The binding is for our stream only, not public stream metadata.
            (void)m_spAttributes->DeleteItem(kCameraOwner);
            (void)m_spAttributes->DeleteItem(kCameraWriterPid);''')
        text = text.replace('Initialize(this, i, MFSampleAllocatorUsage_UsesProvidedAllocator)',
                            'Initialize(this, i, MFSampleAllocatorUsage_UsesProvidedAllocator, pAttributes)')
        text = replace_between(text, '        if (ulPropertyLength <', '    IFACEMETHODIMP SimpleMediaSource::KsMethod',
                               '        return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND);\n    }\n\n')
        text = replace_between(text, '        // High Frame Rate', '        // Se the profile')
        text = replace_between(text, '        // The MF_VIRTUALCAMERA_CONFIGURATION', '        return S_OK;')
    elif name == "SimpleMediaStream.h":
        text = text.replace('MFSampleAllocatorUsage allocatorUsage);',
                            'MFSampleAllocatorUsage allocatorUsage, IMFAttributes* activation);')
        text = replace_between(text, '        void SetRGBMask', '    private:')
        text = text.replace('uint32_t m_rgbMask = KSPROPERTY_SIMPLEMEDIASOURCE_CUSTOMCONTROL_COLORMODE_BLUE;',
                            'wchar_t m_ownerSid[256]{};\n        UINT32 m_writerPid{};')
    elif name == "SimpleMediaStream.cpp":
        text = replace_between(text, '#define NUM_IMAGE_ROWS', 'namespace winrt', """
#define NUM_IMAGE_ROWS 720
#define NUM_IMAGE_COLS 1280

""")
        text = text.replace('MFSampleAllocatorUsage allocatorUsage\n',
                            'MFSampleAllocatorUsage allocatorUsage, IMFAttributes* activation\n')
        text = text.replace('        m_parent = pSource;', """
        // A missing or malformed SID never authorizes the pipe reader.
        if (!activation || FAILED(activation->GetString(kCameraOwner, m_ownerSid, ARRAYSIZE(m_ownerSid), nullptr)))
            m_ownerSid[0] = 0;
        if (!activation || FAILED(activation->GetUINT32(kCameraWriterPid, &m_writerPid)))
            m_writerPid = 0;
        m_parent = pSource;""")
        text = text.replace('NUM_MEDIATYPES = 2', 'NUM_MEDIATYPES = 1')
        text = replace_between(text, '        mediaTypeList[0] =', '        RETURN_IF_FAILED(MFCreateAttributes', """
        RETURN_IF_FAILED(spMediaType->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709));
        RETURN_IF_FAILED(spMediaType->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235));
        mediaTypeList[0] = spMediaType.detach();

""")
        text = replace_between(text, '        LONG pitch =', '        wil::com_ptr_nothrow<IMF2DBuffer2>')
        text = replace_between(text, '        RETURN_IF_FAILED(buffer2D->Lock2DSize', '        RETURN_IF_FAILED(sample->SetSampleTime',
                               '        RETURN_IF_FAILED(m_spFrameGenerator->CreateFrame(buffer2D.get()));\n')
        text = text.replace('m_spFrameGenerator->Initialize(m_spMediaType.get())',
                            'm_spFrameGenerator->Initialize(m_spMediaType.get(), m_ownerSid, m_writerPid)')
        text = text.replace('        m_streamState = MF_STREAM_STATE_STOPPED;',
                            '        m_spFrameGenerator.reset();\n        m_streamState = MF_STREAM_STATE_STOPPED;')
    elif name == 'winrtCommon.cpp':
        text = text.replace("WINRT_EXPORT namespace", "namespace")
    return text


def main(output):
    output.mkdir(parents=True, exist_ok=True)
    with fetch(output, "Windows-Camera", CAMERA, CAMERA_HASH) as archive:
        for name in ("pch.h", "dllmain.cpp", "winrtCommon.cpp", "VirtualCameraMediaSource.def",
                     "VirtualCameraMediaSourceActivate.h", "VirtualCameraMediaSourceActivate.cpp",
                     "SimpleMediaSource.h", "SimpleMediaSource.cpp", "SimpleMediaStream.h", "SimpleMediaStream.cpp"):
            original = archive.extractfile(f"Windows-Camera-{CAMERA}/{SAMPLE}{name}").read()
            text = adapt(name, original.decode("utf-8-sig").replace("\r\n", "\n"))
            (output / name).write_text(text, encoding="utf-8")
    # Replace the sample's CLSID, camera-wrapper modes and color controls.
    (output / "VirtualCameraMediaSource.h").write_text('#pragma once\n#include "CameraId.h"\n')
    with fetch(output, "wil", WIL, WIL_HASH) as archive:
        prefix = f"wil-{WIL}/include/wil/"
        for item in archive:
            if item.isfile() and item.name.startswith(prefix):
                path = output / 'wil' / item.name[len(prefix):]
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(archive.extractfile(item).read())


if __name__ == '__main__':
    main(Path(sys.argv[1]))
