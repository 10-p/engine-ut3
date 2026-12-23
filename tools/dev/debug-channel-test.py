#!/usr/bin/env python3
"""Talks to a running game over the debug channel as Unreal Console does (the tool's side is Epic's WindowsTools,
NetworkManager.cpp of the May 2009 drop; the game's side is Source/IpDrv/Src/FDebugServer.cpp). The game must run with
-remoteconsole: it opens neither channel by itself.

    debug-channel-test.py [host, default 127.0.0.1] [console command]

The default command, "getall WorldInfo TimeSeconds", logs one line on any game, a dedicated server included.

The steps, as the tool makes them:
  1. listen on UDP 13501, send "SA" (server announce) to the game's UDP 13500;
  2. the game answers "SR": computer name, game name, game type, platform type, a port;
  3. send "CC" (client connect); a Windows game then listens on the TCP port its answer named: connect to it;
     any other platform (Epic's consoles, and Linux here) sends its traffic as UDP datagrams to that port instead;
  4. the game's log arrives there as "ST", a channel byte, a length and the text;
  5. send "CT" with a console command; its output arrives the same way;
  6. send "CD" (client disconnect).
Prints what it got at each step and ends with 0 when a log line arrived after the command.

    debug-channel-test.py --remote-console [host] [console command]

speaks the remote console of a PC game instead (a game started with -remoteconsole), as Epic's Unreal Console of
May 2011 does (WindowsTools'
NetworkManager.cpp and WindowsTarget.cpp): "UE3PING" to UDP 13650 is answered with "UE3PONG" and lines naming the
game and its TCP port (DEBUGPORT); a connection there gets the log as text, and each line sent is a command.
"""
import socket, struct, sys, time

RECEIVE, SEND, LISTEN = 13500, 13501, 13503

def string_be(data, at):
    length = struct.unpack('>i', data[at:at + 4])[0]
    return data[at + 4:at + 4 + length].decode('latin-1'), at + 4 + length

def main():
    host = sys.argv[1] if len(sys.argv) > 1 else '127.0.0.1'
    command = sys.argv[2] if len(sys.argv) > 2 else 'getall WorldInfo TimeSeconds'
    udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    udp.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    udp.bind(('', SEND)); udp.settimeout(3)
    for _ in range(3): udp.sendto(b'SA', (host, RECEIVE))
    try:
        data, sender = udp.recvfrom(4096)
    except socket.timeout:
        print('no answer to the announce request'); return 2
    assert data[:2] == b'SR', data[:16]
    computer, at = string_be(data, 2); game, at = string_be(data, at)
    game_type, platform = data[at], data[at + 1]; port = struct.unpack('>i', data[at + 2:at + 6])[0]
    print(f'announce answered by {sender[0]}: computer "{computer}", game "{game}", game type {game_type}, platform {platform}, port {port}')
    traffic = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    traffic.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    traffic.bind(('', port or LISTEN)); traffic.settimeout(1)
    udp.sendto(b'CC', (host, RECEIVE))
    tcp = None
    for _ in range(15):
        try:
            tcp = socket.create_connection((host, port or LISTEN), timeout=1); break
        except OSError:
            time.sleep(0.2)
    if tcp:
        print('connected to the game\'s TCP port', port or LISTEN)
        tcp.settimeout(1)
    else:
        print(f'no TCP port: the traffic comes as datagrams to UDP {port or LISTEN}')
    buffer = b''; lines = []; sent = None; after = 0
    end = time.time() + 12
    while time.time() < end:
        if sent is None and time.time() > end - 9:
            message = command.encode('latin-1')
            udp.sendto(b'CT' + struct.pack('>i', len(message)) + message, (host, RECEIVE)); sent = len(lines)
            print(f'sent the command "{command}"')
        try:
            chunk = tcp.recv(65536) if tcp else traffic.recv(65536)
        except socket.timeout:
            continue
        if not chunk: break
        buffer += chunk
        while len(buffer) >= 7 and buffer[:2] == b'ST':
            length = struct.unpack('>i', buffer[3:7])[0]
            if len(buffer) < 7 + length: break
            lines.append((buffer[2], buffer[7:7 + length].decode('latin-1').rstrip()))
            buffer = buffer[7 + length:]
    shown = lines if len(lines) <= 12 else lines[:4] + [('', '...')] + lines[-8:]
    for channel, text in shown:
        print(f'   [{channel}] {text[:160]}')
    after = len(lines) - (sent or 0)
    print(f'{len(lines)} transmissions, {after} after the command')
    for _ in range(3): udp.sendto(b'CD', (host, RECEIVE))
    return 0 if sent is not None and after > 0 else 1

REMOTE_CONSOLE = 13650

def remote_console():
    host = sys.argv[2] if len(sys.argv) > 2 else '127.0.0.1'
    command = sys.argv[3] if len(sys.argv) > 3 else 'getall WorldInfo TimeSeconds'
    udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    udp.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    udp.bind(('', 0)); udp.settimeout(1)
    pong = None
    for _ in range(5):
        udp.sendto(b'UE3PING', (host, REMOTE_CONSOLE))
        try:
            data, sender = udp.recvfrom(1600)
        except socket.timeout:
            continue
        if data.startswith(b'UE3PONG'):
            pong = dict(line.split('=', 1) for line in data.decode('utf-8').splitlines()[1:] if '=' in line); break
    if not pong:
        print('no answer to UE3PING'); return 2
    print(f'pong from {sender[0]}: {pong}')
    if pong.get('PLATFORM') not in ('PC', 'PCServer', 'PCConsole'):
        print('Unreal Console would not list this platform'); return 1
    tcp = socket.create_connection((sender[0], int(pong['DEBUGPORT'])), timeout=3)
    tcp.settimeout(1)
    text = b''; at_command = None
    end = time.time() + 10
    while time.time() < end:
        if at_command is None and time.time() > end - 7:
            tcp.sendall(command.encode('utf-8') + b'\r\n'); at_command = len(text)
            print(f'sent the command "{command}"')
        try:
            chunk = tcp.recv(65536)
        except socket.timeout:
            continue
        if not chunk: break
        text += chunk
    tcp.close()
    lines = text.decode('utf-8', 'replace').splitlines()
    after = text[at_command or 0:].decode('utf-8', 'replace').splitlines() if at_command is not None else []
    for line in (lines if len(lines) <= 12 else lines[:4] + ['...'] + lines[-8:]):
        print('   ' + line[:160])
    print(f'{len(lines)} lines, {len(after)} after the command')
    return 0 if after else 1

if __name__ == '__main__':
    sys.exit(remote_console() if len(sys.argv) > 1 and sys.argv[1] == '--remote-console' else main())
