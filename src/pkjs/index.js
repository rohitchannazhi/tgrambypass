var Clay = require('@rebble/clay');
var claude = require('./claude');
var config = require('./config');
var Outbox = require('./outbox');
var text = require('./text');

var MAX_HISTORY = 20; // messages, so 10 exchanges

// Events are handled here rather than by Clay, which would send every setting, including the API
// key, to the watch.
var clay = new Clay(config, null, { autoHandleEvents: false });
var outbox = new Outbox(function(message, ok, failed) { Pebble.sendAppMessage(message, ok, failed); });
var cancelRequest = null;

function readJson(key, fallback) {
  try { return JSON.parse(localStorage.getItem(key)) || fallback; } catch (e) { return fallback; }
}

function getSettings() { return readJson('clay-settings', {}); }
function getHistory() { return readJson('history', []); }

function sendWatchSettings(isReady) {
  var settings = getSettings();
  var prompts = config.DEFAULT_QUICK_PROMPTS.map(function(fallback, i) {
    var saved = settings['QuickPrompt' + (i + 1)];
    return text.takeBytes((saved === undefined ? fallback : saved).trim(), 60);
  }).filter(Boolean);
  var message = {
    QuickPrompts: prompts.join('\n'),
    ConfirmVoice: settings.ConfirmVoice === false ? 0 : 1
  };
  if (isReady) { message.Ready = 1; }
  outbox.send(message);
}

// Show the last exchange again, so leaving the app by accident doesn't lose the answer.
function restoreLastAnswer() {
  var history = getHistory();
  if (history.length < 2) { return; }
  outbox.startAnswer(0);
  outbox.send({ RequestId: 0, Question: text.takeBytes(history[history.length - 2].content, 500) });
  outbox.updateAnswer(0, text.cleanText(history[history.length - 1].content, true), true);
}

function stopRequest() {
  if (cancelRequest) { cancelRequest(); }
  cancelRequest = null;
}

function ask(requestId, prompt) {
  stopRequest();
  var settings = getSettings();
  if (!settings.ApiKey) {
    outbox.send({ RequestId: requestId, Error: 'Add your Claude API key in this app\'s settings on your phone.' });
    return;
  }
  var history = getHistory();
  outbox.startAnswer(requestId);
  cancelRequest = claude.ask(settings, history, prompt, {
    onText: function(raw) { outbox.updateAnswer(requestId, text.cleanText(raw, false), false); },
    onDone: function(raw) {
      cancelRequest = null;
      history = history.concat([{ role: 'user', content: prompt }, { role: 'assistant', content: raw }]);
      localStorage.setItem('history', JSON.stringify(history.slice(-MAX_HISTORY)));
      outbox.updateAnswer(requestId, text.cleanText(raw, true), true);
    },
    onError: function(message) {
      cancelRequest = null;
      outbox.answer = null;
      outbox.send({ RequestId: requestId, Error: text.takeBytes(message, 300) });
    }
  });
}

Pebble.addEventListener('ready', function() {
  sendWatchSettings(true);
  restoreLastAnswer();
});

Pebble.addEventListener('appmessage', function(e) {
  if (e.payload.NewChat) {
    stopRequest();
    outbox.answer = null;
    localStorage.removeItem('history');
  } else if (e.payload.Prompt) {
    ask(e.payload.RequestId, e.payload.Prompt);
  }
});

Pebble.addEventListener('showConfiguration', function() { Pebble.openURL(clay.generateUrl()); });

Pebble.addEventListener('webviewclosed', function(e) {
  if (!e || !e.response) { return; }
  clay.getSettings(e.response, false); // also saves them
  sendWatchSettings(false);
});
