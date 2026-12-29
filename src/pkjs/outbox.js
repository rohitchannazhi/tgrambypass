// Sends messages to the watch one at a time, waiting for each to be acknowledged. Answer text is
// sent as a growing string, so whatever arrives while a message is in flight goes in the next one.
var text = require('./text');

var CHUNK_BYTES = 600;
var ANSWER_BYTES = 3600; // The watch keeps answers in a 4 KB buffer.
var MAX_ATTEMPTS = 4;

function Outbox(sendAppMessage) {
  this.sendAppMessage = sendAppMessage;
  this.queue = [];
  this.answer = null;
  this.busy = false;
}

Outbox.prototype.send = function(message) {
  this.queue.push(message);
  this.pump();
};

Outbox.prototype.startAnswer = function(requestId) {
  this.answer = { id: requestId, text: '', sent: 0, done: false };
};

Outbox.prototype.updateAnswer = function(requestId, fullText, done) {
  var answer = this.answer;
  if (!answer || answer.id !== requestId) { return; }
  var fitted = text.takeBytes(fullText, ANSWER_BYTES);
  // Mark a cut-off answer only at the end: the cut could still move while text is arriving.
  answer.text = done && fitted.length < fullText.length ? fitted + '\u2026' : fitted;
  answer.done = done;
  this.pump();
};

Outbox.prototype.next = function() {
  if (this.queue.length) { return this.queue.shift(); }
  var answer = this.answer;
  if (!answer) { return null; }
  if (answer.sent < answer.text.length) {
    var chunk = text.takeBytes(answer.text.slice(answer.sent), CHUNK_BYTES);
    answer.sent += chunk.length;
    return { RequestId: answer.id, Chunk: chunk };
  }
  if (answer.done) {
    this.answer = null;
    return { RequestId: answer.id, Done: 1 };
  }
  return null;
};

Outbox.prototype.pump = function() {
  if (this.busy) { return; }
  var message = this.next();
  if (!message) { return; }
  this.busy = true;
  this.attempt(message, 1);
};

Outbox.prototype.attempt = function(message, count) {
  var self = this;
  function finish() {
    self.busy = false;
    self.pump();
  }
  this.sendAppMessage(message, finish, function() {
    if (count >= MAX_ATTEMPTS) {
      console.log('Watch did not accept a message after ' + count + ' attempts');
      return finish();
    }
    setTimeout(function() { self.attempt(message, count + 1); }, 250 * count);
  });
};

module.exports = Outbox;
