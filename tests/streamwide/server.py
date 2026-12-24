# Stands in for the addons: /<anything>?wait=<seconds> answers {"streams": []} after that long. /open: requests held now.
import sys, time, select
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

held = 0


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        global held
        wait = float(self.path.split("wait=")[1]) if "wait=" in self.path else 0
        held += wait > 0
        end, gone = time.time() + wait, False
        while time.time() < end and not gone:  # (readable while it waits: the app hung up)
            gone = bool(select.select([self.connection], [], [], min(0.1, max(0, end - time.time())))[0])
        held -= wait > 0
        if gone:
            self.close_connection = True
            return
        body = b'{"streams": [], "held": %d}' % held
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *args):
        pass


class Server(ThreadingHTTPServer):
    daemon_threads = True
    request_queue_size = 128


Server(("127.0.0.1", int(sys.argv[1])), Handler).serve_forever()
