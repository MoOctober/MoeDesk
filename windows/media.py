"""Windows system media session. Platform import is lazy for manual mode/tests."""
from dataclasses import dataclass
from datetime import datetime, timezone
import asyncio, math, time
from netease import track_id
@dataclass(frozen=True)
class Track:
    source:str
    title:str
    artist:str
    position:int|None
    playing:bool
    album:str = ""
    duration:int|None = None
    netease_id:str = ""
    estimated:bool = False
    @property
    def id(self):
        return self.source, self.title, self.artist, self.album, self.netease_id
# Bound SMTC inputs before doing arithmetic. FILETIME zero maps to 1601,
# and several players use it for an uninitialized LastUpdatedTime.
MAX_MEDIA_MS = 24*60*60*1000
UNKNOWN_AGE_SECONDS = 600

def valid_ms(value, maximum=MAX_MEDIA_MS):
    if isinstance(value, (int, float)) and math.isfinite(value) and 0 <= value <= maximum:
        return int(value)
    return None

def timespan_ms(value):
    """Decode timedelta as well as native WinRT 100-ns tick representations."""
    try:
        if hasattr(value, 'total_seconds'):
            return valid_ms(value.total_seconds()*1000)
        ticks = getattr(value, 'duration', value)
        if isinstance(ticks, (int, float)) and not isinstance(ticks, bool):
            return valid_ms(ticks/10000)
    except (AttributeError, ValueError, OverflowError, TypeError):
        pass
    return None

def duration_ms(duration):
    value = timespan_ms(duration)
    return value if value is not None and value >= 1000 else None

def position_ms(position, updated, playing, rate, duration, now=None):
    end = duration_ms(duration)
    pos = timespan_ms(position)
    if pos is None or (end is not None and pos>end+5000):
        return None
    if playing and updated is not None:
        try:
            now = now or datetime.now(timezone.utc)
            if updated.tzinfo is None:
                updated = updated.replace(tzinfo=timezone.utc)
            elapsed = (now-updated).total_seconds()
            speed = float(rate if rate is not None else 1)
            # Never extrapolate a sentinel, future timestamp or implausibly old
            # snapshot. Retain the raw player position for monotonic fallback.
            age_limit = min(3600, end/1000+30) if end is not None else UNKNOWN_AGE_SECONDS
            if updated.year >= 2000 and 0 <= elapsed <= age_limit and math.isfinite(speed) and 0<speed <= 8:
                candidate = pos+elapsed*speed*1000
                if candidate <= min(MAX_MEDIA_MS, end+30000 if end is not None else MAX_MEDIA_MS):
                    pos = candidate
        except (AttributeError, ValueError, TypeError, OverflowError):
            pass
    return int(min(pos, end)) if end is not None else int(pos)

class TimelineClock:
    """Maintain position when a player repeatedly publishes the same raw SMTC position.
    Explicit raw changes re-anchor; pause/resume use a monotonic clock, never wall time.
    """
    def __init__(self, clock=time.monotonic):
        self.clock = clock
        self.key = None
        self.raw = None
        self.anchor = 0
        self.when = 0.
        self.playing = False
    def reset(self):
        self.key = None
    def update(self, key, raw, projected, playing, duration=None, rate=1.0):
        now = self.clock()
        try:
            speed = float(rate or 1)
        except (TypeError, ValueError):
            speed = 1.
        if not math.isfinite(speed) or not 0<speed <= 8:
            speed = 1.
        duration = valid_ms(duration)
        if not duration:
            duration = None
        raw = valid_ms(raw, min(MAX_MEDIA_MS, duration+5000) if duration else MAX_MEDIA_MS)
        projected = valid_ms(projected, duration or MAX_MEDIA_MS)
        # Second defensive boundary, independent of the WinRT conversion.
        if raw is None or projected is not None and not 0 <= projected-raw <= ((duration+30000) if duration else UNKNOWN_AGE_SECONDS*1000):
            projected = None
        if self.key != key:
            self.key = key
            self.raw = raw
            self.anchor = projected if projected is not None else (raw if raw is not None else 0)
            self.when = now
            self.playing = playing
            self.speed = speed
        else:
            predicted = self.anchor+int(max(0, now-self.when)*1000*self.speed) if self.playing else self.anchor
            changed = raw is not None and raw != self.raw
            # Some sessions alternate a small positive position and zero.
            # Compare to the last *accepted* raw snapshot so a series of tiny
            # legitimate advances eventually re-anchors. Large seeks still win.
            if changed and playing and self.playing and self.raw is not None:
                if abs(raw-self.raw) <= 120:
                    changed = False
            if changed:
                # Raw changes are actual player updates or seeks, including rewinds to zero.
                self.anchor = projected if projected is not None and 0 <= projected-raw <= 5000 else raw
                self.raw = raw
                self.when = now
            elif playing != self.playing or speed != self.speed:
                self.anchor = predicted
                self.when = now
            self.playing = playing
            self.speed = speed
        pos = self.anchor+int(max(0, now-self.when)*1000*self.speed) if self.playing else self.anchor
        pos = min(pos, duration or MAX_MEDIA_MS)
        # When the supplied raw snapshot freezes, report that we are estimating.
        return max(0, int(pos)), raw is None or (playing and abs(pos-raw)>1000)

class WindowsMedia:
    def __init__(self):
        self.manager = None
        self.prefer_netease = False
        self.loop = asyncio.new_event_loop()
        self.timeline = TimelineClock()
        self.previous = None
        self.last_seen = None
    def snapshot(self, source, title, artist, album, sid, raw, active, duration, rate):
        # Repeated late / empty album or ID tags must not restart the song
        # clock. Never inherit metadata across a known edition change.
        prev = self.previous
        same = prev and (source, title, artist) == (prev.source, prev.title, prev.artist)
        conflicting = same and (album and prev.album and album != prev.album or
            sid and prev.netease_id and sid != prev.netease_id or
            duration and prev.duration and abs(duration-prev.duration)>1500)
        if same and not conflicting:
            album = album or prev.album
            sid = sid or prev.netease_id
            if prev.duration and (not duration or abs(duration-prev.duration)<250):
                duration = prev.duration
        else:
            self.timeline.reset()
        # The edition check above is separate from the lookup key. A
        # newly populated tag changes the lookup without resetting progress.
        key = (source, title, artist)
        pos, estimated = self.timeline.update(key, raw, raw, active, duration, rate)
        self.previous = Track(source, title, artist, pos, active, album, duration, sid, estimated)
        self.last_seen = self.timeline.clock()
        return self.previous
    def missing(self):
        # Keep the anchor briefly across a missed WinRT poll, never emit stale
        # metadata or a stale frame on behalf of an absent player.
        if self.last_seen is None or self.timeline.clock()-self.last_seen >= 1.2:
            self.previous = None
            self.timeline.reset()
        return None
    async def _poll(self, filter_text):
        from winrt.windows.media.control import GlobalSystemMediaTransportControlsSessionManager as Manager
        from winrt.windows.media.control import GlobalSystemMediaTransportControlsSessionPlaybackStatus as Status
        if self.manager is None:
            self.manager = await Manager.request_async()
        current = self.manager.get_current_session()
        sessions = list(self.manager.get_sessions())
        if filter_text:
            sessions = [s for s in sessions if filter_text.casefold() in s.source_app_user_model_id.casefold()]
            current = None
        # Prefer the current playing session; then another playing session, then the current paused one.
        def rank(s):
            try:
                playing = s.get_playback_info().playback_status == Status.PLAYING
                source = s.source_app_user_model_id.casefold()
                netease = self.prefer_netease and any(x in source for x in ('cloudmusic', 'netease', '网易云', 'music.163'))
                return (playing, netease, current is not None and s.source_app_user_model_id == current.source_app_user_model_id)
            except Exception:
                return (False, False, False)
        if current is not None and not sessions:
            sessions = [current]
        for session in sorted(sessions, key=rank, reverse=True):
            try:
                info = session.get_playback_info()
                if info.playback_status not in (Status.PLAYING, Status.PAUSED):
                    continue
                props = await asyncio.wait_for(session.try_get_media_properties_async(), 2.5)
                if props is None or not props.title:
                    continue
                try:
                    t = session.get_timeline_properties()
                except Exception:
                    t = None
                active = info.playback_status == Status.PLAYING
                raw = None
                if t is not None:
                    try:
                        raw = position_ms(t.position, None, False, 1, getattr(t, 'end_time', None))
                    except Exception:
                        pass
                try:
                    sid = track_id(getattr(props, 'genres', None))
                except Exception:
                    sid = ''
                try:
                    duration = duration_ms(t.end_time) if t is not None else None
                except (AttributeError, ValueError, OverflowError):
                    duration = None
                album = getattr(props, 'album_title', '') or ''
                return self.snapshot(session.source_app_user_model_id, props.title, props.artist or '',
                                     album, sid, raw, active, duration, getattr(info, 'playback_rate', None))
            except Exception:
                continue
        return self.missing()
    def poll(self, filter_text=''):
        try:
            return self.loop.run_until_complete(asyncio.wait_for(self._poll(filter_text), 4))
        except Exception:
            self.manager = None
            raise
    def close(self):
        self.loop.close()
