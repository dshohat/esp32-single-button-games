"""Show ESP32 single-button kit games on this computer's screen.

A game built with big_screen.h reports what is happening on every frame over the
USB serial port. This program passes that on to a page in your browser, which
draws the game in colour at full resolution with the game's bigscreen/view.js,
and sends key presses and clicks back to the game. A game without a view.js is
shown as an enlarged copy of the kit's own screen.

    python bigscreen.py [--port COM6] [--http 8765] [--no-browser]

Only one program can use the serial port at a time. Close the page before
uploading a game: this program then stops by itself within half a minute.
"""
import argparse
import base64
import json
import re
import struct
import sys
import threading
import time
import webbrowser
import zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlsplit

import serial
from serial.tools import list_ports

WIDTH, HEIGHT = 128, 64
FRAME_BYTES = WIDTH * HEIGHT // 8
PACKET_START = b"\xa5\x5a"
PACKET_TYPES = b"ISF"  # info, state, a copy of the kit's screen
MAX_PAYLOAD = 4096
PREFIX = b"\x02"
NORMAL_BAUD = 115200
KIT_USB_ID = (0x10C4, 0xEA60)
HERE = Path(__file__).resolve().parent
# Each game folder holds a copy of this program and, in bigscreen/view.js, the code that draws that game.
GAMES = HERE.parent.parent
PAGE_FILES = {
    "/": ("index.html", "text/html; charset=utf-8"),
    "/draw.js": ("draw.js", "text/javascript; charset=utf-8"),
}
HELLO = re.compile(rb"BIGSCREEN \d+ ([a-z0-9][a-z0-9-]{0,39}) \d+\r?\n")
INPUTS = (b"D", b"U", b"L", b"l", b"R", b"r")
POINTER = re.compile(rb"P(\d{1,3})")
KEY = re.compile(rb"[Yy][a-z0-9]")
DEBUG_LETTERS = re.compile(rb"[A-Za-z]{1,32}")
LOCAL_NAMES = ("127.0.0.1", "localhost")


def find_port():
    matches = [port.device for port in list_ports.comports() if (port.vid, port.pid) == KIT_USB_ID]
    if len(matches) == 1:
        return matches[0]
    raise SystemExit("Expected exactly one CP210x serial port for the kit, found: %s. Name it with --port."
                     % (", ".join(matches) or "none"))


def fletcher(data):
    first = second = 0
    for value in data:
        first = (first + value) % 255
        second = (second + first) % 255
    return first, second


def to_png(frame, scale=8):
    rows = []
    for y in range(HEIGHT):
        line = bytearray()
        for x in range(WIDTH):
            lit = frame[x + (y // 8) * WIDTH] >> (y & 7) & 1
            line += (b"\xff" if lit else b"\x00") * scale
        rows.append(b"\x00" + bytes(line))
    raw = b"".join(row for row in rows for _ in range(scale))

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    header = struct.pack(">IIBBBBB", WIDTH * scale, HEIGHT * scale, 8, 0, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b"")


class Link(threading.Thread):
    """Keeps the serial connection to the kit and holds the newest of everything it sends."""

    def __init__(self, port_name, fast_baud):
        super().__init__(daemon=True)
        self.port_name = port_name
        self.fast_baud = fast_baud
        self.changed = threading.Condition()
        self.game = None   # name of the linked game
        self.info = None   # its fixed facts, as JSON text
        self.state = None  # its newest report, as JSON text
        self.frame = None  # the newest copy of the kit's screen
        self.info_count = self.state_count = self.frame_count = 0
        self.pixel_viewers = 0
        self.damaged = 0
        self.rate = 0.0
        self.status = "opening " + port_name
        self.failed = False
        self.stopping = False
        self._port = None
        self._linked = False
        self._writing = threading.Lock()

    def stop(self):
        self.stopping = True

    def send(self, data):
        """Sends bytes to the game straight away; returns whether they went out."""
        with self._writing:
            if not self._linked:
                return False
            try:
                self._port.write(data)
            except serial.SerialException:
                return False
            return True

    def grab(self, timeout=1.0):
        """Asks the game for one copy of the kit's screen."""
        with self.changed:
            seen = self.frame_count
        if not self.send(PREFIX + b"G"):
            return None
        deadline = time.monotonic() + timeout
        with self.changed:
            while self.frame_count == seen:
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    return None
                self.changed.wait(remaining)
            return self.frame

    def run(self):
        first_try = True
        while not self.stopping:
            port = serial.Serial()
            port.port = self.port_name
            port.baudrate = NORMAL_BAUD
            port.timeout = 0.02
            # Leaving both lines released keeps the board from restarting when the port opens.
            port.dtr = False
            port.rts = False
            try:
                port.open()
            except serial.SerialException as error:
                self._unlink("cannot open %s: %s" % (self.port_name, error))
                if first_try:
                    self.failed = True
                    return
                time.sleep(2.0)
                continue
            first_try = False
            if hasattr(port, "set_buffer_size"):
                # Room for a few seconds of reports, for when this computer is too busy to read them at once.
                port.set_buffer_size(rx_size=65536)
            self._port = port
            try:
                self._talk(port)
            except serial.SerialException as error:
                self._unlink("lost %s: %s" % (self.port_name, error))
            finally:
                with self._writing:
                    self._linked = False
                    try:
                        port.write(PREFIX + b"X")
                        port.flush()
                    except serial.SerialException:
                        pass
                    port.close()
            if not self.stopping:
                time.sleep(2.0)

    def _say(self, status):
        with self.changed:
            if self.status != status:
                self.status = status
                self.changed.notify_all()

    def _unlink(self, status):
        with self._writing:
            self._linked = False
        with self.changed:
            self.game = self.info = self.state = self.frame = None
            self.info_count += 1
            self.rate = 0.0
            self.status = status
            self.changed.notify_all()

    def _greet(self, port):
        """Asks the game to start the link; returns its name, or None if nothing answered."""
        with self._writing:
            # A game left at the fast speed by an earlier run must be told to stop first.
            port.baudrate = self.fast_baud
            port.write(PREFIX + b"X")
            port.flush()
            time.sleep(0.15)
            port.baudrate = NORMAL_BAUD
            port.reset_input_buffer()
            port.write(PREFIX + (b"9" if self.fast_baud == 921600 else b"4"))
            port.flush()
            reply = b""
            deadline = time.monotonic() + 0.6
            while time.monotonic() < deadline:
                reply += port.read(64)
                match = HELLO.search(reply)
                if match:
                    port.baudrate = self.fast_baud
                    self._linked = True
                    return match.group(1).decode("ascii")
        return None

    def _talk(self, port):
        pending = bytearray()
        linked = False
        packet_at = hello_at = asked_at = rate_at = 0.0
        states = 0
        while not self.stopping:
            now = time.monotonic()
            if linked and now - packet_at > 2.0:
                linked = False
                self._unlink("waiting for the game")
            if not linked:
                if now - hello_at < 1.0:
                    time.sleep(0.05)
                    continue
                hello_at = now
                game = self._greet(port)
                if game is None:
                    self._say("waiting for the game")
                    continue
                linked = True
                pending.clear()
                packet_at = rate_at = time.monotonic()
                asked_at = 0.0
                states = 0
                with self.changed:
                    self.game = game
                    self.status = "live"
                    self.changed.notify_all()
                continue

            if now - asked_at > 0.5:
                # Says which streams are wanted, and is the sign of life that keeps the link up.
                asked_at = now
                self.send(PREFIX + (b"F" if self.pixel_viewers else b"f"))
                if self.info is None:
                    self.send(PREFIX + b"I")

            pending += port.read(port.in_waiting or 1)
            for kind, payload in self._packets(pending):
                packet_at = time.monotonic()
                if kind == ord("S"):
                    states += 1
                self._accept(kind, payload)
            if now - rate_at >= 1.0:
                self.rate = states / (now - rate_at)
                states = 0
                rate_at = now

    def _packets(self, pending):
        """Takes every complete, undamaged packet off the front of `pending`."""
        while True:
            start = pending.find(PACKET_START)
            if start < 0:
                del pending[:max(0, len(pending) - 1)]
                return
            if len(pending) < start + 5:
                del pending[:start]
                return
            kind = pending[start + 2]
            size = pending[start + 3] | pending[start + 4] << 8
            if kind not in PACKET_TYPES or size > MAX_PAYLOAD:
                del pending[:start + 1]
                continue
            end = start + 5 + size + 2
            if len(pending) < end:
                del pending[:start]
                return
            body = bytes(pending[start + 2:end - 2])
            if fletcher(body) != (pending[end - 2], pending[end - 1]):
                # Not a real packet start, or a damaged packet: look for the next one.
                self.damaged += 1
                del pending[:start + 1]
                continue
            del pending[:end]
            yield kind, body[3:]

    def _accept(self, kind, payload):
        with self.changed:
            if kind == ord("F"):
                if len(payload) != FRAME_BYTES:
                    return
                self.frame = payload
                self.frame_count += 1
            else:
                text = payload.decode("ascii", "replace").replace("\n", " ")
                if kind == ord("I"):
                    try:
                        json.loads(text)
                    except ValueError:
                        return
                    self.info = text
                    self.info_count += 1
                else:
                    self.state = text
                    self.state_count += 1
            self.changed.notify_all()


class QuietServer(ThreadingHTTPServer):
    daemon_threads = True

    def handle_error(self, request, client_address):
        # A page that closes mid-request is normal, not worth a traceback.
        if not isinstance(sys.exc_info()[1], ConnectionError):
            super().handle_error(request, client_address)


class App:
    """Serves the page and the game's stream to the browser, and takes its input."""

    def __init__(self, link, http_port):
        self.link = link
        self.viewers = 0
        self.had_viewer = False
        self.idle_since = time.monotonic()
        self.lock = threading.Lock()
        app = self

        class Handler(BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"

            def log_message(self, *args):
                pass

            def reply(self, status, body=b"", kind="text/plain"):
                self.send_response(status)
                self.send_header("Content-Type", kind)
                self.send_header("Content-Length", str(len(body)))
                self.send_header("Cache-Control", "no-store")
                self.end_headers()
                self.wfile.write(body)

            def local(self):
                """Refuses requests that do not come from a page of this program."""
                host = (self.headers.get("Host") or "").rsplit(":", 1)[0]
                origin = self.headers.get("Origin")
                if host in LOCAL_NAMES and (origin is None or urlsplit(origin).hostname in LOCAL_NAMES):
                    return True
                self.reply(403, b"local use only")
                return False

            def do_GET(self):
                if not self.local():
                    return
                path, _, query = self.path.partition("?")
                link = app.link
                if path in PAGE_FILES:
                    name, kind = PAGE_FILES[path]
                    self.reply(200, (HERE / name).read_bytes(), kind)
                elif path == "/view.js":
                    view = app.view_file()
                    if view is None:
                        self.reply(404, b"this game has no view.js")
                    else:
                        self.reply(200, view.read_bytes(), "text/javascript; charset=utf-8")
                elif path == "/stream":
                    app.stream(self, "pixels=1" in query.split("&"))
                elif path == "/screenshot.png":
                    frame = link.grab()
                    if frame is None:
                        self.reply(404, b"the game did not send its screen")
                    else:
                        self.reply(200, to_png(frame), "image/png")
                elif path in ("/state", "/info"):
                    text = link.state if path == "/state" else link.info
                    if text is None:
                        self.reply(404, b"nothing from the game yet")
                    else:
                        self.reply(200, text.encode("ascii", "replace"), "application/json")
                elif path == "/status":
                    self.reply(200, json.dumps(app.status()).encode("ascii"), "application/json")
                else:
                    self.reply(404, b"not found")

            def do_POST(self):
                if not self.local():
                    return
                length = int(self.headers.get("Content-Length") or 0)
                if length > 64:
                    self.close_connection = True
                    self.reply(413, b"too long")
                    return
                body = self.rfile.read(length)
                pointer = POINTER.fullmatch(body)
                if self.path == "/input" and body in INPUTS:
                    app.link.send(PREFIX + body)
                    self.reply(200, b"ok")
                elif self.path == "/input" and pointer and int(pointer.group(1)) <= 255:
                    # The mouse position across the picture, as one byte.
                    app.link.send(PREFIX + b"P" + bytes([int(pointer.group(1))]))
                    self.reply(200, b"ok")
                elif self.path == "/input" and KEY.fullmatch(body):
                    # A key that the game asked for by name, going down (Y) or up (y).
                    app.link.send(PREFIX + body)
                    self.reply(200, b"ok")
                elif self.path == "/debug" and DEBUG_LETTERS.fullmatch(body):
                    # Plain letters only mean something to a game built with its test hooks.
                    app.link.send(body)
                    self.reply(200, b"ok")
                elif self.path == "/quit":
                    self.reply(200, b"ok")
                    threading.Thread(target=app.server.shutdown, daemon=True).start()
                else:
                    self.reply(400, b"not understood")

        self.server = QuietServer(("127.0.0.1", http_port), Handler)

    def view_file(self):
        """The linked game's own drawing code for the page, if it has any."""
        game = self.link.game
        if not game:
            return None
        path = GAMES / game / "bigscreen" / "view.js"
        return path if path.is_file() else None

    def status(self):
        link = self.link
        return {"state": link.status, "game": link.game, "view": self.view_file() is not None,
                "rate": round(link.rate, 1), "port": link.port_name, "damaged": link.damaged,
                "viewers": self.viewers}

    def stream(self, handler, pixels):
        handler.send_response(200)
        handler.send_header("Content-Type", "text/event-stream")
        handler.send_header("Cache-Control", "no-store")
        handler.send_header("Transfer-Encoding", "chunked")
        handler.end_headers()

        def emit(text):
            data = text.encode("ascii", "replace")
            handler.wfile.write(b"%x\r\n%s\r\n" % (len(data), data))
            handler.wfile.flush()

        link = self.link
        with self.lock:
            self.viewers += 1
            self.had_viewer = True
            if pixels:
                link.pixel_viewers += 1
        if pixels:
            link.send(PREFIX + b"F")
        info_seen = state_seen = frame_seen = -1
        status_at = 0.0
        try:
            while True:
                with link.changed:
                    if (link.info_count == info_seen and link.state_count == state_seen
                            and (not pixels or link.frame_count == frame_seen)):
                        link.changed.wait(0.5)
                    info_count, info = link.info_count, link.info
                    state_count, state = link.state_count, link.state
                    frame_count, frame = link.frame_count, link.frame
                parts = []
                if info_count != info_seen:
                    info_seen = info_count
                    parts.append("event: info\ndata: %s\n\n" % (info or "null"))
                if state_count != state_seen and state is not None:
                    state_seen = state_count
                    parts.append("event: state\ndata: %s\n\n" % state)
                if pixels and frame_count != frame_seen and frame is not None:
                    frame_seen = frame_count
                    parts.append("event: frame\ndata: %s\n\n" % base64.b64encode(frame).decode("ascii"))
                now = time.monotonic()
                if now - status_at >= 1.0:
                    status_at = now
                    parts.append("event: status\ndata: %s\n\n" % json.dumps(self.status()))
                if parts:
                    emit("".join(parts))
        except OSError:
            pass
        finally:
            handler.close_connection = True
            with self.lock:
                self.viewers -= 1
                self.idle_since = time.monotonic()
                if pixels:
                    link.pixel_viewers -= 1

    def watch(self):
        """Reports progress, and stops the program once nobody is looking."""
        started = time.monotonic()
        reported = 0.0
        while True:
            time.sleep(1.0)
            now = time.monotonic()
            with self.lock:
                viewers, had_viewer, idle = self.viewers, self.had_viewer, now - self.idle_since
            if viewers == 0 and (idle > 20 if had_viewer else now - started > 180):
                print("No page is open, so stopping to free the serial port.", flush=True)
                self.server.shutdown()
                return
            if now - reported >= 5:
                reported = now
                status = self.status()
                print("%s | %s | %.1f updates/s | %d damaged | %d page(s) open"
                      % (status["state"], status["game"] or "no game", status["rate"], status["damaged"], viewers),
                      flush=True)


def main():
    parser = argparse.ArgumentParser(description="Show ESP32 single-button kit games on this computer's screen.")
    parser.add_argument("--port", help="the kit's serial port, for example COM6; found automatically if left out")
    parser.add_argument("--http", type=int, default=8765, help="local port for the page (default 8765)")
    parser.add_argument("--baud", type=int, choices=(460800, 921600), default=460800,
                        help="serial speed while the link is up")
    parser.add_argument("--no-browser", action="store_true", help="do not open the page automatically")
    args = parser.parse_args()

    port_name = args.port or find_port()
    url = "http://127.0.0.1:%d/" % args.http
    link = Link(port_name, args.baud)
    try:
        app = App(link, args.http)
    except OSError as error:
        raise SystemExit("Cannot use local port %d (%s). The big screen may already be running at %s"
                         % (args.http, error, url))
    link.start()
    time.sleep(0.5)
    if link.failed:
        app.server.server_close()
        raise SystemExit("%s. Is another program using the port?" % link.status)

    print("Big screen page: %s (kit on %s)" % (url, port_name), flush=True)
    threading.Thread(target=app.watch, daemon=True).start()
    if not args.no_browser:
        webbrowser.open(url)
    try:
        app.server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        link.stop()
        link.join(2)
        app.server.server_close()


if __name__ == "__main__":
    main()
