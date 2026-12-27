import QtQuick
import QtQuick.Layouts

Item {
    id: root
    property var pluginApi: null
    property var theme: null

    readonly property color bgCard: theme ? theme.osdBg : "#E6141416"
    readonly property color borderCard: theme ? theme.surfaceBorderStrong : "#4DFFFFFF"
    readonly property color accentColor: theme ? theme.osdAccent : "#FFFFFF"
    readonly property color textPrimary: theme ? theme.osdText : "#FFFFFF"
    readonly property color textMuted: theme ? theme.textMuted : "#ADADB5"
    readonly property string fontBody: theme ? theme.fontFamilyBody : "sans-serif"

    property bool recognizing: false
    property int activeJobId: -1
    property int generationId: 0
    property bool cardVisible: false
    property string cardHeader: ""
    property string cardTitle: ""
    property string cardSubtitle: ""
    property bool cardError: false

    anchors.fill: parent

    function cleanupTempAudio() {
        if (pluginApi && pluginApi.storage && pluginApi.storage.exists("clip_sample.wav")) {
            pluginApi.storage.remove("clip_sample.wav");
        }
    }

    function cancelActive() {
        generationId += 1;
        recognizing = false;
        if (activeJobId > 0 && pluginApi && pluginApi.process) {
            pluginApi.process.cancel(activeJobId);
        }
        activeJobId = -1;
        timeoutWatchdog.stop();
        cleanupTempAudio();
    }

    function showCard(header, title, subtitle, isErr, durationMs) {
        cardHeader = header;
        cardTitle = title;
        cardSubtitle = subtitle;
        cardError = Boolean(isErr);
        cardVisible = true;
        if (durationMs > 0) {
            hideCardTimer.interval = durationMs;
            hideCardTimer.restart();
        } else {
            hideCardTimer.stop();
        }
    }

    function logMatch(artist, title, backendUsed) {
        if (!pluginApi || !pluginApi.storage) return;
        if (!Boolean(pluginApi.settings.get("saveLog"))) return;

        var existing = pluginApi.storage.readJson("recognized_songs.json");
        var list = Array.isArray(existing) ? existing : [];
        list.unshift({
            timestamp: new Date().toISOString(),
            artist: artist,
            title: title,
            backend: backendUsed,
            mediaTitle: String(pluginApi.player ? (pluginApi.player.title || "") : ""),
            filename: String(pluginApi.player ? (pluginApi.player.filename || "") : ""),
            position: pluginApi.player ? Math.round(pluginApi.player.position) : 0
        });
        if (list.length > 200) {
            list = list.slice(0, 200);
        }
        pluginApi.storage.writeJson("recognized_songs.json", list);
    }

    function finishFound(artist, title, backendUsed) {
        recognizing = false;
        activeJobId = -1;
        timeoutWatchdog.stop();
        cleanupTempAudio();
        logMatch(artist, title, backendUsed);
        showCard("Song Identified", artist + " — " + title, "Logged via " + backendUsed, false, 6500);
        if (pluginApi && pluginApi.ui) {
            pluginApi.ui.showToast("Matched: " + artist + " — " + title, "info");
        }
    }

    function finishFailed(msg) {
        recognizing = false;
        activeJobId = -1;
        timeoutWatchdog.stop();
        cleanupTempAudio();
        showCard("Song Recognition", msg, "", true, 4500);
        if (pluginApi && pluginApi.ui) {
            pluginApi.ui.showToast("Recognize: " + msg, "warning");
        }
    }

    function recognizeWithSongrec(wavPath, timeoutMs, gen) {
        activeJobId = pluginApi.process.run("songrec", ["audio-file-to-recognized-song", wavPath], {
            timeoutMs: timeoutMs
        }, function(res) {
            if (gen !== root.generationId || !root.recognizing) return;
            activeJobId = -1;
            if (!res || !res.ok) {
                if (res && res.error && res.error.indexOf("not found") !== -1) {
                    finishFailed("'songrec' CLI not found on PATH (or switch backend to AudD in Settings).");
                } else {
                    finishFailed((res && res.error) ? res.error : "SongRec returned no result");
                }
                return;
            }
            var parsed = null;
            try { parsed = JSON.parse(String(res.stdout || "")); } catch (e) {}
            if (!parsed || !parsed.track || !parsed.track.title || !parsed.track.subtitle) {
                finishFailed("No song matched.");
                return;
            }
            finishFound(String(parsed.track.subtitle), String(parsed.track.title), "songrec");
        });
    }

    function recognizeWithAudd(timeoutMs, gen) {
        var apiToken = String(pluginApi.settings.get("auddApiKey") || "").trim();
        if (apiToken.length === 0) {
            finishFailed("Missing AudD API token in plugin settings.");
            return;
        }
        pluginApi.http.request({
            method: "POST",
            url: "https://api.audd.io/",
            timeoutMs: timeoutMs,
            multipartFields: {
                api_token: apiToken,
                "return": "apple_music,spotify"
            },
            multipartFiles: [
                {
                    name: "file",
                    path: "clip_sample.wav",
                    filename: "sample.wav",
                    mimeType: "audio/wav"
                }
            ]
        }, function(err, body, status) {
            if (gen !== root.generationId || !root.recognizing) return;
            if (err && status === 0) {
                finishFailed("AudD request failed: " + err);
                return;
            }
            var parsed = null;
            try { parsed = JSON.parse(String(body || "")); } catch (e) {}
            if (!parsed || parsed.status !== "success" || !parsed.result ||
                !parsed.result.title || !parsed.result.artist) {
                finishFailed("No song matched.");
                return;
            }
            finishFound(String(parsed.result.artist), String(parsed.result.title), "audd");
        });
    }

    function startRecognition() {
        if (!pluginApi || !pluginApi.player || !pluginApi.process || !pluginApi.storage) return;
        if (!pluginApi.player.hasMedia || !pluginApi.player.streamUrl) {
            pluginApi.ui.showToast("Recognize: start playback first", "warning");
            return;
        }
        if (recognizing) {
            pluginApi.ui.showToast("Recognize: already sampling audio...", "info");
            return;
        }

        var backend = String(pluginApi.settings.get("backend") || "songrec");
        if (backend === "audd" && String(pluginApi.settings.get("auddApiKey") || "").trim().length === 0) {
            pluginApi.ui.showToast("Recognize: set AudD API token in Settings -> Plugins", "warning");
            return;
        }

        var clipSec = Math.max(3, Math.min(20, Math.round(Number(pluginApi.settings.get("clipSeconds") || 6))));
        var timeoutSec = Math.max(5, Math.min(45, Math.round(Number(pluginApi.settings.get("timeoutSeconds") || 20))));
        var timeoutMs = timeoutSec * 1000;

        cleanupTempAudio();
        var wavPath = pluginApi.storage.resolveFilePath("clip_sample.wav");
        if (!wavPath || wavPath.length === 0) {
            pluginApi.ui.showToast("Recognize: unable to allocate storage path", "error");
            return;
        }

        var pos = Math.max(0.0, Number(pluginApi.player.position || 0.0));
        var streamUrl = String(pluginApi.player.streamUrl || "");
        var gen = ++generationId;

        recognizing = true;
        timeoutWatchdog.interval = timeoutMs;
        timeoutWatchdog.restart();
        showCard("Song Recognition", "Sampling " + clipSec + "s of audio...", "Backend: " + backend, false, 0);

        activeJobId = pluginApi.process.run("ffmpeg", [
            "-hide_banner",
            "-loglevel", "error",
            "-y",
            "-ss", pos.toFixed(2),
            "-i", streamUrl,
            "-t", String(clipSec),
            "-ar", "44100",
            "-ac", "1",
            "-f", "wav",
            wavPath
        ], { timeoutMs: Math.min(timeoutMs, 15000) }, function(res) {
            if (gen !== root.generationId || !root.recognizing) return;
            activeJobId = -1;
            if (!res || !res.ok || !pluginApi.storage.exists("clip_sample.wav")) {
                if (res && res.error && res.error.indexOf("not found") !== -1) {
                    finishFailed("'ffmpeg' executable not found on PATH.");
                } else {
                    finishFailed("ffmpeg failed to capture audio sample.");
                }
                return;
            }
            if (backend === "audd") {
                recognizeWithAudd(timeoutMs, gen);
            } else {
                recognizeWithSongrec(wavPath, timeoutMs, gen);
            }
        });
    }

    Component.onDestruction: cancelActive()
    onVisibleChanged: {
        if (!visible) {
            cancelActive();
            cardVisible = false;
        }
    }

    Timer {
        id: timeoutWatchdog
        repeat: false
        onTriggered: {
            if (root.recognizing) {
                root.cancelActive();
                root.finishFailed("Recognition timed out.");
            }
        }
    }

    Timer {
        id: hideCardTimer
        repeat: false
        onTriggered: root.cardVisible = false
    }

    Connections {
        target: pluginApi ? pluginApi.actions : null
        ignoreUnknownSignals: true
        function onTriggered(actionId) {
            if (actionId === "recognize_song") {
                root.startRecognition();
            }
        }
    }

    Connections {
        target: pluginApi ? pluginApi.player : null
        ignoreUnknownSignals: true
        function onEnded() { root.cancelActive(); }
    }

    Rectangle {
        visible: opacity > 0.01
        opacity: root.cardVisible ? 1.0 : 0.0
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.topMargin: 84
        anchors.rightMargin: 24
        width: Math.min(360, Math.max(220, cardCol.implicitWidth + 30))
        height: cardCol.implicitHeight + 22
        radius: 12
        color: root.bgCard
        border.color: root.cardError ? "#80FF8A80" : root.borderCard
        border.width: 1

        Behavior on opacity {
            NumberAnimation { duration: 140 }
        }

        ColumnLayout {
            id: cardCol
            anchors.fill: parent
            anchors.margins: 11
            spacing: 3

            Text {
                Layout.fillWidth: true
                text: root.cardHeader
                textFormat: Text.PlainText
                color: root.cardError ? "#FF8A80" : root.accentColor
                font.family: root.fontBody
                font.pixelSize: 10
                font.bold: true
            }

            Text {
                Layout.fillWidth: true
                text: root.cardTitle
                textFormat: Text.PlainText
                color: root.textPrimary
                font.family: root.fontBody
                font.pixelSize: 13
                font.weight: Font.DemiBold
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }

            Text {
                visible: root.cardSubtitle.length > 0
                Layout.fillWidth: true
                text: root.cardSubtitle
                textFormat: Text.PlainText
                color: root.textMuted
                font.family: root.fontBody
                font.pixelSize: 11
                elide: Text.ElideRight
            }
        }

        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: root.cardVisible = false
        }
    }
}
