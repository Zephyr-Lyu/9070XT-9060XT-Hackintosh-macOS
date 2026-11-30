"""Assess existing WindowServer native-present logs; never opens a GPU client.

Formats: Cobalt64/tools/native/navi48metal/Navi48Device.m, functions
n48s_log_counters_locked and n48s_tick. The producer calls present only after
a successful Vulkan fence; kernel presents and latches supply separate proof.
"""

from datetime import datetime
import math
import re


_N = r"\d+"
_DP_PREFIX = "Navi48Metal: scanout: counters:"
_HDMI_PREFIX = "Navi48Metal: scanout (instance 2, "
_DP = re.compile(
    r"Navi48Metal: scanout: counters: presents (?P<presents>\d+) "
    r"\(kernel presents (?P<kernel_presents>\d+)\) latched (?P<latched>\d+) "
    rf"replaced {_N} repeats {_N} refused (?P<refused>\d+) "
    r"watchdog_restores (?P<watchdog_restores>\d+) "
    rf"drops {_N} gpu_fail (?P<gpu_fail>\d+) stale_skipped {_N} "
    rf"superseded_skipped {_N} multi_disp_cbs {_N} inflight {_N} "
    rf"display_surfaces {_N} hold (?:ON|off) H {_N} held {_N} "
    rf"held_superseded {_N} held_presented {_N} hold_total_ms \d+\.\d "
    rf"hold_mean_ms \d+\.\d{{3}} image_source_copies {_N}"
)
_HDMI = re.compile(
    r"Navi48Metal: scanout \(instance 2, monitor B\): counters: "
    r"presents (?P<presents>\d+) \(kernel presents (?P<kernel_presents>\d+) "
    rf"latched (?P<latched>\d+) replaced {_N} refused (?P<refused>\d+) "
    r"watchdog_restores (?P<watchdog_restores>\d+)\) "
    rf"drops {_N} gpu_fail (?P<gpu_fail>\d+) stale_skipped {_N} "
    rf"superseded {_N}; planned {_N} inst_mismatch {_N} "
    rf"inst_geom_mismatch {_N} stale_retry {_N} stale_drop {_N} "
    rf"tentative {_N} re-copy noted {_N} done {_N} failed {_N}; "
    rf"status calls {_N} \(keep-alive {_N}\); table gen {_N} "
    rf"\(cached {_N}, refused out-of-order {_N}\)"
)
_PROGRESS = ("presents", "kernel_presents", "latched")
_ERRORS = ("refused", "watchdog_restores", "gpu_fail")


def _epoch(value):
    if not isinstance(value, str):
        raise ValueError("timestamp is not a string")
    # macOS log-show uses -0800; Python 3.9 needs the ISO -08:00 spelling.
    normalized = re.sub(r"([+-]\d{2})(\d{2})$", r"\1:\2", value.replace("Z", "+00:00"))
    parsed = datetime.fromisoformat(normalized)
    if parsed.tzinfo is None or parsed.utcoffset() is None:
        raise ValueError("timestamp has no timezone")
    return parsed.timestamp()


def _result(state, reason, displays=None):
    ok = state == "progress"
    return {"ok": ok, "valid": ok, "progress": ok, "state": state,
            "reason": reason, "diagnostic": reason, "displays": displays or {}}


def assess(records, pid, started_at_epoch, now_epoch, require_hdmi=True):
    """Require clean, fresh, strictly advancing DP and optionally HDMI proof.

    Input is log-show JSON (a list which may contain a statistics footer).
    Old, future, wrong-PID and unrelated records are ignored. A same-PID
    in-window malformed target line is an error, never evidence of success.
    `ok` is the public combined verdict; missing/idle data stays unverified.
    """
    if (not isinstance(records, list) or type(pid) is not int or pid <= 0 or
            type(require_hdmi) is not bool):
        return _result("invalid", "invalid assessment arguments")
    try:
        start, now = float(started_at_epoch), float(now_epoch)
    except (TypeError, ValueError, OverflowError):
        return _result("invalid", "invalid assessment time window")
    if not math.isfinite(start) or not math.isfinite(now) or start > now:
        return _result("invalid", "invalid assessment time window")

    required = ("dp", "hdmi") if require_hdmi else ("dp",)
    samples = {key: [] for key in required}
    seen = set()
    for record in records:
        if not isinstance(record, dict) or type(record.get("processID")) is not int:
            continue
        if record["processID"] != pid:
            continue
        message = record.get("eventMessage")
        if not isinstance(message, str):
            continue
        if message.startswith(_DP_PREFIX):
            display, parser = "dp", _DP
        elif require_hdmi and message.startswith(_HDMI_PREFIX) and "): counters:" in message:
            display, parser = "hdmi", _HDMI
        else:
            continue
        try:
            timestamp = _epoch(record.get("timestamp"))
        except (ValueError, TypeError, OverflowError):
            return _result("malformed", f"{display}: target counter timestamp is invalid")
        if timestamp < start or timestamp > now:
            continue
        matched = parser.fullmatch(message)
        if matched is None:
            return _result("malformed", f"{display}: target counter format is invalid")
        identity = (display, timestamp, message)
        if identity in seen:
            continue
        seen.add(identity)
        sample = {key: int(value) for key, value in matched.groupdict().items()}
        sample["timestamp"] = timestamp
        samples[display].append(sample)

    summaries = {}
    for display in required:
        sequence = sorted(samples[display], key=lambda item: item["timestamp"])
        summaries[display] = {"records": len(sequence)}
        if len(sequence) < 2:
            return _result("awaiting", f"{display}: need two distinct current-process counter records", summaries)
        for previous, current in zip(sequence, sequence[1:]):
            if current["timestamp"] == previous["timestamp"]:
                return _result("malformed", f"{display}: conflicting records at one timestamp", summaries)
            if any(current[key] < previous[key] for key in _PROGRESS):
                return _result("reset", f"{display}: present/latch counters decreased", summaries)
        if any(item[key] != 0 for item in sequence for key in _ERRORS):
            return _result("error", f"{display}: refused, watchdog or GPU failure counter is nonzero", summaries)
        first, latest = sequence[0], sequence[-1]
        delta = {key: latest[key] - first[key] for key in _PROGRESS}
        summaries[display].update(first=first, latest=latest, delta=delta,
                                  latest_age_seconds=now - latest["timestamp"])
        if now - latest["timestamp"] > 15.0:
            return _result("stale", f"{display}: latest counter record is older than 15 seconds", summaries)
        if not all(value > 0 for value in delta.values()):
            return _result("awaiting", f"{display}: awaiting native present and hardware latch progress", summaries)

    return _result("progress", "clean native present and hardware latch progress on " +
                   " and ".join(required), summaries)
