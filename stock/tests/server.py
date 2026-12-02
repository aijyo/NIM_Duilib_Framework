"""Loopback Stock/1 fixture. Run server.py [--port 8765], or server.py path/to/stock_network_test."""

import argparse
import base64
import hashlib
import json
import socketserver
import struct
import subprocess
import sys
import threading
from collections import Counter
from http.server import BaseHTTPRequestHandler


class PeerClosed(Exception):
    pass


def read_exact(reader, length):
    data = reader.read(length)
    if len(data) != length:
        raise PeerClosed()
    return data


def receive(reader):
    first, second = read_exact(reader, 2)
    opcode = first & 15
    if not (first & 128 and second & 128):
        raise ValueError("fixture expects one masked client frame")
    length = second & 127
    if length == 126:
        length, = struct.unpack("!H", read_exact(reader, 2))
    elif length == 127:
        length, = struct.unpack("!Q", read_exact(reader, 8))
    if length > 1024 * 1024:
        raise ValueError("fixture command exceeds 1 MiB")
    mask = read_exact(reader, 4)
    data = bytes(c ^ mask[i % 4] for i, c in enumerate(read_exact(reader, length)))
    return opcode, data


def transmit(writer, opcode, payload):
    length = len(payload)
    if length < 126:
        prefix = bytes((128 | opcode, length))
    elif length < 65536:
        prefix = bytes((128 | opcode, 126)) + struct.pack("!H", length)
    else:
        prefix = bytes((128 | opcode, 127)) + struct.pack("!Q", length)
    writer.write(prefix + payload)
    writer.flush()


CAPABILITIES = {
    "datasets": ["bars", "minutes", "quote", "trades", "book"],
    "markets": ["SYN"], "periods": ["1d", "1m", "tick"], "sessions": ["regular"],
    "adjustments": ["raw"], "max_page_size": 32, "realtime": True, "sequenced": True, "revisions": True,
}


def market_event(key, seq, snapshot=False):
    kind = key["dataset"]
    timestamp = str(1_000_000 if kind == "trades" and seq in (10, 11) else seq * 1_000_000)
    event = {"v": 1, "key": key, "id": f"{kind}-{seq}", "sequence": str(seq), "received_at": timestamp}
    if kind == "trades":
        event.update(kind="trades", trades=[{"id": f"T{seq}", "time": timestamp, "day": 20240102,
                                             "price": "12.345678901", "volume": "3", "side": "buy"}])
    elif kind == "book":
        event.update(kind="book_snapshot" if snapshot else "book_delta",
                     book={"time": timestamp, "bids": [{"price": "12", "volume": str(seq), "orders": "1"}], "asks": []})
    elif kind == "quote":
        event.update(kind="quote_patch", quote={"time": timestamp, "fields": {"current": "10.25", "previous_close": None}})
    else:
        event.update(kind="upsert", bars=[{"time": timestamp, "day": 20240102, "state": "final",
                                          "session": "regular", "close": str(10 + seq), "volume": "2"}],
                     coverage=[{"begin": timestamp, "end": str(int(timestamp) + 1), "kind": "data"}])
    return event


def history(command):
    key = command["key"]
    if key["instrument"] == "DENIED":
        return {"status": "denied"}
    if key["dataset"] not in CAPABILITIES["datasets"] or key["period"] not in CAPABILITIES["periods"]:
        return {"status": "unsupported"}
    begin, end = int(command["begin"]), int(command["end"])
    dataset = [market_event(key, seq, snapshot=True) for seq in (1, 2, 3)]
    eligible = [item for item in dataset if begin <= int(item["received_at"]) < end]
    start = int(command["cursor"] or "0")
    finish = start + int(command["limit"])
    rows = eligible[start:finish]
    earliest = min(int(item["received_at"]) for item in dataset)
    return {"status": "ok" if rows else "empty", "events": rows, "at_start": finish >= len(eligible) and begin <= earliest,
            "next_cursor": str(finish) if finish < len(eligible) else ""}


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *_args):
        pass

    def reply(self, command, payload):
        message = {"v": 1, "id": command["id"], **payload}
        transmit(self.wfile, 1, json.dumps(message).encode("utf-8"))

    def push(self, key, sequence, snapshot=False):
        message = {"v": 1, "op": "event", "event": market_event(key, sequence, snapshot)}
        transmit(self.wfile, 1, json.dumps(message).encode("utf-8"))

    def dispatch(self, command):
        if command["v"] != 1:
            raise ValueError("unsupported protocol version")
        operation = command["op"]
        key = command.get("key", {})
        symbol = key.get("instrument", "")
        after = command.get("after_sequence")
        self.server.record(operation, symbol, after)
        if operation == "capabilities":
            self.reply(command, {"status": "ok", "capabilities": CAPABILITIES})
        elif operation == "history":
            self.reply(command, history(command))
        elif operation == "recover":
            through = int(command["through_sequence"])
            cursor = command.get("cursor")
            if key["dataset"] == "trades" and after == "11" and through == 14:
                if cursor is None:
                    self.reply(command, {"status": "ok", "events": [market_event(key, 12)], "next_cursor": "trade-page-2"})
                elif cursor == "trade-page-2":
                    self.reply(command, {"status": "ok", "events": [market_event(key, 13)]})
                else:
                    self.reply(command, {"status": "gap"})
            elif symbol in ("CYCLE", "BROKEN-SEQ", "SECOND-DOWN") and after == "10" and through == 14:
                if cursor is None:
                    self.reply(command, {"status": "ok", "events": [market_event(key, 11)], "next_cursor": "page-2"})
                elif cursor == "page-2" and symbol == "CYCLE":
                    self.reply(command, {"status": "empty", "next_cursor": "page-2"})
                elif cursor == "page-2" and symbol == "BROKEN-SEQ":
                    self.reply(command, {"status": "ok", "events": [market_event(key, 13)]})
                elif cursor == "page-2" and symbol == "SECOND-DOWN":
                    transmit(self.wfile, 8, struct.pack("!H", 1000))
                    return False
                else:
                    self.reply(command, {"status": "gap"})
            elif key["dataset"] == "book" and after == "1" and through == 4:
                if symbol == "STALE-BOOK":
                    self.reply(command, {"status": "ok", "events": [market_event(key, 2, snapshot=True)]})
                elif cursor is None:
                    self.reply(command, {"status": "ok", "events": [market_event(key, 2, snapshot=True)],
                                         "next_cursor": "book-page-2"})
                elif cursor == "book-page-2":
                    self.reply(command, {"status": "ok", "events": [market_event(key, 3)]})
                else:
                    self.reply(command, {"status": "gap"})
            else:
                self.reply(command, {"status": "gap"})
        elif operation == "subscribe":
            if symbol in ("CYCLE", "BROKEN-SEQ", "SECOND-DOWN"):
                self.push(key, 10)
                self.push(key, 14)
                return True
            if key["dataset"] == "trades" and after is None:
                self.push(key, 10)
                self.push(key, 11)
                transmit(self.wfile, 8, struct.pack("!H", 1000))
                return False
            if key["dataset"] == "trades" and after == "11":
                for seq in (14, 14, 17):
                    self.push(key, seq)
            elif key["dataset"] == "book":
                self.push(key, 1, snapshot=True)
                self.push(key, 4)
                if symbol == "STALE-BOOK":
                    self.push(key, 5)
                    self.push(key, 6, snapshot=True)
                    self.push(key, 7)
            else:
                self.push(key, 1)
        elif operation != "unsubscribe":
            self.reply(command, {"status": "unsupported"})
        return True

    def do_GET(self):
        if self.headers.get("Upgrade", "").lower() != "websocket" or self.headers.get("Sec-WebSocket-Version") != "13":
            self.send_error(400, "WebSocket upgrade required")
            return
        handshake = self.headers["Sec-WebSocket-Key"] + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
        accept = base64.b64encode(hashlib.sha1(handshake.encode("ascii")).digest()).decode("ascii")
        self.send_response(101)
        self.send_header("Connection", "Upgrade")
        self.send_header("Upgrade", "websocket")
        self.send_header("Sec-WebSocket-Accept", accept)
        self.end_headers()
        self.close_connection = True
        try:
            while True:
                opcode, data = receive(self.rfile)
                if opcode == 8:
                    transmit(self.wfile, 8, data)
                    return
                if opcode == 9:
                    transmit(self.wfile, 10, data)
                elif opcode == 1:
                    if not self.dispatch(json.loads(data)):
                        return
                else:
                    raise ValueError("expected a text command")
        except (PeerClosed, ConnectionError, TimeoutError):
            return


class Server(socketserver.ThreadingTCPServer):
    daemon_threads = True

    def __init__(self, port):
        super().__init__(("127.0.0.1", port), Handler)
        self.commands = Counter()
        self.condition = threading.Condition()

    def record(self, operation, symbol, after):
        with self.condition:
            self.commands[(operation, symbol, after)] += 1
            self.condition.notify_all()

    def verify_commands(self):
        expected = {
            ("subscribe", "TAPE", None): 1, ("subscribe", "TAPE", "11"): 1,
            ("recover", "TAPE", "11"): 2, ("recover", "TAPE", "14"): 1,
            ("unsubscribe", "TAPE", "17"): 1, ("recover", "BOOK", "1"): 2, ("unsubscribe", "BOOK", "4"): 1,
            **{("recover", symbol, "10"): 2 for symbol in ("CYCLE", "BROKEN-SEQ", "SECOND-DOWN")},
        }
        with self.condition:
            self.condition.wait_for(lambda: all(self.commands[k] >= n for k, n in expected.items()), timeout=2)
            errors = {key: self.commands[key] for key, count in expected.items() if self.commands[key] != count}
        if errors:
            raise RuntimeError(f"unexpected on-wire command counts: {errors}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", nargs="?", help="optional network integration test executable")
    parser.add_argument("--port", type=int, help="defaults to 8765 in manual mode or a free port in test mode")
    args = parser.parse_args()
    with Server(args.port if args.port is not None else (0 if args.executable else 8765)) as server:
        url = f"ws://127.0.0.1:{server.server_address[1]}/stock"
        print(url, flush=True)
        if not args.executable:
            try:
                server.serve_forever()
            except KeyboardInterrupt:
                pass
            return 0
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            result = subprocess.run([args.executable, url], timeout=22)
            if result.returncode == 0:
                server.verify_commands()
            return result.returncode
        finally:
            server.shutdown()
            thread.join()


if __name__ == "__main__":
    sys.exit(main())
