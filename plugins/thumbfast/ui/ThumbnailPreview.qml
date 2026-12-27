import QtQuick

Item {
    id: root
    property var pluginApi: null
    property var theme: null
    property var seekHover: ({
        active: false,
        ratio: 0.0,
        seconds: 0.0,
        anchorX: 0.0,
        anchorY: 0.0,
        osdWidth: 0.0,
        osdHeight: 0.0
    })

    readonly property color bgColor: theme ? theme.osdBg : "#E6141416"
    readonly property color borderColor: theme ? theme.surfaceBorderStrong : "#4DFFFFFF"
    readonly property color textMutedColor: theme ? theme.textMuted : "#ADADB5"
    readonly property string fontBody: theme ? theme.fontFamilyBody : "sans-serif"

    readonly property bool hoverActive: Boolean(seekHover && seekHover.active)
    readonly property real hoverSec: seekHover && seekHover.seconds !== undefined ? Number(seekHover.seconds) : 0.0
    readonly property real anchorX: seekHover && seekHover.anchorX !== undefined ? Number(seekHover.anchorX) : 0.0
    readonly property real anchorY: seekHover && seekHover.anchorY !== undefined ? Number(seekHover.anchorY) : 0.0
    readonly property real containerW: (seekHover && seekHover.osdWidth > 0) ? Number(seekHover.osdWidth) : root.width

    property int maxHeightPx: 148
    property int bucketStepSec: 5
    property int debounceIntervalMs: 140
    property string ffmpegBin: "ffmpeg"

    property string currentMediaKey: ""
    property int pendingBucketSec: -1
    property int activeJobId: -1
    property string displayedImageUrl: ""
    property real displayedAspect: 16.0 / 9.0
    property bool busy: false
    property bool warnedMissingFfmpeg: false
    property var cachedRelFiles: []

    anchors.fill: parent

    function clampInt(v, minV, maxV, fallbackV) {
        var n = Number(v);
        if (isNaN(n)) return fallbackV;
        return Math.max(minV, Math.min(maxV, Math.round(n)));
    }

    function syncSettings() {
        if (!pluginApi) return;
        maxHeightPx = clampInt(pluginApi.settings.get("maxHeight"), 80, 280, 148);
        bucketStepSec = clampInt(pluginApi.settings.get("bucketSeconds"), 1, 30, 5);
        debounceIntervalMs = clampInt(pluginApi.settings.get("debounceMs"), 40, 500, 140);
        var bin = String(pluginApi.settings.get("ffmpegPath") || "ffmpeg").trim();
        ffmpegBin = bin.length > 0 ? bin : "ffmpeg";
    }

    function computeMediaKey() {
        if (!pluginApi || !pluginApi.player) return "";
        var p = pluginApi.player;
        var raw = String(p.accountId || 0) + "_" + String(p.torrentId || 0) + "_" + String(p.fileId || 0);
        if (raw === "0_0_0") {
            var basis = String(p.filename || p.title || p.streamUrl || "media");
            var h = 2166136261;
            for (var i = 0; i < basis.length; ++i) {
                h ^= basis.charCodeAt(i);
                h = (h * 16777619) >>> 0;
            }
            return "m_" + h.toString(16);
        }
        return raw;
    }

    function relPathForBucket(sec) {
        return "thumb_" + currentMediaKey + "_" + String(sec) + ".jpg";
    }

    function cancelActiveJob() {
        if (activeJobId > 0 && pluginApi && pluginApi.process) {
            pluginApi.process.cancel(activeJobId);
        }
        activeJobId = -1;
        busy = false;
    }

    function pruneCachedFiles(keepLimit) {
        if (!pluginApi || !pluginApi.storage) return;
        while (cachedRelFiles.length > keepLimit) {
            var oldest = cachedRelFiles.shift();
            pluginApi.storage.remove(oldest);
        }
    }

    function resetSession() {
        debounceTimer.stop();
        cancelActiveJob();
        currentMediaKey = computeMediaKey();
        pendingBucketSec = -1;
        displayedImageUrl = "";
        warnedMissingFfmpeg = false;
        pruneCachedFiles(0);
    }

    function schedulePreview() {
        if (!hoverActive || !pluginApi || !pluginApi.player) {
            debounceTimer.stop();
            return;
        }
        var player = pluginApi.player;
        if (!player.hasMedia || !player.streamUrl || player.streamUrl.length === 0 || player.duration <= 0) {
            return;
        }
        if (currentMediaKey.length === 0) {
            currentMediaKey = computeMediaKey();
        }
        var step = Math.max(1, bucketStepSec);
        var maxSec = Math.max(0, Math.floor(player.duration - 0.5));
        var bucket = Math.max(0, Math.min(maxSec, Math.round(hoverSec / step) * step));
        pendingBucketSec = bucket;

        var rel = relPathForBucket(bucket);
        if (pluginApi.storage.exists(rel)) {
            debounceTimer.stop();
            displayedImageUrl = pluginApi.storage.resolveFileUrl(rel);
            return;
        }
        debounceTimer.restart();
    }

    function requestBucketFrame(bucketSec) {
        if (!pluginApi || !pluginApi.player || !pluginApi.process || !pluginApi.storage) return;
        var player = pluginApi.player;
        var streamUrl = String(player.streamUrl || "");
        if (streamUrl.length === 0) return;

        var rel = relPathForBucket(bucketSec);
        if (pluginApi.storage.exists(rel)) {
            displayedImageUrl = pluginApi.storage.resolveFileUrl(rel);
            return;
        }

        var mediaSnapshot = currentMediaKey;
        var outPath = pluginApi.storage.resolveFilePath(rel);
        if (!outPath || outPath.length === 0) return;

        cancelActiveJob();
        busy = true;

        var args = [
            "-hide_banner",
            "-loglevel", "error",
            "-y",
            "-ss", String(bucketSec),
            "-i", streamUrl,
            "-frames:v", "1",
            "-an",
            "-sn",
            "-vf", "scale=-2:" + String(maxHeightPx) + ":flags=fast_bilinear",
            "-q:v", "5",
            outPath
        ];

        activeJobId = pluginApi.process.run(ffmpegBin, args, { timeoutMs: 8000 }, function(res) {
            if (!res) return;
            if (res.canceled) return;
            activeJobId = -1;
            busy = false;
            if (mediaSnapshot !== root.currentMediaKey) return;

            if (res.ok && pluginApi.storage.exists(rel)) {
                if (cachedRelFiles.indexOf(rel) === -1) {
                    cachedRelFiles.push(rel);
                    pruneCachedFiles(40);
                }
                if (root.hoverActive) {
                    displayedImageUrl = pluginApi.storage.resolveFileUrl(rel);
                }
            } else if (!res.ok && !warnedMissingFfmpeg && res.error &&
                       (res.error.indexOf("not found") !== -1 || res.error.indexOf("Failed to start") !== -1)) {
                warnedMissingFfmpeg = true;
                pluginApi.ui.showToast("Seek Thumbnails: '" + ffmpegBin + "' not found on PATH", "warning");
            }
        });
    }

    Component.onCompleted: syncSettings()
    Component.onDestruction: resetSession()

    onHoverActiveChanged: {
        if (hoverActive) {
            schedulePreview();
        } else {
            debounceTimer.stop();
            cancelActiveJob();
        }
    }

    onHoverSecChanged: {
        if (hoverActive) schedulePreview();
    }

    Timer {
        id: debounceTimer
        interval: root.debounceIntervalMs
        repeat: false
        onTriggered: {
            if (root.hoverActive && root.pendingBucketSec >= 0) {
                root.requestBucketFrame(root.pendingBucketSec);
            }
        }
    }

    Connections {
        target: pluginApi ? pluginApi.settings : null
        ignoreUnknownSignals: true
        function onChanged(key) {
            root.syncSettings();
        }
    }

    Connections {
        target: pluginApi ? pluginApi.player : null
        ignoreUnknownSignals: true
        function onMediaLoaded() { root.resetSession(); }
        function onEnded() { root.resetSession(); }
        function onStateChanged() {
            if (pluginApi && pluginApi.player && !pluginApi.player.hasMedia) {
                root.resetSession();
            }
        }
    }

    Rectangle {
        id: previewCard
        readonly property bool shown: root.hoverActive && (root.displayedImageUrl.length > 0 || root.busy)
        readonly property real frameW: Math.max(120, Math.min(340, Math.round(root.maxHeightPx * root.displayedAspect)))
        readonly property real cardPad: 4
        width: frameW + cardPad * 2
        height: root.maxHeightPx + cardPad * 2
        x: Math.max(16, Math.min(root.containerW - width - 16, root.anchorX - width / 2))
        y: Math.max(16, root.anchorY - 40 - height)
        radius: 10
        color: root.bgColor
        border.color: root.borderColor
        border.width: 1
        opacity: shown ? 1.0 : 0.0
        visible: opacity > 0.01

        Behavior on opacity {
            NumberAnimation { duration: 100 }
        }

        Rectangle {
            anchors.fill: parent
            anchors.margins: previewCard.cardPad
            radius: 7
            color: "#0C0C0E"
            clip: true

            Image {
                id: previewImg
                anchors.fill: parent
                source: root.displayedImageUrl
                visible: root.displayedImageUrl.length > 0 && status === Image.Ready
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                cache: false
                onStatusChanged: {
                    if (status === Image.Ready && implicitHeight > 0 && implicitWidth > 0) {
                        root.displayedAspect = implicitWidth / implicitHeight;
                    }
                }
            }

            Text {
                anchors.centerIn: parent
                visible: root.busy && previewImg.status !== Image.Ready
                text: "Loading preview..."
                textFormat: Text.PlainText
                color: root.textMutedColor
                font.family: root.fontBody
                font.pixelSize: 11
            }
        }
    }
}
