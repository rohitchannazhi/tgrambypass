"""Stands in for api.anthropic.com in emulator tests. The question picks the behaviour."""
import json
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer


class Handler(BaseHTTPRequestHandler):
    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers['content-length'])))
        question = body['messages'][-1]['content']
        print(json.dumps({'turns': len(body['messages']), 'question': question}), flush=True)
        if 'bad key' in question:
            return self.reply(401, 'application/json', json.dumps(
                {'type': 'error', 'error': {'type': 'authentication_error', 'message': 'invalid x-api-key'}}))
        if 'slow' in question:
            time.sleep(5)
        if 'long' in question:
            answer = ' '.join('Sentence number %d, with a **bold** word.' % i for i in range(1, 200))
        else:
            answer = ('It will be mostly cloudy today, with a high of 9 °C and a 20% chance of rain after 4 pm.'
                      '\n\nTomorrow looks brighter:\n- **Morning:** 4 °C, sunny\n- **Afternoon:** 10 °C')
        events = [{'type': 'content_block_delta', 'index': 0, 'delta': {'type': 'text_delta', 'text': answer[i:i + 7]}}
                  for i in range(0, len(answer), 7)]
        events += [{'type': 'message_delta', 'delta': {'stop_reason': 'end_turn'}}, {'type': 'message_stop'}]
        self.reply(200, 'text/event-stream; charset=utf-8',
                   ''.join('event: %s\ndata: %s\n\n' % (e['type'], json.dumps(e)) for e in events))

    def reply(self, status, content_type, text):
        data = text.encode()
        self.send_response(status)
        self.send_header('content-type', content_type)
        self.send_header('content-length', str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, *args):
        pass


ThreadingHTTPServer(('127.0.0.1', int(sys.argv[1])), Handler).serve_forever()
