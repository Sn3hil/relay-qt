import QtQuick
import QtQuick.Layouts
import "subdlLogic.js" as Subdl

Item {
    id: root
    property var pluginApi: null
    property var theme: null

    // Public modal contract honored by PlayerView.qml
    property bool capturesKeys: modalOpen
    signal releaseFocusRequested()
    function closeModal() { closeOverlay(); }

    readonly property color bgDialog: theme ? theme.surfaceDialog : "#141416"
    readonly property color bgElevated: theme ? theme.surfaceElevated : "#202023"
    readonly property color bgActive: theme ? theme.surfaceActiveRow : "#343438"
    readonly property color borderDialog: theme ? theme.surfaceDialogBorder : "#3A3A40"
    readonly property color borderSubtle: theme ? theme.surfaceBorder : "#3A3A40"
    readonly property color ctaBg: theme ? theme.primaryCtaBg : "#FFFFFF"
    readonly property color ctaFg: theme ? theme.primaryCtaFg : "#000000"
    readonly property color accentColor: theme ? theme.osdAccent : "#FFFFFF"
    readonly property color textPrimary: theme ? theme.textPrimary : "#FFFFFF"
    readonly property color textSecondary: theme ? theme.textSecondary : "#D4D4DC"
    readonly property color textMuted: theme ? theme.textMuted : "#ADADB5"
    readonly property string fontBody: theme ? theme.fontFamilyBody : "sans-serif"

    property bool modalOpen: false
    property string mode: "search" // "search" | "titles" | "subtitles"
    property bool busy: false
    property string statusMessage: ""
    property bool statusIsError: false

    property string detectedSourceLabel: ""
    property var currentQuery: ({ title: "", year: null, season: null, episode: null, tmdbId: 0 })
    property var rankedTitles: []
    property var selectedTitle: null
    property var subtitleRows: []
    property string currentLabel: ""

    property string cachedStreamKey: ""
    property var cachedRows: []
    property string cachedLabel: ""
    property int generationId: 0

    anchors.fill: parent

    function mediaCacheKey() {
        if (!pluginApi || !pluginApi.player) return "";
        var p = pluginApi.player;
        return String(p.streamUrl || p.filename || p.title || "");
    }

    function openOverlay(forceManual) {
        if (!pluginApi || !pluginApi.player || !pluginApi.player.hasMedia) return;

        var apiKey = String(pluginApi.settings.get("apiKey") || "").trim();
        var det = Subdl.detectFromPlayer(pluginApi.player);
        var streamKey = mediaCacheKey();

        currentQuery = {
            title: det.title || "",
            year: det.year || null,
            season: det.season || null,
            episode: det.episode || null,
            tmdbId: det.tmdbId || 0,
            release: det.release || ""
        };
        detectedSourceLabel = String(pluginApi.player.filename || pluginApi.player.title || "");
        statusMessage = "";
        statusIsError = false;

        if (apiKey.length === 0) {
            mode = "search";
            searchInput.text = det.queryText || "";
            statusMessage = "Missing SubDL API key. Set it in Settings -> Plugins -> SubDL Subtitles.";
            statusIsError = true;
            modalOpen = true;
            Qt.callLater(function() { if (root.modalOpen) searchInput.forceActiveFocus(); });
            return;
        }

        if (!forceManual && cachedStreamKey === streamKey && cachedRows.length > 0) {
            subtitleRows = cachedRows;
            currentLabel = cachedLabel;
            mode = "subtitles";
            modalOpen = true;
            subList.currentIndex = 0;
            Qt.callLater(function() { if (root.modalOpen) subList.forceActiveFocus(); });
            return;
        }

        modalOpen = true;
        searchInput.text = det.queryText || "";

        if (!forceManual && det.good) {
            runTitleSearch(currentQuery);
        } else {
            mode = "search";
            if (!forceManual && !det.good) {
                statusMessage = "Could not detect title automatically. Enter a movie/show name or IMDb ID.";
            }
            Qt.callLater(function() {
                if (root.modalOpen) {
                    searchInput.forceActiveFocus();
                    searchInput.selectAll();
                }
            });
        }
    }

    function closeOverlay() {
        if (!modalOpen) return;
        generationId += 1;
        busy = false;
        modalOpen = false;
        statusMessage = "";
        statusIsError = false;
        releaseFocusRequested();
    }

    function parsedLanguages() {
        var raw = String(pluginApi ? (pluginApi.settings.get("languages") || "en") : "en");
        var toks = raw.split(/[,\s]+/);
        var out = [];
        for (var i = 0; i < toks.length; ++i) {
            var code = toks[i].trim().toLowerCase();
            if (code.length > 0 && out.indexOf(code) === -1) out.push(code);
        }
        if (out.length === 0) out.push("en");
        return out;
    }

    function apiGet(path, params, cb) {
        if (!pluginApi || !pluginApi.http) return;
        var apiKey = String(pluginApi.settings.get("apiKey") || "").trim();
        var url = Subdl.buildApiUrl(path, params);
        pluginApi.http.request({
            method: "GET",
            url: url,
            timeoutMs: 15000,
            headers: {
                "Authorization": "Bearer " + apiKey,
                "Accept": "application/json"
            }
        }, function(err, body, status) {
            if (err && status === 0) {
                cb(err, null);
                return;
            }
            var json = null;
            if (body && body.length > 0) {
                try { json = JSON.parse(body); } catch (e) {}
            }
            if (status === 401 || status === 403) {
                cb(Subdl.extractApiError(body, status) + " (check SubDL API key / daily quota)", null);
                return;
            }
            if (status === 429) {
                cb("SubDL rate limited — please wait a minute and retry.", null);
                return;
            }
            if (status !== 200 || !json || typeof json !== "object" || json.status === false) {
                cb(Subdl.extractApiError(body, status), null);
                return;
            }
            cb(null, json);
        });
    }

    function submitManualSearch() {
        var raw = String(searchInput.text || "").trim();
        if (raw.length === 0) return;
        var parsed = Subdl.parseQuery(raw);
        if (!parsed.release && detectedSourceLabel.length > 0) {
            parsed.release = Subdl.stripExt(detectedSourceLabel);
        }
        currentQuery = parsed;
        runTitleSearch(parsed);
    }

    function runTitleSearch(q) {
        var gen = ++generationId;
        busy = true;
        statusIsError = false;
        statusMessage = "Searching SubDL for \"" + (q.imdb || q.title) + "\"...";

        var params = {
            q: q.imdb || q.title,
            limit: 10
        };
        if (q.season || q.episode) {
            params.type = "tv";
        }

        apiGet("/movies/search", params, function(err, json) {
            if (gen !== root.generationId || !root.modalOpen) return;
            if (err) {
                busy = false;
                statusIsError = true;
                statusMessage = err;
                mode = "search";
                Qt.callLater(function() { if (root.modalOpen) searchInput.forceActiveFocus(); });
                return;
            }

            var results = (json && Array.isArray(json.results)) ? json.results : [];
            if (results.length === 0 && params.type) {
                delete params.type;
                apiGet("/movies/search", params, function(err2, json2) {
                    if (gen !== root.generationId || !root.modalOpen) return;
                    if (err2) {
                        busy = false;
                        statusIsError = true;
                        statusMessage = err2;
                        mode = "search";
                        return;
                    }
                    handleTitleResults((json2 && Array.isArray(json2.results)) ? json2.results : [], q, gen);
                });
                return;
            }
            handleTitleResults(results, q, gen);
        });
    }

    function handleTitleResults(results, q, gen) {
        if (results.length === 0) {
            busy = false;
            statusIsError = false;
            statusMessage = "No SubDL titles found for \"" + q.title + "\". Try refining the query.";
            mode = "search";
            Qt.callLater(function() { if (root.modalOpen) searchInput.forceActiveFocus(); });
            return;
        }

        var ranked = Subdl.rankTitles(results, q);
        if (Subdl.isConfident(ranked, q)) {
            fetchSubtitlesForTitle(ranked[0].t, q, gen);
            return;
        }

        busy = false;
        rankedTitles = ranked;
        statusMessage = "Multiple matches found — choose a title:";
        statusIsError = false;
        mode = "titles";
        titleList.currentIndex = 0;
        Qt.callLater(function() { if (root.modalOpen) titleList.forceActiveFocus(); });
    }

    function fetchSubtitlesForTitle(t, q, genOpt) {
        var gen = (genOpt !== undefined) ? genOpt : ++generationId;
        selectedTitle = t;
        busy = true;
        statusIsError = false;
        statusMessage = "Fetching subtitles for " + (t.name || "title") + "...";

        var langs = parsedLanguages();
        var perPage = Math.max(5, Math.min(100, Number(pluginApi.settings.get("subsPerPage") || 30)));
        var preferHi = Boolean(pluginApi.settings.get("preferHi"));

        var params = {
            sd_id: t.sd_id,
            languages: langs.join(","),
            subs_per_page: perPage
        };
        if (t.type === "tv" && q.season) {
            params.season = q.season;
            if (q.episode) params.episode = q.episode;
            params.unpack = 1;
        }

        apiGet("/subtitles/search", params, function(err, json) {
            if (gen !== root.generationId || !root.modalOpen) return;
            busy = false;
            if (err) {
                statusIsError = true;
                statusMessage = err;
                return;
            }

            var subs = (json && Array.isArray(json.subtitles)) ? json.subtitles : [];
            var release = q.release || (detectedSourceLabel.length > 0 ? Subdl.stripExt(detectedSourceLabel) : "");
            var rows = Subdl.buildRows(subs, q, release, langs, preferHi);

            var labelParts = [String(t.name || "?")];
            if (t.year) labelParts[0] += " (" + String(t.year) + ")";
            if (t.type === "tv" && q.season) {
                var se = Subdl.seString(q.season, q.episode);
                if (se.length > 0) labelParts.push(se);
            }
            var label = labelParts.join(" ");

            if (rows.length === 0) {
                statusIsError = false;
                statusMessage = "No " + langs.join(",") + " subtitles found for " + label + ".";
                mode = rankedTitles.length > 1 ? "titles" : "search";
                return;
            }

            subtitleRows = rows;
            currentLabel = label;
            cachedStreamKey = mediaCacheKey();
            cachedRows = rows;
            cachedLabel = label;
            statusMessage = "";
            statusIsError = false;
            mode = "subtitles";
            subList.currentIndex = 0;
            Qt.callLater(function() { if (root.modalOpen) subList.forceActiveFocus(); });
        });
    }

    function downloadAndLoad(row) {
        if (!row || !pluginApi || !pluginApi.http || !pluginApi.storage || !pluginApi.player) return;

        var destRel = Subdl.subtitleDestRelativePath(row);
        if (pluginApi.storage.exists(destRel)) {
            applySubtitleFile(destRel, row);
            return;
        }

        var urls = Subdl.buildDownloadUrls(row);
        if (urls.length === 0) {
            statusIsError = true;
            statusMessage = "No download URL available for selected subtitle.";
            return;
        }

        var gen = ++generationId;
        var apiKey = String(pluginApi.settings.get("apiKey") || "").trim();
        busy = true;
        statusIsError = false;
        statusMessage = "Downloading " + String(row.release || "subtitle") + "...";

        function tryNext(idx, errs) {
            if (gen !== root.generationId || !root.modalOpen) return;
            if (idx >= urls.length) {
                busy = false;
                statusIsError = true;
                statusMessage = "Download failed: " + errs.join(" / ");
                return;
            }
            pluginApi.http.downloadToFile({
                url: urls[idx],
                timeoutMs: 25000,
                headers: {
                    "Authorization": "Bearer " + apiKey,
                    "Accept": "application/json, */*"
                }
            }, destRel, function(dl) {
                if (gen !== root.generationId || !root.modalOpen) return;
                if (!dl || !dl.ok) {
                    var msg = (dl && dl.bodyPreview)
                        ? Subdl.extractApiError(dl.bodyPreview, dl.status)
                        : ((dl && dl.error) ? dl.error : "Download error");
                    errs.push(msg);
                    tryNext(idx + 1, errs);
                    return;
                }
                var head = String(dl.headerHex || "").toLowerCase();
                if (head.slice(0, 4) === "504b") {
                    pluginApi.storage.remove(destRel);
                    errs.push("received zip archive instead of raw subtitle file");
                    tryNext(idx + 1, errs);
                    return;
                }
                busy = false;
                applySubtitleFile(destRel, row);
            });
        }

        tryNext(0, []);
    }

    function applySubtitleFile(relPath, row) {
        var res = pluginApi.player.addExternalSubtitle(
            relPath,
            Subdl.safeFilename(row.release || "SubDL").slice(0, 60),
            String(row.lang || "")
        );
        if (!res || !res.ok) {
            statusIsError = true;
            statusMessage = (res && res.error) ? res.error : "Failed to load subtitle track into player.";
            return;
        }
        pluginApi.ui.showToast(
            "SubDL loaded: " + String(row.release || "subtitle"),
            "info"
        );
        closeOverlay();
    }

    onVisibleChanged: {
        if (!visible && modalOpen) {
            closeOverlay();
        }
    }

    Connections {
        target: pluginApi ? pluginApi.actions : null
        ignoreUnknownSignals: true
        function onTriggered(actionId) {
            if (actionId === "subdl_search") {
                root.openOverlay(false);
            } else if (actionId === "subdl_manual") {
                root.openOverlay(true);
            }
        }
    }

    Connections {
        target: pluginApi ? pluginApi.player : null
        ignoreUnknownSignals: true
        function onEnded() {
            root.cachedStreamKey = "";
            root.cachedRows = [];
            root.closeOverlay();
        }
    }

    // Scrim & dialog
    Rectangle {
        visible: root.modalOpen
        anchors.fill: parent
        color: "#80000000"

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onClicked: root.closeOverlay()
        }

        Rectangle {
            id: dialogBox
            anchors.centerIn: parent
            width: Math.min(680, Math.max(360, root.width * 0.72))
            height: Math.min(root.height * 0.80, Math.max(240, dialogCol.implicitHeight + 36))
            radius: 18
            color: root.bgDialog
            border.color: root.borderDialog
            border.width: 1

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.AllButtons
                onClicked: function(mouse) { mouse.accepted = true; }
            }

            ColumnLayout {
                id: dialogCol
                anchors.fill: parent
                anchors.margins: 18
                spacing: 12

                // Header
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Text {
                            text: root.mode === "subtitles" && root.currentLabel.length > 0
                                  ? ("SubDL · " + root.currentLabel + " (" + root.subtitleRows.length + ")")
                                  : "SubDL Subtitles"
                            textFormat: Text.PlainText
                            color: root.textPrimary
                            font.family: root.fontBody
                            font.pixelSize: 16
                            font.bold: true
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }

                        Text {
                            visible: root.detectedSourceLabel.length > 0
                            text: "Media: " + root.detectedSourceLabel
                            textFormat: Text.PlainText
                            color: root.textMuted
                            font.family: root.fontBody
                            font.pixelSize: 11
                            elide: Text.ElideMiddle
                            Layout.fillWidth: true
                        }
                    }

                    Rectangle {
                        visible: root.mode !== "search"
                        implicitWidth: newSearchLbl.implicitWidth + 18
                        height: 30
                        radius: 15
                        color: root.bgElevated
                        border.color: root.borderSubtle
                        border.width: 1
                        Text {
                            id: newSearchLbl
                            anchors.centerIn: parent
                            text: "Edit Search"
                            textFormat: Text.PlainText
                            color: root.textSecondary
                            font.family: root.fontBody
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.mode = "search";
                                root.statusMessage = "";
                                root.statusIsError = false;
                                searchInput.forceActiveFocus();
                                searchInput.selectAll();
                            }
                        }
                    }

                    Rectangle {
                        implicitWidth: 30
                        height: 30
                        radius: 15
                        color: closeBtnHover.containsMouse ? root.bgActive : root.bgElevated
                        border.color: root.borderSubtle
                        border.width: 1
                        Text {
                            anchors.centerIn: parent
                            text: "✕"
                            textFormat: Text.PlainText
                            color: root.textSecondary
                            font.pixelSize: 12
                        }
                        MouseArea {
                            id: closeBtnHover
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.closeOverlay()
                        }
                    }
                }

                // Search Bar (mode === "search")
                RowLayout {
                    visible: root.mode === "search"
                    Layout.fillWidth: true
                    spacing: 10

                    Rectangle {
                        Layout.fillWidth: true
                        height: 40
                        radius: 12
                        color: root.bgElevated
                        border.color: searchInput.activeFocus ? root.accentColor : root.borderSubtle
                        border.width: searchInput.activeFocus ? 2 : 1

                        TextInput {
                            id: searchInput
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            verticalAlignment: TextInput.AlignVCenter
                            color: root.textPrimary
                            selectionColor: "#4DFFFFFF"
                            selectedTextColor: root.textPrimary
                            font.family: root.fontBody
                            font.pixelSize: 13
                            clip: true
                            Keys.onReturnPressed: root.submitManualSearch()
                            Keys.onEnterPressed: root.submitManualSearch()
                            Keys.onPressed: function(event) {
                                if (event.key === Qt.Key_Escape) event.accepted = true;
                            }
                            Keys.onReleased: function(event) {
                                if (event.key === Qt.Key_Escape) {
                                    event.accepted = true;
                                    if (!event.isAutoRepeat) root.closeOverlay();
                                }
                            }
                            Text {
                                anchors.fill: parent
                                verticalAlignment: Text.AlignVCenter
                                text: "Title, 'Movie 2024', 'Show S01E02' or tt1234567"
                                textFormat: Text.PlainText
                                color: root.textMuted
                                font.family: root.fontBody
                                font.pixelSize: 12
                                visible: !searchInput.text
                                elide: Text.ElideRight
                            }
                        }
                    }

                    Rectangle {
                        implicitWidth: searchBtnLbl.implicitWidth + 28
                        height: 40
                        radius: 20
                        color: root.ctaBg
                        opacity: root.busy ? 0.6 : 1.0
                        Text {
                            id: searchBtnLbl
                            anchors.centerIn: parent
                            text: root.busy ? "Searching..." : "Search"
                            textFormat: Text.PlainText
                            color: root.ctaFg
                            font.family: root.fontBody
                            font.pixelSize: 13
                            font.bold: true
                        }
                        MouseArea {
                            anchors.fill: parent
                            enabled: !root.busy
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.submitManualSearch()
                        }
                    }
                }

                // Status / feedback row
                Text {
                    visible: root.statusMessage.length > 0
                    Layout.fillWidth: true
                    text: root.statusMessage
                    textFormat: Text.PlainText
                    color: root.statusIsError ? "#FF8A80" : root.textSecondary
                    font.family: root.fontBody
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }

                // Matched Titles List (mode === "titles")
                ListView {
                    id: titleList
                    visible: root.mode === "titles"
                    Layout.fillWidth: true
                    Layout.preferredHeight: visible ? Math.min(340, contentHeight) : 0
                    clip: true
                    spacing: 6
                    model: root.rankedTitles
                    keyNavigationEnabled: true

                    Keys.onPressed: function(event) {
                        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                            event.accepted = true;
                            if (currentIndex >= 0 && currentIndex < root.rankedTitles.length) {
                                root.fetchSubtitlesForTitle(root.rankedTitles[currentIndex].t, root.currentQuery);
                            }
                        } else if (event.key === Qt.Key_Escape) {
                            event.accepted = true;
                        }
                    }
                    Keys.onReleased: function(event) {
                        if (event.key === Qt.Key_Escape) {
                            event.accepted = true;
                            if (!event.isAutoRepeat) root.closeOverlay();
                        }
                    }

                    delegate: Rectangle {
                        required property int index
                        required property var modelData
                        readonly property var item: modelData.t
                        readonly property bool selected: titleList.currentIndex === index || tHover.containsMouse
                        width: titleList.width
                        height: 44
                        radius: 10
                        color: selected ? root.bgActive : root.bgElevated
                        border.color: titleList.currentIndex === index ? root.accentColor : "transparent"
                        border.width: titleList.currentIndex === index ? 1 : 0

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            spacing: 10

                            Text {
                                Layout.fillWidth: true
                                text: String(item.name || "?") + (item.year ? (" (" + item.year + ")") : "")
                                textFormat: Text.PlainText
                                color: root.textPrimary
                                font.family: root.fontBody
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }

                            Text {
                                text: String(item.type || "?") + " · " + String(item.subtitles_count || 0) + " subs"
                                textFormat: Text.PlainText
                                color: root.textMuted
                                font.family: root.fontBody
                                font.pixelSize: 11
                            }
                        }

                        MouseArea {
                            id: tHover
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onEntered: titleList.currentIndex = index
                            onClicked: root.fetchSubtitlesForTitle(item, root.currentQuery)
                        }
                    }
                }

                // Subtitle Picker List (mode === "subtitles")
                ListView {
                    id: subList
                    visible: root.mode === "subtitles"
                    Layout.fillWidth: true
                    Layout.preferredHeight: visible ? Math.min(380, Math.max(120, contentHeight)) : 0
                    clip: true
                    spacing: 6
                    model: root.subtitleRows
                    keyNavigationEnabled: true

                    Keys.onPressed: function(event) {
                        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                            event.accepted = true;
                            if (currentIndex >= 0 && currentIndex < root.subtitleRows.length && !root.busy) {
                                root.downloadAndLoad(root.subtitleRows[currentIndex]);
                            }
                        } else if (event.key === Qt.Key_Escape) {
                            event.accepted = true;
                        }
                    }
                    Keys.onReleased: function(event) {
                        if (event.key === Qt.Key_Escape) {
                            event.accepted = true;
                            if (!event.isAutoRepeat) root.closeOverlay();
                        }
                    }

                    delegate: Rectangle {
                        required property int index
                        required property var modelData
                        readonly property bool selected: subList.currentIndex === index || sHover.containsMouse
                        width: subList.width
                        height: 48
                        radius: 10
                        color: selected ? root.bgActive : root.bgElevated
                        border.color: subList.currentIndex === index ? root.accentColor : "transparent"
                        border.width: subList.currentIndex === index ? 1 : 0

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            spacing: 8

                            Rectangle {
                                implicitWidth: langTxt.implicitWidth + 12
                                height: 22
                                radius: 6
                                color: "#26FFFFFF"
                                Text {
                                    id: langTxt
                                    anchors.centerIn: parent
                                    text: String(modelData.lang || "?").toUpperCase()
                                    textFormat: Text.PlainText
                                    color: root.textPrimary
                                    font.family: root.fontBody
                                    font.pixelSize: 10
                                    font.bold: true
                                }
                            }

                            Rectangle {
                                visible: Boolean(modelData.hi)
                                implicitWidth: hiTxt.implicitWidth + 10
                                height: 22
                                radius: 6
                                color: "#33F5B942"
                                Text {
                                    id: hiTxt
                                    anchors.centerIn: parent
                                    text: "HI"
                                    textFormat: Text.PlainText
                                    color: "#F5B942"
                                    font.family: root.fontBody
                                    font.pixelSize: 10
                                    font.bold: true
                                }
                            }

                            Rectangle {
                                visible: modelData.score !== undefined && modelData.score >= 0
                                implicitWidth: scTxt.implicitWidth + 10
                                height: 22
                                radius: 6
                                color: modelData.score >= 60 ? "#3357D996" : "#1FFFFFFF"
                                Text {
                                    id: scTxt
                                    anchors.centerIn: parent
                                    text: String(modelData.score) + "%"
                                    textFormat: Text.PlainText
                                    color: modelData.score >= 60 ? "#57D996" : root.textMuted
                                    font.family: root.fontBody
                                    font.pixelSize: 10
                                    font.weight: Font.DemiBold
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1

                                Text {
                                    Layout.fillWidth: true
                                    text: String(modelData.release || "?")
                                    textFormat: Text.PlainText
                                    color: root.textPrimary
                                    font.family: root.fontBody
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideMiddle
                                }

                                Text {
                                    visible: Boolean(modelData.author && modelData.author.length > 0)
                                    Layout.fillWidth: true
                                    text: "by " + String(modelData.author || "")
                                    textFormat: Text.PlainText
                                    color: root.textMuted
                                    font.family: root.fontBody
                                    font.pixelSize: 10
                                    elide: Text.ElideRight
                                }
                            }
                        }

                        MouseArea {
                            id: sHover
                            anchors.fill: parent
                            enabled: !root.busy
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onEntered: subList.currentIndex = index
                            onClicked: root.downloadAndLoad(modelData)
                        }
                    }
                }
            }
        }
    }
}
