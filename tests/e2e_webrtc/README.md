# Browser <-> browser call test

Needs a running gateway with `[webrtc] enabled=1` and extensions 1001-1003 (password `pw<ext>`, `webrtc_allowed`) on
domain `nadhivox.test`, and a Chromium binary (Playwright's cache by default).

    npm i && npm run bundle
    WS=wss://127.0.0.1:18089 DOMAIN=nadhivox.test npm test

The page is served from http://127.0.0.1 because getUserMedia is not available on about:blank (not a secure context).
