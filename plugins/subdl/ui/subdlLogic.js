.pragma library

var API_BASE = "https://api.subdl.com/api/v2";
var DL_BASE = "https://dl.subdl.com";

var MEDIA_EXT = {
    mkv: true, mp4: true, avi: true, webm: true, mov: true, m4v: true,
    ts: true, m2ts: true, wmv: true, flv: true, mpg: true, mpeg: true,
    ogv: true, iso: true, m3u8: true, mpd: true
};

var SUB_EXT = { srt: true, ass: true, ssa: true, sub: true, vtt: true };

var NOISE = {
    uhd: true, "4k": true, hdr: true, hdr10: true, hdr10plus: true, dv: true,
    hlg: true, webdl: true, "web-dl": true, webrip: true, "web-rip": true,
    bluray: true, "blu-ray": true, bdrip: true, brrip: true, bdremux: true,
    remux: true, hdtv: true, pdtv: true, dvdrip: true, dvdscr: true, hdrip: true,
    hdcam: true, cam: true, telesync: true, x264: true, x265: true, h264: true,
    h265: true, hevc: true, avc: true, xvid: true, divx: true, aac: true, aac2: true,
    ac3: true, eac3: true, dd: true, ddp: true, ddp5: true, ddp2: true, dts: true,
    "dts-hd": true, truehd: true, atmos: true, amzn: true, nf: true, dsnp: true,
    hmax: true, atvp: true, hulu: true, repack: true, extended: true, unrated: true,
    imax: true, remastered: true, dual: true, multi: true, subbed: true,
    dubbed: true, "10bit": true, "8bit": true
};

var JUNK = {
    download: true, stream: true, file: true, video: true, index: true,
    play: true, playlist: true, master: true, manifest: true, watch: true,
    get: true, dl: true, zip: true, torrents: true, webdl: true,
    content: true, media: true
};

function trimStr(s) {
    return String(s === undefined || s === null ? "" : s).replace(/^\s+|\s+$/g, "");
}

function stripExt(s) {
    var m = /^(.*)\.([A-Za-z0-9]+)$/.exec(String(s || ""));
    if (m && MEDIA_EXT[m[2].toLowerCase()]) {
        return m[1];
    }
    return String(s || "");
}

function isNoise(tok) {
    var t = String(tok || "").toLowerCase();
    if (NOISE[t]) return true;
    if (/^\d{3,4}[pi]$/.test(t)) return true;
    if (/^s\d+e\d+/i.test(t)) return true;
    if (/^\d{1,2}x\d{2,3}$/i.test(t)) return true;
    if (/^s\d{2}$/i.test(t)) return true;
    return false;
}

function isYear(tok) {
    return /^[12][09]\d\d$/.test(String(tok || ""));
}

function parseName(name) {
    var raw = String(name || "");
    var yearMatch = /[(\[]\s*([12][09]\d\d)\s*[)\]]/.exec(raw);
    var year = yearMatch ? parseInt(yearMatch[1], 10) : null;

    var s = raw.replace(/[Hh]\.(26[45])/g, "h$1");
    s = s.replace(/\[[^\]]*\]/g, " ").replace(/\([^)]*\)/g, " ");
    s = s.replace(/[._]+/g, " ");

    var season = null;
    var episode = null;
    var seMatch = /\b[Ss](\d{1,3})[Ee](\d{1,3})\b/.exec(s);
    if (!seMatch) {
        seMatch = /\b(\d{1,2})[Xx](\d{2,3})\b/.exec(s);
    }
    if (seMatch) {
        season = parseInt(seMatch[1], 10);
        episode = parseInt(seMatch[2], 10);
    } else {
        var sMatch = /\b[Ss](\d{2})\b/.exec(s);
        if (sMatch) {
            season = parseInt(sMatch[1], 10);
        }
    }

    var toks = trimStr(s).length > 0 ? trimStr(s).split(/\s+/) : [];
    var cut = toks.length;
    for (var i = 1; i < toks.length; ++i) {
        var cur = toks[i].toLowerCase();
        var nxt = (i + 1 < toks.length) ? toks[i + 1].toLowerCase() : "";
        var webSplit = (cur === "web" && (nxt === "dl" || nxt === "rip"));
        if (webSplit || isNoise(toks[i])) {
            cut = i;
            break;
        }
    }

    if (cut >= 2 && isYear(toks[cut - 1])) {
        if (!year) year = parseInt(toks[cut - 1], 10);
        cut -= 1;
    }

    var title = trimStr(toks.slice(0, Math.max(0, cut)).join(" ")).replace(/[\s\-]+$/, "");
    return {
        title: title,
        year: year,
        season: season,
        episode: episode
    };
}

function isJunk(s) {
    if (!s) return true;
    var t = trimStr(s).toLowerCase();
    if (t.length === 0 || t.indexOf("://") !== -1) return true;
    if (!/[a-z]/.test(t)) return true;
    if (JUNK[t]) return true;
    if (t.length >= 16 && /^[0-9a-f\-_.]+$/.test(t)) return true;
    if (t.length >= 20 && !/[\s._\-]/.test(t)) {
        var digits = t.replace(/[^0-9]/g, "").length;
        if (digits / t.length >= 0.25) return true;
    }
    return false;
}

function pad2(n) {
    var num = parseInt(n, 10);
    if (isNaN(num)) return "";
    return num < 10 ? ("0" + String(num)) : String(num);
}

function seString(season, episode) {
    if (season !== null && season !== undefined && season > 0 &&
        episode !== null && episode !== undefined && episode > 0) {
        return "S" + pad2(season) + "E" + pad2(episode);
    }
    if (season !== null && season !== undefined && season > 0) {
        return "S" + pad2(season);
    }
    return "";
}

function queryString(p) {
    if (!p) return "";
    var parts = [];
    if (p.title) parts.push(p.title);
    if (p.year) parts.push(String(p.year));
    var se = seString(p.season, p.episode);
    if (se.length > 0) parts.push(se);
    return parts.join(" ");
}

function parseQuery(text) {
    var t = trimStr(text);
    var imdbMatch = /\b(tt\d{5,})\b/i.exec(t);
    if (imdbMatch) {
        return {
            title: imdbMatch[1].toLowerCase(),
            imdb: imdbMatch[1].toLowerCase(),
            year: null,
            season: null,
            episode: null,
            tmdbId: 0
        };
    }
    var p = parseName(t);
    if (!p.title || p.title.length === 0) p.title = t;
    p.tmdbId = 0;
    p.imdb = null;
    return p;
}

function parseSeText(text) {
    var t = String(text || "");
    var m = /[Ss](\d+)[\s\-]*[Ee](\d+)/.exec(t);
    if (!m) m = /(\d+)\s*[xX]\s*(\d+)/.exec(t);
    if (m) return { season: parseInt(m[1], 10), episode: parseInt(m[2], 10) };
    var s = /[Ss](\d+)/.exec(t) || /^\s*(\d+)\s*$/.exec(t);
    if (s) return { season: parseInt(s[1], 10), episode: null };
    return { season: null, episode: null };
}

function streamUrlCandidates(rawUrl) {
    var out = [];
    var u = String(rawUrl || "");
    if (!/^[A-Za-z][A-Za-z0-9+.-]*:\/\//.test(u)) {
        var lastSeg = u.split(/[\/\\]/).pop();
        if (lastSeg) out.push(lastSeg);
        return out;
    }
    var body = u.replace(/^[A-Za-z][A-Za-z0-9+.-]*:\/\//, "").split("#")[0];
    var qIdx = body.indexOf("?");
    var pathPart = qIdx >= 0 ? body.slice(0, qIdx) : body;
    var queryPart = qIdx >= 0 ? body.slice(qIdx + 1) : "";
    if (queryPart.length > 0) {
        var pairs = queryPart.split("&");
        for (var i = 0; i < pairs.length; ++i) {
            var eq = pairs[i].indexOf("=");
            if (eq <= 0) continue;
            var k = pairs[i].slice(0, eq).toLowerCase();
            var rawVal = pairs[i].slice(eq + 1).replace(/\+/g, " ");
            var v = rawVal;
            try { v = decodeURIComponent(rawVal); } catch (e) {}
            if (k === "filename" || k === "file" || k === "name" || k === "title" || k === "fn") {
                out.push(v);
            }
        }
    }
    var segs = pathPart.split("/");
    for (var j = segs.length - 1; j >= 1; --j) {
        if (segs[j] && segs[j].length > 0) {
            var seg = segs[j];
            try { seg = decodeURIComponent(seg); } catch (e2) {}
            out.push(seg);
        }
    }
    return out;
}

function detectFromPlayer(player) {
    if (!player) {
        return { good: false, title: "", year: null, season: null, episode: null, tmdbId: 0, release: "", queryText: "" };
    }

    var filenameRaw = trimStr(player.filename);
    var showTitle = trimStr(player.showTitle);
    var titleProp = trimStr(player.title);
    var yearProp = parseInt(player.year, 10);
    if (isNaN(yearProp) || yearProp <= 0) yearProp = null;
    var seasonProp = (player.seasonNumber > 0) ? parseInt(player.seasonNumber, 10) : null;
    var epProp = (player.episodeNumber > 0) ? parseInt(player.episodeNumber, 10) : null;
    var tmdbId = (player.tmdbId > 0) ? parseInt(player.tmdbId, 10) : 0;

    var candidates = [];
    if (filenameRaw.length > 0) candidates.push(filenameRaw);
    if (showTitle.length > 0) candidates.push(showTitle);
    if (titleProp.length > 0 && titleProp !== showTitle) candidates.push(titleProp);
    var urlCands = streamUrlCandidates(player.streamUrl);
    for (var i = 0; i < urlCands.length; ++i) {
        candidates.push(urlCands[i]);
    }

    var releaseName = filenameRaw.length > 0 ? stripExt(filenameRaw) : "";
    for (var c = 0; c < candidates.length; ++c) {
        var stripped = stripExt(candidates[c]);
        if (isJunk(stripped)) continue;
        var parsed = parseName(stripped);
        if (parsed.title && parsed.title.length >= 2 && !isJunk(parsed.title)) {
            if (!parsed.year && yearProp) parsed.year = yearProp;
            if (!parsed.season && seasonProp) parsed.season = seasonProp;
            if (!parsed.episode && epProp) parsed.episode = epProp;
            parsed.tmdbId = tmdbId;
            parsed.mediaType = String(player.mediaType || "");
            parsed.release = releaseName.length > 0 ? releaseName : stripped;
            parsed.good = true;
            parsed.queryText = queryString(parsed);
            return parsed;
        }
    }

    // Fallback to clean structured metadata when filename wasn't parseable.
    var fallbackTitle = (player.mediaType === "tv" && showTitle.length > 0) ? showTitle : titleProp;
    if (fallbackTitle.length >= 2) {
        var obj = {
            good: true,
            title: fallbackTitle,
            year: yearProp,
            season: seasonProp,
            episode: epProp,
            tmdbId: tmdbId,
            mediaType: String(player.mediaType || ""),
            release: releaseName.length > 0 ? releaseName : fallbackTitle
        };
        obj.queryText = queryString(obj);
        return obj;
    }

    return { good: false, title: "", year: null, season: null, episode: null, tmdbId: tmdbId, release: releaseName, queryText: "" };
}

function nameKey(s) {
    return String(s || "")
        .toLowerCase()
        .replace(/\bthe\b/g, "")
        .replace(/[^0-9a-z\u0080-\uffff]/g, "");
}

function rankTitles(results, q) {
    var nk = nameKey(q.title);
    var ranked = [];
    for (var i = 0; i < results.length; ++i) {
        var r = results[i];
        var item = { t: r, ord: i, score: 0, imdb: false, exact: false, yearOk: false };
        if (q.imdb && r.imdb_id === q.imdb) {
            item.imdb = true;
            item.score += 100;
        }
        if (q.tmdbId && q.tmdbId > 0 && Number(r.tmdb_id) === Number(q.tmdbId)) {
            item.tmdb = true;
            item.score += 60;
        }
        if (nk.length > 0 && (nameKey(r.name) === nk || nameKey(r.original_name) === nk)) {
            item.exact = true;
            item.score += 4;
        }
        if (q.year && r.year) {
            if (Number(r.year) === Number(q.year)) {
                item.yearOk = true;
                item.score += 3;
            } else if (Math.abs(Number(r.year) - Number(q.year)) === 1) {
                item.score += 1;
            }
        }
        if (q.season || q.episode) {
            if (r.type === "tv") item.score += 2;
        } else if (r.type === "movie") {
            item.score += 1;
        }
        if (Number(r.subtitles_count || 0) === 0) {
            item.score -= 5;
        }
        ranked.push(item);
    }
    ranked.sort(function(a, b) {
        if (a.score !== b.score) return b.score - a.score;
        return a.ord - b.ord;
    });
    return ranked;
}

function isConfident(ranked, q) {
    if (!ranked || ranked.length === 0) return false;
    var top = ranked[0];
    if (ranked.length === 1 || top.imdb || top.tmdb) return true;
    if (!top.exact) return false;
    var rivals = 0;
    for (var i = 1; i < ranked.length; ++i) {
        var r = ranked[i];
        if (r.exact && (!q.year || r.yearOk)) {
            rivals += 1;
        }
    }
    if (q.year) return top.yearOk && rivals === 0;
    return rivals === 0;
}

function tokenSet(s) {
    var set = {};
    var n = 0;
    var matches = String(s || "").toLowerCase().match(/[a-z0-9]+/g) || [];
    for (var i = 0; i < matches.length; ++i) {
        var w = matches[i];
        if (w.length > 1 && !set[w]) {
            set[w] = true;
            n += 1;
        }
    }
    return { set: set, count: n };
}

function similarity(a, b) {
    var sa = tokenSet(a);
    var sb = tokenSet(b);
    if (sa.count === 0 || sb.count === 0) return 0;
    var common = 0;
    for (var w in sa.set) {
        if (sb.set[w]) common += 1;
    }
    return Math.round((200 * common) / (sa.count + sb.count));
}

function buildRows(subs, q, release, langList, preferHi) {
    var langPrio = {};
    for (var lp = 0; lp < langList.length; ++lp) {
        langPrio[langList[lp]] = lp + 1;
    }

    var rows = [];
    for (var i = 0; i < subs.length; ++i) {
        var s = subs[i];
        var pageStr = String(s.subtitlePage || "");
        var pageSegs = pageStr.replace(/\/+$/, "").split("/");
        var nid = pageSegs.length > 0 ? pageSegs[pageSegs.length - 1] : "";
        var files = Array.isArray(s.unpack_files) ? s.unpack_files : [];
        var list = files;

        if (files.length > 1 && q.season && q.episode) {
            var filtered = [];
            for (var fi = 0; fi < files.length; ++fi) {
                var f = files[fi];
                if (Number(f.season) === Number(q.season) && Number(f.episode) === Number(q.episode)) {
                    filtered.push(f);
                }
            }
            if (filtered.length > 0) list = filtered;
        }

        var addRow = function(r) {
            r.author = s.author || "";
            r.ord = rows.length + 1;
            r.score = (release && release.length > 0) ? similarity(release, r.release) : -1;
            if (r.nid || r.file_url) {
                rows.push(r);
            }
        };

        if (list.length === 0) {
            addRow({
                nid: nid,
                file_id: "",
                file_url: "",
                name: s.name || "",
                fmt: "",
                multi: false,
                hi: s.hi === true,
                release: s.release_name || s.name || "?",
                lang: String(s.language || s.lang || "?").toLowerCase()
            });
        } else {
            for (var k = 0; k < list.length; ++k) {
                var uf = list[k];
                var urlNidMatch = /^\/subtitle\/([^\/]+)\//.exec(String(uf.url || ""));
                addRow({
                    nid: nid || (urlNidMatch ? urlNidMatch[1] : ""),
                    file_id: uf.file_n_id !== undefined && uf.file_n_id !== null ? String(uf.file_n_id) : "",
                    file_url: uf.url || "",
                    name: uf.name || "",
                    fmt: uf.format || "",
                    multi: files.length > 1,
                    hi: uf.hi === true || s.hi === true,
                    release: uf.release_name || s.release_name || uf.name || "?",
                    lang: String(uf.language || s.language || s.lang || "?").toLowerCase()
                });
            }
        }
    }

    rows.sort(function(a, b) {
        var pa = langPrio[a.lang] || 99;
        var pb = langPrio[b.lang] || 99;
        if (pa !== pb) return pa - pb;
        if (a.score >= 0 && b.score >= 0 && a.score !== b.score) return b.score - a.score;
        if (a.hi !== b.hi) return (a.hi === Boolean(preferHi)) ? -1 : 1;
        return a.ord - b.ord;
    });

    return rows;
}

function buildApiUrl(path, params) {
    var keys = [];
    for (var k in params) {
        if (params[k] !== undefined && params[k] !== null && params[k] !== "") {
            keys.push(k);
        }
    }
    keys.sort();
    var qs = [];
    for (var i = 0; i < keys.length; ++i) {
        var key = keys[i];
        qs.push(encodeURIComponent(key) + "=" + encodeURIComponent(String(params[key])));
    }
    return API_BASE + path + (qs.length > 0 ? ("?" + qs.join("&")) : "");
}

function extractApiError(bodyStr, status) {
    try {
        var parsed = JSON.parse(String(bodyStr || ""));
        if (parsed && typeof parsed === "object") {
            if (typeof parsed.message === "string" && parsed.message.length > 0) return parsed.message;
            if (parsed.error && typeof parsed.error === "object" && typeof parsed.error.message === "string") {
                return parsed.error.message;
            }
            if (typeof parsed.error === "string" && parsed.error.length > 0) return parsed.error;
        }
    } catch (e) {}
    return status ? ("HTTP " + String(status)) : "Network error";
}

function safeFilename(s) {
    var cleaned = String(s || "").replace(/[^A-Za-z0-9._\-\s()\[\]]/g, "_").replace(/\s+/g, " ");
    return trimStr(cleaned).slice(0, 100);
}

function subtitleDestRelativePath(row) {
    var extMatch = /\.([A-Za-z0-9]+)$/.exec(String(row.name || ""));
    var ext = String(row.fmt || (extMatch ? extMatch[1] : "srt")).toLowerCase();
    if (!SUB_EXT[ext]) ext = "srt";
    var idPart = row.file_id || row.nid || "sub";
    return "subs/" + safeFilename(row.release || "subtitle") + "." +
        safeFilename(row.lang || "en") + "." + safeFilename(idPart) + "." + ext;
}

function buildDownloadUrls(row) {
    var byNid = row.nid
        ? (API_BASE + "/subtitles/" + encodeURIComponent(String(row.nid)) + "/download?format=file")
        : "";
    var byFile = (row.file_url && String(row.file_url).charAt(0) === "/")
        ? (DL_BASE + String(row.file_url))
        : "";
    var first = row.multi ? byFile : byNid;
    var second = row.multi ? byNid : byFile;
    var urls = [];
    if (first) urls.push(first);
    if (second && second !== first) urls.push(second);
    return urls;
}
