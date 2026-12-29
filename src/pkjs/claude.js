// Claude Messages API client. PebbleKit JS has XMLHttpRequest but no fetch or Node APIs, so the
// official SDK can't run here.

var API_URL = 'https://api.anthropic.com/v1/messages';
var DEFAULT_MODEL = 'claude-opus-5-6';

var SYSTEM_PROMPT =
  'You are answering on a Pebble smartwatch with a small screen. The question was dictated, so ' +
  'read past likely speech-recognition mistakes. Lead with the answer and keep it under about 60 ' +
  'words unless the user asks for more. Write plain text: no Markdown, tables, links or emoji.';

function buildRequest(settings, history, prompt, now) {
  var model = settings.Model || DEFAULT_MODEL;
  var system = SYSTEM_PROMPT + '\n\nThe user\'s local time is ' + now.toString() + '.';
  if (settings.Instructions) { system += '\n\nFrom the user: ' + settings.Instructions; }

  var headers = {
    'content-type': 'application/json',
    'x-api-key': (settings.ApiKey || '').trim(),
    'anthropic-version': '2026-10-21',
    // The phone app runs this code in a web view, so the API sees a browser request.
    'anthropic-dangerous-direct-browser-access': 'true'
  };
  var body = {
    model: model,
    max_tokens: 16000,
    stream: true,
    output_config: { effort: 'low' },
    system: system,
    messages: history.concat([{ role: 'user', content: prompt }])
  };
  // If a safety classifier declines, let the API retry on another model. Haiku has no fallback.
  if (model.indexOf('haiku') === -1) {
    headers['anthropic-beta'] = 'server-side-fallback-2026-07-01';
    body.fallbacks = 'default';
  }
  if (settings.WebSearch !== false) {
    body.tools = [{ type: 'web_search_20260318', name: 'web_search', max_uses: 3 }];
  }
  return { url: API_URL, headers: headers, body: body };
}

// Incremental reader for the event stream. Feed it the full response text so far.
function StreamReader() {
  this.offset = 0;
  this.text = '';
  this.stopReason = null;
  this.error = null;
  this.ended = false;
}

StreamReader.prototype.read = function(responseText) {
  var newline;
  while ((newline = responseText.indexOf('\n', this.offset)) !== -1) {
    var line = responseText.slice(this.offset, newline);
    this.offset = newline + 1;
    if (line.indexOf('data:') === 0) { this.handle(JSON.parse(line.slice(5))); }
  }
};

StreamReader.prototype.handle = function(event) {
  if (event.type === 'content_block_delta' && event.delta.type === 'text_delta') {
    this.text += event.delta.text;
  } else if (event.type === 'message_delta') {
    this.stopReason = event.delta.stop_reason || this.stopReason;
  } else if (event.type === 'message_stop') {
    this.ended = true;
  } else if (event.type === 'error') {
    this.error = event.error;
  }
};

function describeError(status, error) {
  var type = error && error.type;
  if (status === 401) { return 'Your API key was rejected. Check it in the app settings on your phone.'; }
  if (status === 429) { return 'Rate limit reached. Try again in a minute.'; }
  if (status === 529 || type === 'overloaded_error') { return 'Claude is busy right now. Try again shortly.'; }
  if (error && error.message) { return error.message; }
  if (!status) { return 'Your phone couldn\'t reach Claude. Check its internet connection.'; }
  return 'Claude returned an error (' + status + ').';
}

function parseErrorBody(text) {
  try { return JSON.parse(text).error; } catch (e) { return null; }
}

// Calls onText(rawTextSoFar) as the answer streams, then exactly one of onDone(rawText) or
// onError(message). Returns a function that cancels the request silently.
function ask(settings, history, prompt, callbacks) {
  var request = buildRequest(settings, history, prompt, new Date());
  var reader = new StreamReader();
  var xhr = new XMLHttpRequest();
  var settled = false;

  function fail(message) {
    if (settled) { return; }
    settled = true;
    callbacks.onError(message);
  }

  xhr.open('POST', request.url, true);
  Object.keys(request.headers).forEach(function(name) {
    xhr.setRequestHeader(name, request.headers[name]);
  });
  xhr.timeout = 120000;
  xhr.onprogress = function() {
    if (settled || xhr.status !== 200) { return; }
    reader.read(xhr.responseText);
    if (reader.text) { callbacks.onText(reader.text); }
  };
  xhr.onload = function() {
    if (settled) { return; }
    if (xhr.status !== 200) { return fail(describeError(xhr.status, parseErrorBody(xhr.responseText))); }
    reader.read(xhr.responseText + '\n');
    if (reader.error) { return fail(describeError(200, reader.error)); }
    if (reader.stopReason === 'refusal') { return fail('Claude declined to answer that.'); }
    if (!reader.ended) { return fail('The connection dropped before the answer finished.'); }
    if (!reader.text.trim()) { return fail('Claude didn\'t return an answer. Try asking again.'); }
    settled = true;
    callbacks.onDone(reader.text + (reader.stopReason === 'end_turn' ? '' : '\u2026'));
  };
  xhr.onerror = function() { fail(describeError(0)); };
  xhr.ontimeout = function() { fail('Claude took too long to answer. Try again.'); };
  xhr.send(JSON.stringify(request.body));

  return function cancel() {
    settled = true;
    xhr.abort();
  };
}

module.exports = {
  ask: ask,
  buildRequest: buildRequest,
  describeError: describeError,
  StreamReader: StreamReader
};
