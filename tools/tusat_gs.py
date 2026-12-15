#!/usr/bin/env python3
"""TUSat ground tool: build telecommands for the OBC and decode its replies.

Reference implementation of docs/GROUND_EPS_ICD.md (Python 3, standard library only).

Build a command (prints the hex to give to the ground-station transmitter):
    python3 tusat_gs.py ping [TEXT]            [--seq N]
    python3 tusat_gs.py get-tm                 [--seq N]
    python3 tusat_gs.py set-output CH STATE    [--seq N]   (STATE: 0 = OFF, 1 = ON)

Decode a received packet (hex, spaces allowed):
    python3 tusat_gs.py decode 10 01 90 00 01 34 01 ...

Import it from your own ground software:
    from tusat_gs import build_frame, parse_frame, decode_eps_tm
"""
import argparse
import struct
import sys

# ---- addresses ----
ADDR_SAT1 = 0x01
ADDR_SAT2 = 0x02
ADDR_GS = 0x10

# ---- types ----
TYPE_PING = 0x01
TYPE_EPS_GET_TM = 0x10
TYPE_EPS_SET_OUTPUT = 0x11
TYPE_HK_EPS = 0x20
TYPE_NACK = 0x7F
ACK_FLAG = 0x80

TYPE_NAMES = {
    TYPE_PING: "PING",
    TYPE_EPS_GET_TM: "EPS_GET_TM",
    TYPE_EPS_SET_OUTPUT: "EPS_SET_OUTPUT",
    TYPE_HK_EPS: "HK_EPS (beacon)",
    TYPE_NACK: "NACK",
}

NACK_ERRORS = {
    0x01: "UNKNOWN_TYPE: the OBC does not know this command",
    0x02: "BAD_LENGTH: wrong payload length for this command",
    0x03: "BAD_ARG: channel not 0..5 or state not 0/1",
    0x04: "PROTECTED: CH0 (OBC) cannot be switched OFF",
    0x05: "BUSY: EPS command queue full, retry",
    0x06: "TIMEOUT: EPS did not execute the command in time",
    0x07: "EPS_DOWN: OBC has no link to the EPS",
}

CHANNEL_NAMES = ["OBC", "ADCS", "Payload", "CH3", "CH4", "CH5"]

HEADER_LEN = 6
CRC_LEN = 2
MAX_FRAME = 63
MAX_PAYLOAD = MAX_FRAME - HEADER_LEN - CRC_LEN  # 55
EPS_TM_LEN = 52


def crc16_ccitt_false(data: bytes) -> int:
    """CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF, no reflection, xorout 0."""
    crc = 0xFFFF
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


assert crc16_ccitt_false(b"123456789") == 0x29B1  # standard check value


def build_frame(dst: int, src: int, ftype: int, seq: int, payload: bytes = b"") -> bytes:
    if len(payload) > MAX_PAYLOAD:
        raise ValueError(f"payload {len(payload)} B > {MAX_PAYLOAD} B")
    head = struct.pack(">BBBHB", dst, src, ftype, seq & 0xFFFF, len(payload)) + payload
    return head + struct.pack(">H", crc16_ccitt_false(head))


def parse_frame(raw: bytes) -> dict:
    """Check length and CRC; return the fields. Raises ValueError if invalid."""
    if len(raw) < HEADER_LEN + CRC_LEN:
        raise ValueError(f"too short ({len(raw)} B)")
    dst, src, ftype, seq, n = struct.unpack(">BBBHB", raw[:HEADER_LEN])
    if len(raw) != HEADER_LEN + n + CRC_LEN:
        raise ValueError(f"len field says {n} B payload, frame has {len(raw) - HEADER_LEN - CRC_LEN}")
    (crc,) = struct.unpack(">H", raw[HEADER_LEN + n:])
    calc = crc16_ccitt_false(raw[:HEADER_LEN + n])
    if crc != calc:
        raise ValueError(f"CRC wrong: frame 0x{crc:04X}, calculated 0x{calc:04X}")
    return {"dst": dst, "src": src, "type": ftype, "seq": seq,
            "payload": raw[HEADER_LEN:HEADER_LEN + n]}


def decode_eps_tm(p: bytes) -> dict:
    """EPS telemetry block (52 bytes), layout in GROUND_EPS_ICD.md section 6."""
    if len(p) != EPS_TM_LEN:
        raise ValueError(f"EPS TM must be {EPS_TM_LEN} B, got {len(p)}")
    (version, flags, on, state_valid, vi_valid, sens_valid, age_ms) = struct.unpack(">BBBBBBH", p[0:8])
    outputs = []
    for ch in range(6):
        vin_mv, i_ma = struct.unpack(">HH", p[8 + 4 * ch:12 + 4 * ch])
        outputs.append({
            "ch": ch, "name": CHANNEL_NAMES[ch],
            "on": bool(on >> ch & 1) if state_valid >> ch & 1 else None,
            "vin_mv": vin_mv if vi_valid >> ch & 1 else None,
            "i_ma": i_ma if vi_valid >> ch & 1 else None,
        })
    t0, t1, bat_mv, bat_ma, ina6_mv, ina6_ma, uncmd, eps_to, uptime = struct.unpack(">hhHhHhHHI", p[32:52])
    return {
        "version": version,
        "eps_link_up": bool(flags & 0x01),
        "power_mismatch": bool(flags & 0x02),
        "age_ms": age_ms,  # 65535 = 65.5 s or more (stale)
        "outputs": outputs,
        "bat_temp_c": [t0 / 10 if sens_valid & 0x01 else None, t1 / 10 if sens_valid & 0x02 else None],
        "battery_mv": bat_mv if sens_valid & 0x08 else None,
        "battery_ma": bat_ma if sens_valid & 0x08 else None,  # negative = discharging
        "ina_ch6_mv": ina6_mv if sens_valid & 0x04 else None,
        "ina_ch6_ma": ina6_ma if sens_valid & 0x04 else None,
        "uncommanded_changes": uncmd,
        "eps_timeouts": eps_to,
        "obc_uptime_s": uptime,
    }


def _fmt(v, unit=""):
    return "--" if v is None else f"{v}{unit}"


def print_eps_tm(tm: dict) -> None:
    print(f"  EPS TM v{tm['version']} | EPS link {'UP' if tm['eps_link_up'] else 'DOWN'} | "
          f"data age {tm['age_ms']} ms | OBC uptime {tm['obc_uptime_s']} s")
    print("  CH  name      state  Vin (bus side)  current")
    for o in tm["outputs"]:
        state = "--" if o["on"] is None else ("ON" if o["on"] else "OFF")
        print(f"  {o['ch']}   {o['name']:<8}  {state:<5}  {_fmt(o['vin_mv'], ' mV'):>13}  {_fmt(o['i_ma'], ' mA'):>8}")
    print(f"  battery {_fmt(tm['battery_mv'], ' mV')} {_fmt(tm['battery_ma'], ' mA')} | "
          f"temp {_fmt(tm['bat_temp_c'][0], ' C')} / {_fmt(tm['bat_temp_c'][1], ' C')} | "
          f"INA ch6 {_fmt(tm['ina_ch6_mv'], ' mV')} {_fmt(tm['ina_ch6_ma'], ' mA')}")
    print(f"  checks: power {'MISMATCH' if tm['power_mismatch'] else 'ok'} | "
          f"uncommanded changes {tm['uncommanded_changes']} | EPS timeouts {tm['eps_timeouts']}")


def describe(raw: bytes) -> None:
    f = parse_frame(raw)
    t = f["type"]
    base = t & ~ACK_FLAG if t & ACK_FLAG else t
    kind = f"ACK of {TYPE_NAMES.get(base, hex(base))}" if t & ACK_FLAG else TYPE_NAMES.get(t, f"unknown 0x{t:02X}")
    print(f"dst 0x{f['dst']:02X}  src 0x{f['src']:02X}  type 0x{t:02X} = {kind}  seq {f['seq']}  "
          f"payload {len(f['payload'])} B  CRC ok")
    p = f["payload"]
    if t == TYPE_NACK and len(p) == 2:
        print(f"  NACK for type 0x{p[0]:02X}: {NACK_ERRORS.get(p[1], f'error {p[1]}')}")
    elif t in (TYPE_EPS_GET_TM | ACK_FLAG, TYPE_HK_EPS):
        print_eps_tm(decode_eps_tm(p))
    elif t == TYPE_EPS_SET_OUTPUT | ACK_FLAG and len(p) == 3:
        print(f"  CH{p[0]} ({CHANNEL_NAMES[p[0]] if p[0] < 6 else '?'}) -> {'ON' if p[1] else 'OFF'}: "
              f"{'CONFIRMED by EPS read-back' if p[2] else 'executed but NOT confirmed'}")
    elif t == TYPE_PING | ACK_FLAG:
        print(f"  echo: {p.hex(' ')}  {p.decode('ascii', 'replace')!r}")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--dst", type=lambda x: int(x, 0), default=ADDR_SAT1, help="satellite address (default 0x01)")
    ap.add_argument("--seq", type=int, default=1, help="sequence number 0..65535 (default 1)")
    sub = ap.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("ping"); s.add_argument("text", nargs="?", default="")
    sub.add_parser("get-tm")
    s = sub.add_parser("set-output"); s.add_argument("ch", type=int); s.add_argument("state", type=int, choices=(0, 1))
    s = sub.add_parser("decode"); s.add_argument("hex", nargs="+")
    a = ap.parse_args()

    if a.cmd == "decode":
        try:
            describe(bytes.fromhex("".join(a.hex)))
        except ValueError as e:
            print(f"invalid frame: {e}")
            return 1
        return 0
    if a.cmd == "ping":
        frame = build_frame(a.dst, ADDR_GS, TYPE_PING, a.seq, a.text.encode())
    elif a.cmd == "get-tm":
        frame = build_frame(a.dst, ADDR_GS, TYPE_EPS_GET_TM, a.seq)
    else:
        frame = build_frame(a.dst, ADDR_GS, TYPE_EPS_SET_OUTPUT, a.seq, bytes([a.ch, a.state]))
    print(frame.hex(" ").upper())
    return 0


if __name__ == "__main__":
    sys.exit(main())
