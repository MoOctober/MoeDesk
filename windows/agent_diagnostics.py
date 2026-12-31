"""Nonblocking, bounded observations. Only the serialized I/O path publishes."""
FIELDS = ('boot', 'up', 'free', 'low', 'largest', 'sd', 'io', 'miss', 'wr')

def board_sample(reply):
    raw = reply.get('health') if isinstance(reply, dict) else None
    if not isinstance(raw, dict):
        return None
    if any(type(raw.get(k)) is not int or not 0 <= raw[k] <= 0xffffffff for k in FIELDS):
        return None
    if raw['sd']>2:
        return None
    return {k:raw[k] for k in FIELDS}

def milliseconds(start, end):
    return max(0, min(0xffffffff, round((end-start)*1000)))

class Observations:
    def __init__(self):
        self.published = ((), None, None, 0.)
        self.previous = self.offline = None
        self.sequence = 0
        self.last_success = None

    def failed(self, start):
        if self.offline is None:
            self.offline = start

    def success(self, mode, start, now, reply, status):
        events, _, board, sampled = self.published
        duration = milliseconds(start, now)
        if self.offline is not None or self.previous and self.previous != mode:
            self.sequence += 1
            outage = milliseconds(self.offline, now) if self.offline is not None else None
            span = milliseconds(self.last_success, now) if self.last_success is not None else None
            event = (self.sequence, self.previous or 'waiting', mode, duration, outage, span)
            events = events[-15:]+(event,)
        if status:
            board, sampled = board_sample(reply), now
        elif self.previous != mode:
            board, sampled = None, 0.
        self.last_success = now
        self.previous, self.offline = mode, None
        self.published = events, duration, board, sampled

    def read(self, now):
        events, ms, board, sampled = self.published
        recent = board is not None and 0 <= now-sampled < 90
        return dict(events=events, request_ms=ms, board=board if recent else None,
                    sampled=sampled if recent else None)
