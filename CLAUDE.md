# Claude for Pebble

- Check a change with `npm test`, `pebble build`, and `scripts/emulator.sh <emery|gabbro|flint>`, then look at the screenshots in `build/screenshots`. The three platforms can run in parallel.
- Without a display, start one first: `Xvfb :99 & export DISPLAY=:99`.
- If every emulator command says "Connection refused" in a container without IPv6, change the pypkjs listen address in the installed pebble-tool (`pypkjs/runner/websocket.py`) from `""` to `"127.0.0.1"`.
- The emulator delivers a response only once it is complete, so streaming can only be seen on a real phone.
- Phone-side code in `src/pkjs` stays ES5 without `fetch`, because the phone app's JavaScript engine varies.
- The API key must not be sent to the watch, which is why `index.js` handles Clay's events itself.
