#pragma once

namespace nim_comp {

// The CSP hash covers the inline startup script, including its surrounding newlines.
const char kFlashPlayerPage[] = u8R"NIMFLASH(<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; script-src 'self' 'wasm-unsafe-eval' 'sha256-Ufi4XtChQPgCpee5OokeW1MzE3tUIE8mbPBocGGqfAA='; worker-src 'self' blob:; connect-src 'self' https://*.course.nim-flash.invalid; style-src 'unsafe-inline'; img-src 'self' https://*.course.nim-flash.invalid blob: data:; media-src 'self' https://*.course.nim-flash.invalid blob: data:; font-src 'self' https://*.course.nim-flash.invalid blob: data:; base-uri 'none'; form-action 'none'">
<meta name="referrer" content="no-referrer">
<link rel="icon" href="data:,">
<title>Flash 课件</title>
<style>
html, body, #stage, ruffle-player { width: 100%; height: 100%; margin: 0; }
body { overflow: hidden; background: #182335; color: white; font: 15px/1.5 "Segoe UI", sans-serif; }
ruffle-player { display: block; }
#status { position: absolute; inset: 0; margin: 0; display: grid; place-items: center;
          text-align: center; padding: 1.5rem; overflow-wrap: anywhere; pointer-events: none; }
#status[hidden] { display: none; }
#sound { --size: 36px; --margin: 12px; position: absolute; z-index: 1; box-sizing: border-box;
         width: var(--size); height: var(--size); padding: 0; display: inline-flex;
         align-items: center; justify-content: center; white-space: nowrap;
         background: #203b36; color: #ffffff; border: 0; border-radius: 18px;
         font: 600 clamp(12px, calc(var(--size) * .4), 24px)/1 "Segoe UI", "Microsoft YaHei UI", sans-serif;
         cursor: pointer; }
#sound[data-position^="top"] { top: var(--margin); }
#sound[data-position^="bottom"] { bottom: var(--margin); }
#sound[data-position$="left"] { left: var(--margin); }
#sound[data-position$="right"] { right: var(--margin); }
#sound[data-position="center"] { left: 50%; top: 50%; transform: translate(-50%, -50%); }
#sound svg { width: 55%; height: 55%; pointer-events: none; }
#sound[data-style="text"] { width: auto; min-width: var(--size); padding: 0 .65em; }
#sound[data-style="text"] svg, #sound[data-style="icon"] span,
#sound[aria-pressed="false"] .waves, #sound[aria-pressed="true"] .muted { display: none; }
#sound:hover { filter: brightness(1.15); }
#sound:focus-visible { outline: 3px solid #ffbf69; outline-offset: 2px; }
#sound[hidden] { display: none; }
</style>
</head>
<body>
<main id="stage"></main>
<button id="sound" type="button" slot="sound" data-position="top-right" data-style="icon" hidden
        aria-pressed="false" aria-label="当前静音，开启声音" title="当前静音，开启声音">
<svg width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="currentColor"
     stroke-linecap="round" stroke-linejoin="round" stroke-width="2" aria-hidden="true">
<path d="M3 9h4l5-4v14l-5-4H3z"/>
<path class="waves" d="M16 9a4 4 0 0 1 0 6 M19 6a8 8 0 0 1 0 12"/>
<path class="muted" d="m16 9 6 6 m0-6-6 6"/>
</svg><span>开启声音</span></button>
<p id="status" role="status">正在加载课件…</p>
<script>
"use strict";
(() => {
    const stage = document.getElementById("stage");
    const status = document.getElementById("status");
    const sound = document.getElementById("sound");
    const bridge = window.chrome && window.chrome.webview;
    let player, api, observer;
    let failed = false, ready = false, playback = null;
    let soundConfigured = false;
    const timeout = setTimeout(() => fail("加载 SWF 文件超时。"), 60000);

    function fail(reason) {
        if (failed) return;
        failed = true;
        clearTimeout(timeout);
        if (observer) observer.disconnect();
        if (player) player.remove();
        const message = String((reason && reason.message) || reason || "播放失败。").slice(0, 600);
        status.textContent = "无法播放课件。" + message;
        status.hidden = false;
        if (bridge) bridge.postMessage("error:" + message);
    }

    function applyPlayback() {
        if (!ready || failed || playback === null) return;
        if (playback === "pause") api.suspend();
        else api.resume();
    }
    if (bridge) bridge.addEventListener("message", event => {
        if (event.data === "pause" || event.data === "resume") {
            playback = event.data;
            applyPlayback();
        } else if (event.data && event.data.type === "soundButton") {
            configureSoundButton(event.data);
        }
    });

    function configureSoundButton(config) {
        if (["top-right", "top-left", "bottom-left", "bottom-right", "center"].includes(config.position))
            sound.dataset.position = config.position;
        if (config.style === "icon" || config.style === "text")
            sound.dataset.style = config.style;
        function setPixels(property, value, min, max) {
            if (Number.isFinite(value))
                sound.style.setProperty(property, Math.max(min, Math.min(max, Math.round(value))) + "px");
        }
        setPixels("--size", config.size, 20, 128);
        setPixels("--margin", config.margin, 0, 256);
        setPixels("border-radius", config.radius, 0, 128);
        for (const [property, value] of [["background-color", config.background], ["color", config.foreground]]) {
            if (typeof value === "string" && /^#(?:[0-9a-f]{3}|[0-9a-f]{6})$/i.test(value))
                sound.style.setProperty(property, value);
        }
        soundConfigured = true;
        if (ready) sound.hidden = false;
    }

    function showSoundButton() {
        api.volume = 0;
        // A slotted button sits inside Ruffle's container. Its trusted click also
        // reaches Ruffle's own AudioContext unlock handler without hitting the canvas.
        const slot = document.createElement("slot");
        slot.name = sound.slot;
        player.shadowRoot.getElementById("container").appendChild(slot);
        player.appendChild(sound);
        for (const event of ["pointerdown", "pointerup", "mousedown", "mouseup", "keydown", "keyup"])
            sound.addEventListener(event, e => e.stopPropagation());
        sound.addEventListener("click", event => {
            if (!event.isTrusted) return;
            const enable = api.volume === 0;
            api.volume = enable ? 1 : 0;
            sound.setAttribute("aria-pressed", String(enable));
            sound.title = enable ? "声音已开启，切换为静音" : "当前静音，开启声音";
            sound.setAttribute("aria-label", sound.title);
            sound.querySelector("span").textContent = enable ? "静音" : "开启声音";
        });
        // WebView2 supplies the XML layout immediately after the ready message.
        sound.hidden = !!bridge && !soundConfigured;
    }

    // Keep native links in Ruffle's shadow UI inside the embedded viewer.
    function blockLinks(event) {
        if (event.composedPath().some(node => node.tagName === "A" && node.hasAttribute("href")))
            event.preventDefault();
    }
    document.addEventListener("click", blockLinks, true);
    document.addEventListener("auxclick", blockLinks, true);

    async function start() {
        const query = new URLSearchParams(location.search);
        const id = query.get("course") || "";
        const encoded = location.hash.slice(1);
        const name = decodeURIComponent(encoded);
        if (!/^[0-9a-f]{16}$/.test(id) || !/^[A-Za-z0-9_!~*'().%+-]+$/.test(encoded) ||
            /[\/\\:\x00-\x1f*"<>?|]/.test(name) || !/\.swf$/i.test(name))
            throw new Error("课件地址无效。");
        const base = "https://" + id + ".course.nim-flash.invalid/";

        // Restrict this document to the course selected by the host.
        const policy = document.createElement("meta");
        policy.httpEquiv = "Content-Security-Policy";
        const sources = "'self' " + base;
        policy.content = "connect-src " + sources +
            "; img-src " + sources + " blob: data:; media-src " + sources +
            " blob: data:; font-src " + sources + " blob: data:";
        document.head.appendChild(policy);

        if (typeof WebAssembly !== "object")
            throw new Error("当前浏览器无法使用 WebAssembly。");
        window.RufflePlayer = {config: {
            publicPath: "/", polyfills: false, base: base, allowScriptAccess: false,
            allowNetworking: "internal", openUrlMode: "deny", socketProxy: [],
            contextMenu: "off", showSwfDownload: false, autoplay: "on", unmuteOverlay: "hidden"
        }};
        await new Promise((resolve, reject) => {
            const script = document.createElement("script");
            script.onload = resolve;
            script.onerror = () => reject(new Error("无法加载本地 Ruffle 运行时。"));
            script.src = "/ruffle.js";
            document.head.appendChild(script);
        });
        if (failed) return;
        player = window.RufflePlayer.newest().createPlayer();
        stage.appendChild(player);
        api = player.ruffle(1);

        // Ruffle 0.8 reports asynchronous stream failures through its panic screen.
        observer = new MutationObserver(() => {
            const panic = player.shadowRoot.querySelector("#panic-body");
            if (panic) fail(panic.textContent.trim() || "Ruffle 无法加载 SWF 文件。");
        });
        observer.observe(player.shadowRoot, {childList: true, subtree: true});
        player.addEventListener("loadeddata", () => {
            if (failed || ready || !api.metadata || api.readyState !== 2) return;
            ready = true;
            clearTimeout(timeout);
            status.hidden = true;
            showSoundButton();
            applyPlayback();
            if (bridge) bridge.postMessage("ready");
        });
        // load() starts streaming. loadeddata confirms that Ruffle accepted the movie.
        await api.load({url: base + encoded, base: base, allowScriptAccess: false,
                        parameters: query.get("vars") || ""});
        // The WASM instance now exists; mute it before the first frame arrives.
        if (!failed && !ready) api.volume = 0;
    }
    start().catch(fail);
})();
</script>
</body>
</html>)NIMFLASH";

} // namespace nim_comp
