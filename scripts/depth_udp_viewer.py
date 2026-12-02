#!/usr/bin/env python3
"""Receive, visualize, and optionally record DR02 Pro UDP depth frames."""

import argparse
from collections import deque
import socket
import struct
import time
from pathlib import Path

import numpy as np


MAGIC = b"DRD1"
PROTOCOL_VERSION = 1
ENCODING_UINT16_MILLIMETERS = 1
HEADER = struct.Struct("<4sHHIQHHHHI")
EXPECTED_WIDTH = 32
EXPECTED_HEIGHT = 16
EXPECTED_PAYLOAD_BYTES = EXPECTED_WIDTH * EXPECTED_HEIGHT * 2
EXPECTED_PACKET_BYTES = HEADER.size + EXPECTED_PAYLOAD_BYTES


def parse_args():
    parser = argparse.ArgumentParser(
        description="Display and record the latest normalized depth frame sent by the DR02 Pro SDK."
    )
    parser.add_argument("--bind", default="0.0.0.0", help="Local address to bind (default: all interfaces).")
    parser.add_argument("--port", type=int, default=5005, help="UDP port to listen on (default: 5005).")
    parser.add_argument("--scale", type=int, default=20, help="Integer display upscale factor (default: 20).")
    parser.add_argument("--input", help="Optional recorded .npz file to play instead of listening for UDP data.")
    parser.add_argument("--fps", type=float, default=30.0, help="Offline playback rate in frames/s (default: 30).")
    parser.add_argument("--loop", action="store_true", help="Loop offline playback.")
    parser.add_argument("--output", help="Optional .npz path for recording received depth frames.")
    parser.add_argument("--no-display", action="store_true", help="Receive and record without OpenCV display.")
    return parser.parse_args()


def decode_packet(packet):
    if len(packet) != EXPECTED_PACKET_BYTES:
        return None
    (
        magic,
        version,
        header_bytes,
        sequence,
        timestamp_ns,
        width,
        height,
        encoding,
        payload_bytes,
        _reserved,
    ) = HEADER.unpack_from(packet)
    if (
        magic != MAGIC
        or version != PROTOCOL_VERSION
        or header_bytes != HEADER.size
        or width != EXPECTED_WIDTH
        or height != EXPECTED_HEIGHT
        or encoding != ENCODING_UINT16_MILLIMETERS
        or payload_bytes != EXPECTED_PAYLOAD_BYTES
    ):
        return None
    depth_mm = np.frombuffer(packet, dtype="<u2", offset=HEADER.size).reshape(height, width)
    return sequence, timestamp_ns, depth_mm


def save_recording(output, frames_mm, timestamps_ns, sequences, receive_times_ns):
    if not frames_mm:
        print("No depth frames were received; nothing to save.")
        return
    output_path = Path(output)
    output_path.parent.mkdir(parents=True, exist_ok=True)
    np.savez_compressed(
        output_path,
        depth_mm=np.stack(frames_mm).astype(np.uint16, copy=False),
        timestamps_ns=np.asarray(timestamps_ns, dtype=np.uint64),
        sequences=np.asarray(sequences, dtype=np.uint32),
        receive_times_ns=np.asarray(receive_times_ns, dtype=np.uint64),
    )
    print(f"Saved {len(frames_mm)} frames to {output_path}")
    print("Array depth_mm has shape [frames, 16, 32]; normalized input = depth_mm / 3000.")


def play_recording(input_path, scale, fps, loop):
    if fps <= 0.0:
        raise ValueError("fps must be positive for offline playback")
    try:
        import cv2
    except ImportError as exc:
        raise RuntimeError("OpenCV is required for offline playback; install python3-opencv.") from exc

    with np.load(input_path) as recording:
        if "depth_mm" not in recording:
            raise ValueError("Recording does not contain the depth_mm array")
        frames_mm = recording["depth_mm"].copy()
        timestamps_ns = (
            recording["timestamps_ns"].copy()
            if "timestamps_ns" in recording
            else np.zeros(len(frames_mm), dtype=np.uint64)
        )
        sequences = (
            recording["sequences"].copy()
            if "sequences" in recording
            else np.arange(len(frames_mm), dtype=np.uint32)
        )

    if frames_mm.ndim != 3 or frames_mm.shape[1:] != (EXPECTED_HEIGHT, EXPECTED_WIDTH):
        raise ValueError(f"Expected depth_mm shape [N, 16, 32], received {frames_mm.shape}")
    if len(frames_mm) == 0:
        raise ValueError("Recording contains no depth frames")
    if len(timestamps_ns) != len(frames_mm) or len(sequences) != len(frames_mm):
        raise ValueError("Recording arrays have inconsistent frame counts")

    frame_count = len(frames_mm)
    frame_index = 0
    paused = False
    delay_ms = max(1, round(1000.0 / fps))
    window_name = "DR02 Pro recorded policy depth"
    print(f"Loaded {frame_count} frames from {input_path}")
    print("Space: pause/resume; N: next; P: previous; R: restart; Q/Esc: quit")

    try:
        while True:
            normalized = frames_mm[frame_index].astype(np.float32) / 3000.0
            display_gray = np.rint(np.clip(normalized, 0.0, 1.0) * 255.0).astype(np.uint8)
            color = cv2.applyColorMap(display_gray, cv2.COLORMAP_JET)
            color = cv2.resize(
                color,
                (EXPECTED_WIDTH * scale, EXPECTED_HEIGHT * scale),
                interpolation=cv2.INTER_NEAREST,
            )
            relative_time_s = (int(timestamps_ns[frame_index]) - int(timestamps_ns[0])) / 1e9
            status = "paused" if paused else "playing"
            cv2.putText(
                color,
                f"frame={frame_index + 1}/{frame_count} seq={int(sequences[frame_index])} {status}",
                (8, 24),
                cv2.FONT_HERSHEY_SIMPLEX,
                0.5,
                (255, 255, 255),
                1,
                cv2.LINE_AA,
            )
            cv2.putText(
                color,
                f"t={relative_time_s:.3f}s range={int(frames_mm[frame_index].min())}-{int(frames_mm[frame_index].max())}mm",
                (8, 48),
                cv2.FONT_HERSHEY_SIMPLEX,
                0.5,
                (255, 255, 255),
                1,
                cv2.LINE_AA,
            )
            cv2.imshow(window_name, color)

            key = cv2.waitKey(0 if paused else delay_ms) & 0xFF
            advance = key == 0xFF and not paused
            if key in (ord("q"), 27):
                break
            if key == ord(" "):
                paused = not paused
            elif key == ord("n"):
                frame_index = min(frame_index + 1, frame_count - 1)
            elif key == ord("p"):
                frame_index = max(frame_index - 1, 0)
            elif key == ord("r"):
                frame_index = 0
            elif advance:
                frame_index += 1
                if frame_index >= frame_count:
                    if loop:
                        frame_index = 0
                    else:
                        break
    except KeyboardInterrupt:
        pass
    finally:
        cv2.destroyAllWindows()


def main():
    args = parse_args()
    if not 1 <= args.port <= 65535:
        raise ValueError("port must be in [1, 65535]")
    if args.scale <= 0:
        raise ValueError("scale must be positive")
    if args.input:
        play_recording(args.input, args.scale, args.fps, args.loop)
        return

    cv2 = None
    if not args.no_display:
        try:
            import cv2
        except ImportError as exc:
            raise RuntimeError("OpenCV is required for display; install python3-opencv or use --no-display.") from exc

    receiver = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    receiver.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1024 * 1024)
    receiver.bind((args.bind, args.port))
    receiver.settimeout(0.5)

    frames_mm = []
    timestamps_ns = []
    sequences = []
    receive_times_ns = []
    receive_times = deque()
    received = 0
    malformed = 0
    dropped = 0
    previous_sequence = None
    running = True
    last_report_time = time.monotonic()

    print(f"Listening for DR02 Pro depth UDP packets on {args.bind}:{args.port}")
    if not args.no_display:
        print("Press Q or Esc in the image window to stop.")
    if args.output:
        print(f"Recording will be saved to {args.output} on exit.")

    try:
        while running:
            try:
                packet, sender = receiver.recvfrom(EXPECTED_PACKET_BYTES + 1)
            except socket.timeout:
                if not args.no_display and cv2.waitKey(1) & 0xFF in (ord("q"), 27):
                    running = False
                continue

            decoded = decode_packet(packet)
            if decoded is None:
                malformed += 1
                continue
            sequence, timestamp_ns, depth_mm = decoded
            if previous_sequence is not None and sequence > previous_sequence:
                dropped += sequence - previous_sequence - 1
            previous_sequence = sequence

            received += 1
            receive_time_ns = time.time_ns()
            receive_times.append(receive_time_ns / 1e9)
            while receive_times and receive_times[-1] - receive_times[0] > 2.0:
                receive_times.popleft()
            if args.output:
                frames_mm.append(depth_mm.copy())
                timestamps_ns.append(timestamp_ns)
                sequences.append(sequence)
                receive_times_ns.append(receive_time_ns)

            if not args.no_display:
                normalized = depth_mm.astype(np.float32) / 3000.0
                display_gray = np.rint(np.clip(normalized, 0.0, 1.0) * 255.0).astype(np.uint8)
                color = cv2.applyColorMap(display_gray, cv2.COLORMAP_JET)
                color = cv2.resize(
                    color,
                    (EXPECTED_WIDTH * args.scale, EXPECTED_HEIGHT * args.scale),
                    interpolation=cv2.INTER_NEAREST,
                )
                receive_rate = 0.0
                if len(receive_times) >= 2:
                    receive_rate = (len(receive_times) - 1) / (receive_times[-1] - receive_times[0])
                cv2.putText(
                    color,
                    f"seq={sequence} rate={receive_rate:.1f}Hz dropped={dropped}",
                    (8, 24),
                    cv2.FONT_HERSHEY_SIMPLEX,
                    0.5,
                    (255, 255, 255),
                    1,
                    cv2.LINE_AA,
                )
                cv2.imshow("DR02 Pro latest policy depth input", color)
                if cv2.waitKey(1) & 0xFF in (ord("q"), 27):
                    running = False

            now = time.monotonic()
            if now - last_report_time >= 5.0:
                print(
                    f"received={received}, dropped={dropped}, malformed={malformed}, "
                    f"last_sender={sender[0]}:{sender[1]}"
                )
                last_report_time = now
    except KeyboardInterrupt:
        pass
    finally:
        receiver.close()
        if cv2 is not None:
            cv2.destroyAllWindows()
        print(f"Stopped: received={received}, dropped={dropped}, malformed={malformed}")
        if args.output:
            save_recording(args.output, frames_mm, timestamps_ns, sequences, receive_times_ns)


if __name__ == "__main__":
    main()
