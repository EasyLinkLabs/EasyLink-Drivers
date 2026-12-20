"""Generate an isolated MS-PL sample derivative. No installation or signing."""
from pathlib import Path
import shutil
import subprocess
import sys

PIN = 'bc620750290b6bd463a8168ade5e54255ab9cac7'
here = Path(__file__).resolve().parent
repo = Path(sys.argv[1]).resolve()
dest = Path(sys.argv[2]).resolve()
if subprocess.check_output(['git','-C',str(repo),'rev-parse','HEAD'],text=True).strip() != PIN:
    raise SystemExit('Use Microsoft Windows-driver-samples at '+PIN)
if dest.exists():
    raise SystemExit('Use a new output directory')
dest.mkdir(parents=True)
for name in ['Directory.Build.props','LICENSE','packages.config']:
    shutil.copyfile(repo/name,dest/name)
# The 28000.3231 kit dropped the VS 2022 (MSBuild 17) driver tasks.
for name in ('Directory.Build.props', 'packages.config'):
    path=dest/name
    data=path.read_text(encoding='utf-8-sig')
    if '10.0.28000.3231' not in data:
        raise SystemExit('Unexpected WDK references')
    path.write_text(data.replace('10.0.28000.3231', '10.0.26100.6584'),encoding='utf-8')
cfg=dest/'packages.config'
cfg.write_text(''.join(line for line in cfg.read_text(encoding='utf-8-sig').splitlines(True)
                       if '.arm64' not in line),encoding='utf-8')
sample=dest/'audio/simpleaudiosample'
shutil.copytree(repo/'audio/simpleaudiosample',sample)
src=sample/'Source'
for h in ['Pipe.h','WavePipe.h']:
    shutil.copyfile(here/h,src/'Inc'/h)

def edit(file, func, encoding='utf-8'):
    path=src/file
    data=path.read_text(encoding=encoding)
    path.write_text(func(data),encoding=encoding)

def sub(s,old,new,count=1):
    if s.count(old)!=count: raise SystemExit('Unexpected sample revision near '+old)
    return s.replace(old,new)

def between(s,start,end,insert=''):
    left=s.index(start)
    right=s.index(end,left)
    return s[:left]+insert+s[right:]

edit('Inc/common.h',lambda text: sub(text, 'DECLARE_INTERFACE_(IAdapterCommon, IUnknown)\n{',
  '#include "WavePipe.h"\nDECLARE_INTERFACE_(IAdapterCommon, IUnknown)\n{\n    STDMETHOD_(EasyLinkWavePipe*, GetPipe)(THIS) PURE;'))
def adapter(s):
    s=sub(s,'    private:\n        PSERVICEGROUP','    private:\n        EasyLinkWavePipe m_pipe;\n        PSERVICEGROUP')
    s=sub(s,'        DECLARE_STD_UNKNOWN();','        STDMETHODIMP_(EasyLinkWavePipe*) GetPipe() { return &m_pipe; }\n        DECLARE_STD_UNKNOWN();')
    return sub(s,'    DPF_ENTER(("[CAdapterCommon::Init]"));','    m_pipe.Init();\n    DPF_ENTER(("[CAdapterCommon::Init]"));')
edit('Main/common.cpp',adapter)

def stream(s):
    s=between(s,'    if (m_bCapture)\n    {\n        ReadRegistrySettings();','    // Register this stream.', '''    if (m_pWfExt->Format.nChannels != 2 || m_pWfExt->Format.nSamplesPerSec != 48000 ||
        m_pWfExt->Format.wBitsPerSample != 16 || m_pWfExt->Format.nBlockAlign != 4)
        return STATUS_NO_MATCH;
    if (!m_bCapture) m_pMiniport->GetAdapterCommObj()->GetPipe()->Protect(false);

''')
    s=between(s,'    if (!m_bCapture && (!g_DoNotCreateDataFiles))','    PHYSICAL_ADDRESS highAddress;')
    s=between(s,'            // Wait until all work items are completed.','            break;',
              '            m_pMiniport->GetAdapterCommObj()->GetPipe()->Reset();\n')
    s=between(s,'        if (!g_DoNotCreateDataFiles)\n        {\n            // Read from buffer', '    }\n    \n    // Increment the DMA position','        ReadBytes(ByteDisplacement);\n')
    s=sub(s,'        m_ToneGenerator.GenerateSine(m_pDmaBuffer + bufferOffset, runWrite);',
          '        m_pMiniport->GetAdapterCommObj()->GetPipe()->Read(m_pDmaBuffer + bufferOffset, runWrite);')
    s=sub(s,'        m_SaveData.WriteData(m_pDmaBuffer + bufferOffset, runWrite);',
          '        m_pMiniport->GetAdapterCommObj()->GetPipe()->Write(m_pDmaBuffer + bufferOffset, runWrite);')
    s=sub(s,'    m_SaveData.Disable(drmRights->CopyProtect);',
          '    if (!m_bCapture) m_pMiniport->GetAdapterCommObj()->GetPipe()->Protect(\n        !NT_SUCCESS(ntStatus) || drmRights->CopyProtect || drmRights->DigitalOutputDisable);')
    s=s.replace('Write sine wave to buffer.', 'Read the current EasyLink feed, otherwise silence.')
    s=s.replace('using a sine wave generator','from the dedicated render pin')
    s=s.replace('and saves the data in a file.', 'into an in-memory FIFO.')
    return s
edit('Main/minwavertstream.cpp',stream)
def formats(s):
    s=s.replace('MICARRAY_32_BITS_PER_SAMPLE_PCM','MICARRAY_16_BITS_PER_SAMPLE_PCM')
    s=sub(s,'PCM         32      // 32 Bits','PCM         16      // 16 Bits')
    s=sub(s,'384000,\n                8,\n                32,','192000,\n                4,\n                16,')
    s=sub(s,'            32,\n            KSAUDIO_SPEAKER_STEREO','            16,\n            KSAUDIO_SPEAKER_STEREO')
    return s.replace('48 KHz 32-bit','48 KHz 16-bit')
edit('Filters/micarraywavtable.h',formats)
def inf(s):
    for name in ('Simple Audio Sample Wave Speaker','Simple Audio Sample Topology Speaker'):
        s=sub(s,name,'EasyLink Feed')
    for name in ('Simple Audio Sample Wave Microphone Array - Front','Simple Audio Sample Topology Microphone Array - Front','Internal Microphone Array - Front'):
        s=sub(s,name,'EasyLink Microphone')
    s=s.replace('Virtual Audio Device (WDM) - Simple Audio Sample','EasyLink Audio')
    s=s.replace('TODO-Set-Manufacturer','EasyLinkLabs').replace('TODO-Set-Provider','EasyLinkLabs')
    s=s.replace('TODO-Set-Copyright','Microsoft and EasyLink contributors')
    s=s.replace('SimpleAudioSample','EasyLinkAudio').replace('simpleaudiosample.sys','easylinkaudio.sys')
    key=r'HKR,EP\0,%PKEY_AudioEndpoint_Association%,,%KSNODETYPE_ANY%'
    s=sub(s,key,key+'\n'+r'HKR,EP\0,%PKEY_AudioDevice_NeverSetAsDefaultEndpoint%,0x00010001,0x00000307',2)
    return sub(s,';Localizable','PKEY_AudioDevice_NeverSetAsDefaultEndpoint = "{F3E80BEF-1723-4FF2-BCC4-7F83DC5E46D4},3"\n;Localizable')
edit('Main/SimpleAudioSample.inx',inf,'utf-16')
edit('Main/Main.vcxproj',lambda s: sub(s,'<TargetName>SimpleAudioSample</TargetName>','<TargetName>EasyLinkAudio</TargetName>',4),'utf-8-sig')
print('Prepared EasyLink Audio in',sample)
