// Text helpers for the watch screen. Plain ES5: this runs in the phone's PebbleKit JS engine.

function utf8Length(ch) {
  var code = ch.codePointAt ? ch.codePointAt(0) : ch.charCodeAt(0);
  return code < 0x80 ? 1 : code < 0x800 ? 2 : code < 0x10000 ? 3 : 4;
}

// Longest prefix of str that fits in maxBytes of UTF-8 without splitting a character.
function takeBytes(str, maxBytes) {
  var bytes = 0;
  var i = 0;
  while (i < str.length) {
    var code = str.charCodeAt(i);
    var width = code >= 0xd800 && code <= 0xdbff && i + 1 < str.length ? 2 : 1;
    var size = utf8Length(str.substr(i, width));
    if (bytes + size > maxBytes) { break; }
    bytes += size;
    i += width;
  }
  return str.slice(0, i);
}

// The watch shows plain text, so drop any Markdown marks Claude uses anyway. While the answer is
// still streaming, hold back trailing marks (or half of an emoji), because what they mean depends
// on the next characters. That keeps every partial result a prefix of the final one.
function cleanText(raw, finished) {
  var text = raw;
  if (!finished) {
    text = text.replace(/[\s#*`\-]+$/, '').replace(/[\ud800-\udbff]$/, '');
  }
  text = text.replace(/\*\*|`/g, '')
    .replace(/^[ \t]*#+[ \t]+/gm, '')
    .replace(/^[ \t]*[*\-][ \t]+/gm, '\u2022 ')
    .replace(/^\s+/, '');
  return finished ? text.replace(/\s+$/, '') : text;
}

module.exports = { takeBytes: takeBytes, cleanText: cleanText };
