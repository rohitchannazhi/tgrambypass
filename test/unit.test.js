const test = require('node:test');
const assert = require('node:assert');
const { takeBytes, cleanText } = require('../src/pkjs/text');
const { buildRequest, describeError, StreamReader } = require('../src/pkjs/claude');
const Outbox = require('../src/pkjs/outbox');

test('takeBytes never splits a character', () => {
  assert.equal(takeBytes('héllo', 2), 'h');
  assert.equal(takeBytes('a😀b', 4), 'a');
  assert.equal(takeBytes('a😀b', 5), 'a😀');
});

test('cleanText removes Markdown', () => {
  assert.equal(cleanText('# Title\n\n**Bold** and `code`\n- one\n* two\n-5 °C ', true),
    'Title\n\nBold and code\n• one\n• two\n-5 °C');
});

test('every partial answer is a prefix of the final one', () => {
  const pieces = ['*', '**', '#', '-', '- ', '* ', ' ', '\n', '`', 'word', '5', '😀', 'é', '# '];
  let seed = 1;
  const random = (n) => (seed = (seed * 48271) % 2147483647) % n;
  for (let i = 0; i < 20000; i++) {
    let raw = '';
    for (let j = random(12); j >= 0; j--) raw += pieces[random(pieces.length)];
    const final = cleanText(raw, true);
    for (let k = 0; k <= raw.length; k++) {
      const partial = cleanText(raw.slice(0, k), false);
      assert.ok(final.startsWith(partial), JSON.stringify({ raw, k, partial, final }));
    }
  }
});

test('the stream reader copes with events cut anywhere', () => {
  const body = [
    { type: 'content_block_delta', delta: { type: 'thinking_delta', thinking: 'hmm' } },
    { type: 'content_block_delta', delta: { type: 'text_delta', text: 'Héllo ' } },
    { type: 'content_block_delta', delta: { type: 'text_delta', text: 'there' } },
    { type: 'message_delta', delta: { stop_reason: 'end_turn' } },
    { type: 'message_stop' }
  ].map((e) => `event: ${e.type}\ndata: ${JSON.stringify(e)}\n\n`).join('');
  const reader = new StreamReader();
  for (let i = 1; i <= body.length; i++) reader.read(body.slice(0, i));
  assert.deepEqual([reader.text, reader.stopReason, reader.ended], ['Héllo there', 'end_turn', true]);
});

test('requests follow the settings', () => {
  const opus = buildRequest({ ApiKey: ' k ' }, [], 'hi', new Date());
  assert.equal(opus.headers['x-api-key'], 'k');
  assert.equal(opus.body.model, 'claude-opus-5-6');
  assert.equal(opus.body.fallbacks, 'default');
  assert.equal(opus.body.tools.length, 1);
  const haiku = buildRequest({ Model: 'claude-haiku-5-5', WebSearch: false }, [], 'hi', new Date());
  assert.ok(!('fallbacks' in haiku.body) && !('tools' in haiku.body) && !haiku.headers['anthropic-beta']);
});

test('errors are explained', () => {
  assert.match(describeError(401, {}), /API key/);
  assert.match(describeError(0), /internet/);
  assert.equal(describeError(400, { message: 'Credit balance too low' }), 'Credit balance too low');
});

test('the outbox delivers the whole answer in order, in small pieces, despite failures', () => {
  let received = '';
  let done = 0;
  let calls = 0;
  const realSetTimeout = global.setTimeout;
  global.setTimeout = (fn) => fn();
  try {
    const outbox = new Outbox((message, ok, failed) => {
      if (++calls % 3 === 0) return failed();
      if (message.Chunk) {
        assert.ok(Buffer.byteLength(message.Chunk) <= 600);
        received += message.Chunk;
      }
      if (message.Done) done++;
      ok();
    });
    outbox.startAnswer(1);
    outbox.updateAnswer(1, 'é'.repeat(500), false);
    outbox.updateAnswer(1, 'é'.repeat(3000), false);
    outbox.updateAnswer(1, 'é'.repeat(3000), true);
  } finally {
    global.setTimeout = realSetTimeout;
  }
  assert.equal(received, 'é'.repeat(1800) + '…');
  assert.ok(Buffer.byteLength(received) < 4096);
  assert.equal(done, 1);
});
