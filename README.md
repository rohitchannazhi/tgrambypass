# Claude for Pebble

Ask Claude a question by voice from your Pebble and read the answer on your wrist. Unofficial, and not affiliated with Anthropic.

![Home screen](docs/home.png) ![An answer](docs/answer.png) ![Menu](docs/menu.png)

Runs on Pebble Time 2 (`emery`), Pebble Round 2 (`gabbro`) and Pebble 2 Duo (`flint`).

## Set up

1. Build `build/tgrambypass.pbw` (below), copy it to your phone and open it with the Pebble app.
2. In the Pebble app, open the settings for Claude and paste an API key from [platform.claude.com](https://platform.claude.com). API usage is billed separately from a Claude subscription.

To jump straight to listening, assign Claude to a Quick Launch button in the watch's settings.

## Use

| Button | Action |
| --- | --- |
| Select | Ask a question, or a follow-up |
| Hold Select | New chat and quick prompts |
| Up / Down | Scroll (or drag, on a touchscreen) |

Follow-ups keep the context of the last 10 exchanges until you start a new chat. The settings also cover the model, web search, quick prompts, and a line about you that is sent with every question.

Your key and chat history are stored on the phone, not the watch. Questions go from the phone directly to Anthropic's API; dictation uses the Pebble app's speech service.

## Build

Needs Node 22 and the [Pebble SDK](https://developer.repebble.com/sdk/).

```sh
npm install
pebble build
pebble install --phone <phone IP>   # or copy build/tgrambypass.pbw to the phone
```

## Test

```sh
npm test                       # phone-side logic
scripts/emulator.sh emery      # the whole app against a fake Claude server; needs a display
```

The emulator script saves screenshots in `build/screenshots`.
