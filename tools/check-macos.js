// Run with macOS osascript (JavaScript for Automation), not Node.js.
function run(args) {
    ObjC.import('stdlib');
    var target = args.length ? args[0] : 'both';
    if (args.length > 1 || ['camera', 'microphone', 'both'].indexOf(target) < 0) {
        console.log('Usage: osascript -l JavaScript tools/check-macos.js [camera|microphone|both]');
        $.exit(2);
    }
    try {
        ObjC.import('AVFoundation');
        var missing = false;
        var media = {camera: $.AVMediaTypeVideo, microphone: $.AVMediaTypeAudio};
        Object.keys(media).forEach(function (kind) {
            if (target !== 'both' && target !== kind) return;
            // The legacy enumerator covers audio inputs and external virtual cameras.
            var devices = $.AVCaptureDevice.devicesWithMediaType(media[kind]);
            var found = false;
            for (var i = 0; i < devices.count; i++) {
                var name = ObjC.unwrap(devices.objectAtIndex(i).localizedName);
                if (name.toLowerCase().indexOf('easylink ' + kind) >= 0) {
                    found = true;
                    break;
                }
            }
            console.log(kind + (found ? ' FOUND' : ' MISSING'));
            if (!found) missing = true;
        });
        if (missing) $.exit(1);
    } catch (error) {
        console.log('Capture device query failed: ' + error);
        $.exit(2);
    }
}
